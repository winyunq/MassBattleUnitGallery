#include "MassBattleUnitGalleryStage.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/EditableTextBox.h"
#include "Components/MassBattleAgentComponent.h"
#include "Components/ScrollBox.h"
#include "DataAssets/MassBattleAgentConfigDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Layout/WidgetPath.h"
#include "MassAPISubsystem.h"
#include "MassBattleUnitGalleryPawn.h"
#include "MassBattleUnitGallerySubsystem.h"
#include "MassBattleUnitGalleryWidget.h"
#include "MassBattleUnitGalleryWorldSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Subsystems/MassBattleSubsystem.h"

// Runs against the project's real viewport and the actor-backed unit used in the
// switching regression. No test-only actor, widget or Mass entity is spawned.
class FGallerySwitchCommand final : public IAutomationLatentCommand
{
public:
	explicit FGallerySwitchCommand(FAutomationTestBase* InTest) : Test(InTest) {}

	virtual bool Update() override
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			return Fail(FString::Printf(TEXT("Gallery switch timed out at step %d"), int32(Step)));
		}
		if (!Gallery.IsValid())
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (World && World->IsGameWorld())
				{
					auto* Candidate = World->GetSubsystem<UMassBattleUnitGalleryWorldSubsystem>();
					if (Candidate && Candidate->Stage && Candidate->GalleryWidget)
					{
						Gallery = Candidate;
						break;
					}
				}
			}
			if (!Gallery.IsValid()) return false;
		}

		auto* Stage = Gallery->Stage.Get();
		auto* Widget = Gallery->GalleryWidget.Get();
		if (!Stage || !Widget || !Gallery->GalleryPawn) return Fail(TEXT("Gallery closed during the test"));
		auto* Directory = Stage->CatalogSubsystem.Get();
		if (!Directory || !Directory->IsCatalogReady() || !Stage->PrimaryEntity.IsSet()) return false;
		auto* Search = Cast<UEditableTextBox>(Widget->GetWidgetFromName(TEXT("UnitSearch")));
		auto* List = Cast<UScrollBox>(Widget->GetWidgetFromName(TEXT("UnitList")));
		if (!List || !Search) return Fail(TEXT("The actual gallery must have a search box and unit list"));
		const auto& Catalog = Directory->GetCatalog();
		const int32 Frame = UMassBattleSubsystem::GetRef(Stage).GetTickCount();
		if (Step == EStep::Start)
		{
			Scene = Catalog.IndexOfByPredicate([](const FMassBattleGalleryUnitEntry& Entry)
			{
				return Entry.ObjectPath.EndsWith(TEXT("/Germany/VehicleFactory/AntiTankGun/EarlyAntiTankGun/Unit.Unit"));
			});
			if (Scene == INDEX_NONE) return Fail(TEXT("Project scene fixture missing from the catalog"));
			Other = Catalog.IndexOfByPredicate([&](const FMassBattleGalleryUnitEntry& Entry)
			{
				if (!Entry.bRenderable || Entry.RowSlot == Catalog[Scene].RowSlot) return false;
				const auto* Config = Entry.Unit.LoadSynchronous();
				return Config && Config->Visualize.SoftBindingActorClass.IsNull();
			});
			if (Other == INDEX_NONE) return Fail(TEXT("No second renderable unit in the project"));
			for (int32 Row = 0; Row < List->GetChildrenCount(); ++Row) Rows.Add(List->GetChildAt(Row));
			Filter(*Search, *List, Catalog[Scene]);
			Step = EStep::PressScene;
			return false;
		}

		if (!Catalog.IsValidIndex(Scene) || !Catalog.IsValidIndex(Other)) return Fail(TEXT("Catalog changed during switch"));
		if (Rows.Num() != List->GetChildrenCount()) return Fail(TEXT("A filter changed the button count"));
		for (int32 Row = 0; Row < Rows.Num(); ++Row)
		{
			if (Rows[Row].Get() != List->GetChildAt(Row)) return Fail(TEXT("A filter replaced a unit button"));
		}

		if (Step == EStep::PressScene || Step == EStep::PressOther)
		{
			const int32 Index = Step == EStep::PressScene ? Scene : Other;
			auto* Button = Cast<UMassBattleGalleryUnitButton>(List->GetChildAt(Catalog[Index].RowSlot));
			if (!Button || !Button->IsVisible()) return Fail(TEXT("The matched unit has no visible button"));
			const FGeometry& Geometry = Button->GetCachedGeometry();
			if (!Search->HasKeyboardFocus() && !Search->HasFocusedDescendants())
				return Fail(TEXT("Search did not receive keyboard focus before the first click"));
			const FVector2D Size = Geometry.GetLocalSize();
			if (Size.IsNearlyZero()) return false;
			const FVector2D Point = Geometry.LocalToAbsolute(Size * 0.5f);
			auto& Slate = FSlateApplication::Get();
			FWidgetPath Path = Slate.LocateWindowUnderMouse(Point, Slate.GetInteractiveTopLevelWindows(), false, 0);
			if (!Path.ContainsWidget(Button->GetCachedWidget().Get())) return false;
			TSet<FKey> Pressed{EKeys::LeftMouseButton};
			const auto Pointer = [&]()
			{
				return FPointerEvent(FSlateApplication::CursorPointerIndex, Point, Point, Pressed,
					EKeys::LeftMouseButton, 0.f, FModifierKeysState(), TOptional<int32>(0));
			};
			const bool bHandled = Slate.RoutePointerDownEvent(Path, Pointer()).IsEventHandled();
			Pressed.Reset();
			Slate.RoutePointerUpEvent(Path, Pointer());
			if (!bHandled || Stage->GetSelectedCatalogIndex(false) != Index)
				return Fail(TEXT("The first press after using search did not select the requested row"));
			Step = Step == EStep::PressScene ? EStep::WaitBinding : EStep::CheckRelease;
			PressedFrame = Frame;
			return false;
		}

		if (Frame == PressedFrame) return false;
		if (Step == EStep::WaitBinding)
		{
			if (Stage->GetPrimaryUnit() != Catalog[Scene].Unit.Get()) return false;
			auto* Component = UMassBattleAgentComponent::GetComponentFromEntityHandle(Stage, Stage->PrimaryEntity);
			if (!Component || !Component->GetOwner() || Component->GetOwner()->IsHidden()) return false;
			OldActor = Component->GetOwner();
			OldUnit = Stage->PrimaryEntity;
			OldTarget = Stage->SecondaryEntity;
			Stage->QueueCatalogUnit(Catalog[Other].Unit, false);
			Stage->QueueCatalogUnit(Catalog[Scene].Unit, false);
			PressedFrame = Frame;
			Step = EStep::CheckCoalescing;
			return false;
		}
		if (Step == EStep::CheckCoalescing)
		{
			if (OldUnit != Stage->PrimaryEntity || OldTarget != Stage->SecondaryEntity)
				return Fail(TEXT("A-B-A in one logic frame replaced the original pair"));
			Filter(*Search, *List, Catalog[Other]);
			Step = EStep::PressOther;
			return false;
		}

		UMassAPISubsystem* Mass = UMassAPISubsystem::GetPtr(Stage);
		if (Stage->GetPrimaryUnit() != Catalog[Other].Unit.Get() || !Mass) return false;
		if (Mass->IsValid(OldUnit) || Mass->IsValid(OldTarget)) return false;
		Test->TestTrue(TEXT("Old model was returned or destroyed"), !OldActor.IsValid() || OldActor->IsHidden());
		Test->TestTrue(TEXT("New unit and sandbag exist"), Mass->IsValid(Stage->PrimaryEntity)
			&& Mass->IsValid(Stage->SecondaryEntity) && Stage->PrimaryEntity != Stage->SecondaryEntity);
		auto* Player = Stage->GetWorld()->GetFirstPlayerController();
		auto* Arm = Gallery->GalleryPawn->FindComponentByClass<USpringArmComponent>();
		Test->TestTrue(TEXT("Player views the gallery pawn"), Player && Player->GetViewTarget() == Gallery->GalleryPawn.Get());
		Test->TestTrue(TEXT("Switching unit applies its own camera distance"),
			Arm && FMath::IsNearlyEqual(Arm->TargetArmLength, FMath::Max(64.f, 2.4f * Stage->GetStageFramingRadius()), 0.01f));
		Test->TestTrue(TEXT("Player camera pivots around the displayed unit"),
			Gallery->GalleryPawn->GetActorLocation().Equals(Stage->PrimarySpawnLocation, 0.01));
		Search->SetText(FText::GetEmpty());
		return true;
	}

