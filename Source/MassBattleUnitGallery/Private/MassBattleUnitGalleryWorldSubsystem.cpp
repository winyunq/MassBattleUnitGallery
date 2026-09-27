#include "MassBattleUnitGalleryWorldSubsystem.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "MassBattleUnitGalleryPawn.h"
#include "MassBattleUnitGallerySettings.h"
#include "MassBattleUnitGalleryStage.h"
#include "MassBattleUnitGalleryWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"

void UMassBattleUnitGalleryWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (IsGalleryWorld(InWorld))
	{
		InWorld.GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(
			this, &UMassBattleUnitGalleryWorldSubsystem::InitializeGallery));
	}
}

void UMassBattleUnitGalleryWorldSubsystem::Deinitialize()
{
	if (GalleryWidget)
	{
		GalleryWidget->RemoveFromParent();
		GalleryWidget = nullptr;
	}
	if (IsValid(Stage))
	{
		Stage->Destroy();
	}
	if (IsValid(GalleryPawn))
	{
		GalleryPawn->Destroy();
	}
	for (AActor* Renderer : SpawnedBatchFxRenderers)
	{
		if (IsValid(Renderer))
		{
			Renderer->Destroy();
		}
	}
	SpawnedBatchFxRenderers.Reset();
	Stage = nullptr;
	GalleryPawn = nullptr;
	Super::Deinitialize();
}

bool UMassBattleUnitGalleryWorldSubsystem::IsGalleryWorld(const UWorld& World) const
{
	if (World.WorldType != EWorldType::PIE
		&& World.WorldType != EWorldType::Game
		&& World.WorldType != EWorldType::GamePreview)
	{
		return false;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGallery")))
	{
		return true;
	}
	const FString MapToken = GetDefault<UMassBattleUnitGallerySettings>()->GalleryMapName.ToString();
	return !MapToken.IsEmpty() && World.GetMapName().Contains(MapToken, ESearchCase::IgnoreCase);
}

void UMassBattleUnitGalleryWorldSubsystem::InitializeGallery()
{
	UWorld* World = GetWorld();
	if (!World || Stage || GalleryPawn)
	{
		return;
	}

	APlayerController* PlayerController = World->GetFirstPlayerController();
	if (!PlayerController)
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(
			this, &UMassBattleUnitGalleryWorldSubsystem::InitializeGallery));
		return;
	}

	APawn* PreviousPawn = PlayerController->GetPawn();
	GalleryPawn = World->SpawnActor<AMassBattleUnitGalleryPawn>(
		AMassBattleUnitGalleryPawn::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	if (GalleryPawn)
	{
		PlayerController->Possess(GalleryPawn);
		if (PreviousPawn && PreviousPawn != GalleryPawn)
		{
			PreviousPawn->Destroy();
		}
	}

	PlayerController->bShowMouseCursor = true;
	FInputModeGameAndUI GalleryInputMode;
	GalleryInputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	GalleryInputMode.SetHideCursorDuringCapture(false);
	PlayerController->SetInputMode(GalleryInputMode);
	InitializeBatchFxRenderers(*World);

	for (TActorIterator<AMassBattleUnitGalleryStage> It(World); It; ++It)
	{
		Stage = *It;
		break;
	}
	if (!Stage)
	{
		Stage = World->SpawnActor<AMassBattleUnitGalleryStage>(
			AMassBattleUnitGalleryStage::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	}
	if (GalleryPawn && Stage)
	{
		GalleryPawn->SetGalleryStage(Stage);
		GalleryPawn->FrameStage(Stage->GetStageFocusLocation(), Stage->GetStageFramingRadius());
	}

	TSubclassOf<UMassBattleUnitGalleryWidget> WidgetClass =
		GetDefault<UMassBattleUnitGallerySettings>()->GalleryWidgetClass.LoadSynchronous();
	if (!WidgetClass)
	{
		WidgetClass = LoadClass<UMassBattleUnitGalleryWidget>(
			nullptr,
			TEXT("/MassBattleUnitGallery/UI/WBP_MassBattleUnitGallery.WBP_MassBattleUnitGallery_C"));
	}
	if (!WidgetClass)
	{
		WidgetClass = UMassBattleUnitGalleryWidget::StaticClass();
	}
	GalleryWidget = CreateWidget<UMassBattleUnitGalleryWidget>(PlayerController, WidgetClass);
	if (GalleryWidget)
	{
		GalleryWidget->SetStage(Stage);
		// Automated visual QA can capture an unobstructed unit/reference image.
		// The stage and MassBattleFrame behavior loop remain active without UMG.
		if (!FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryHideUI")))
		{
			GalleryWidget->AddToViewport(1000);
		}
	}
}

void UMassBattleUnitGalleryWorldSubsystem::InitializeBatchFxRenderers(UWorld& World)
{
	const UMassBattleUnitGallerySettings* Settings = GetDefault<UMassBattleUnitGallerySettings>();
	for (const TSoftClassPtr<AActor>& SoftRendererClass : Settings->BatchFxRendererClasses)
	{
		UClass* RendererClass = SoftRendererClass.LoadSynchronous();
		if (!RendererClass)
		{
			continue;
		}

		bool bAlreadyPresent = false;
		for (TActorIterator<AActor> It(&World, RendererClass); It; ++It)
		{
			bAlreadyPresent = true;
			break;
		}
		if (bAlreadyPresent)
		{
			continue;
		}

		if (AActor* Renderer = World.SpawnActor<AActor>(RendererClass, FTransform::Identity))
		{
			SpawnedBatchFxRenderers.Add(Renderer);
		}
	}
}