private:
	static void Filter(UEditableTextBox& Search, UScrollBox& List, const FMassBattleGalleryUnitEntry& Entry)
	{
		Search.SetKeyboardFocus();
		Search.SetText(FText::FromString(Entry.ObjectPath));
		List.ScrollToStart();
	}

	bool Fail(const FString& Message)
	{
		Test->AddError(Message);
		return true;
	}

	enum class EStep { Start, PressScene, WaitBinding, CheckCoalescing, PressOther, CheckRelease };
	EStep Step = EStep::Start;
	FAutomationTestBase* Test;
	const double Deadline = FPlatformTime::Seconds() + 60.0;
	TWeakObjectPtr<UMassBattleUnitGalleryWorldSubsystem> Gallery;
	TArray<TWeakObjectPtr<UWidget>> Rows;
	TWeakObjectPtr<AActor> OldActor;
	FEntityHandle OldUnit;
	FEntityHandle OldTarget;
	int32 Scene = INDEX_NONE;
	int32 Other = INDEX_NONE;
	int32 PressedFrame = INDEX_NONE;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGalleryLiveSwitchTest, "MassBattle.UnitGallery.LiveSwitch",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FGalleryLiveSwitchTest::RunTest(const FString&)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryNoSave")))
	{
		AddError(TEXT("Launch the gallery with -MassBattleGalleryNoSave so test selections stay local to this run."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FGallerySwitchCommand(this));
	return true;
}
#endif
