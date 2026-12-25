#include "MassBattleUnitGalleryStage.h"

#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "DataAssets/MassBattleAgentConfigDataAsset.h"
#include "Components/RectLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/MassBattleAgentComponent.h"
#include "Engine/TextureCube.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Fragments/Animation.h"
#include "Fragments/Attack.h"
#include "Fragments/Chase.h"
#include "Fragments/Health.h"
#include "Fragments/LOD.h"
#include "Fragments/Move.h"
#include "Fragments/Patrol.h"
#include "Fragments/Reinforce.h"
#include "Fragments/Render.h"
#include "Fragments/Return.h"
#include "Fragments/Trace.h"
#include "Fragments/Transform.h"
#include "FuncLibs/MassBattleFuncLib.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "MassAPISubsystem.h"
#include "MassBattleStructs.h"
#include "Rendering/MassBattleSceneModel.h"
#include "MBSTSingleTurretBlueprintLibrary.h"
#include "MBSTSingleTurretTypes.h"
#include "MassBattleUnitGalleryPawn.h"
#include "MassBattleUnitGallerySettings.h"
#include "MassBattleUnitGallerySubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Tasks/MassBattleBPTaskAgentsChaseAttack.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"
#include "Subsystems/MassBattleAgentSubsystem.h"
#include "Subsystems/MassBattleSubsystem.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogMassBattleUnitGallery, Log, All);

namespace
{
	const TCHAR* GallerySessionSection = TEXT("MassBattleUnitGallery.Session");

	// Gallery distances are centre-to-centre. Leave the asset and laboratory spacing untouched.
	float GalleryDistance(float Range, float NoRangeDistance)
	{
		return Range > 0.0f ? Range : FMath::Max(1.0f, NoRangeDistance);
	}

	FVector GalleryTarget(const FVector& Origin, const FRotator& Facing, float Range)
	{
		return Origin + Facing.Vector() * Range;
	}

	float GalleryRadius(float Range, float UnitSize)
	{
		// FrameStage uses a 2.4x arm. Only the selected model sets the minimum.
		return FMath::Max(0.75f * Range, 1.35f * UnitSize);
	}

	// Mass owns both sides of the actor binding. Only the agent subsystem may
	// deinitialize a bound component or insert its actor in the pool.
	void QueuePreviewRecycle(FVisualizing& Binding, const FEntityHandle& Entity, int32 UID,
		TQueue<FAgentSpawnRequest, EQueueMode::Mpsc>& Recycles)
	{
		if (Binding.bIsBindingActorSwappable)
		{
			Binding.BindingActorClassPtr = nullptr;
			if (Binding.BindingActorPtr)
			{
				Recycles.Enqueue(FAgentSpawnRequest{Entity, UID});
			}
		}
	}

	void ConfigureGalleryUnit(UMassBattleAgentConfigDataAsset& Preview)
	{
		// Spawn with the fragments the Mass behavior and animation processors require.
		// Static assets otherwise omit both FMoving and FChase when the template is built.
		Preview.Behavior.OnBirth = EBehaviorChoice::Idle;
		Preview.Move.bEnable = true;
		if (Preview.Move.XY.MoveSpeed == 0.0f)
		{
			Preview.Move.XY.MoveSpeed = FMove().XY.MoveSpeed;
		}
		Preview.Move.XY.bStopActiveMovement = true;
		Preview.Move.Z.bEnable = false;
		// A new preview of the same aircraft should keep the same framing.
		if (Preview.Move.Z.bCanFly)
		{
			const float Height = (Preview.Move.Z.FlyHeight.X + Preview.Move.Z.FlyHeight.Y) * 0.5f;
			Preview.Move.Z.FlyHeight = FVector2f(Height, Height);
		}
		Preview.Chase.bEnable = false;
		Preview.Trace.bEnable = false;
	}

	int32 SelectVariant(const TArray<int32>& Slots, int32 Previous, EMassBattleGalleryPlaybackMode Mode)
	{
		// For a group click there is no previous slot. Subsequent draws exclude the last one.
		if (Slots.IsEmpty())
		{
			return INDEX_NONE;
		}
		const int32 Index = Slots.IndexOfByKey(Previous);
		if (Mode == EMassBattleGalleryPlaybackMode::Random && Slots.Num() > 1)
		{
			const int32 Draw = FMath::RandHelper(Slots.Num() - (Index != INDEX_NONE ? 1 : 0));
			return Slots[Draw + (Index != INDEX_NONE && Draw >= Index ? 1 : 0)];
		}
		if (Mode == EMassBattleGalleryPlaybackMode::Sequential)
		{
			return Slots[(Index + 1) % Slots.Num()];
		}
		return Slots[Index == INDEX_NONE ? 0 : Index];
	}

	void LimitAttackToSlot(FAnimData& Attacks, int32 Slot)
	{
		// Mass chooses from the available slots each round. Preserve the original slot
		// number so timing and animation-specific effects continue to match.
		static constexpr FVector4f FAnimData::* Members[] = {
			&FAnimData::Anim0, &FAnimData::Anim1, &FAnimData::Anim2, &FAnimData::Anim3,
			&FAnimData::Anim4, &FAnimData::Anim5, &FAnimData::Anim6, &FAnimData::Anim7
		};
		static_assert(UE_ARRAY_COUNT(Members) == AnimationHelpers::SlotsPerBucket);
		const FVector4f Selected = AnimationHelpers::GetDataFromIndex(Attacks, Slot);
		Attacks = FAnimData();
		Attacks.*Members[Slot] = Selected;
	}

	FText UnitName(const UMassBattleAgentConfigDataAsset* Unit)
	{
		if (!Unit)
		{
			return NSLOCTEXT("MassBattleUnitGallery", "NoUnit", "未选择");
		}

		return GetMassBattleGalleryUnitDisplayName(Unit);
	}

	UMassBattleAgentConfigDataAsset* LoadUnitFromPath(const FString& ObjectPath)
	{
		return ObjectPath.IsEmpty()
			? nullptr
			: LoadObject<UMassBattleAgentConfigDataAsset>(nullptr, *ObjectPath);
	}

	bool ParseBehaviorName(const FString& Value, EMassBattleGalleryBehavior& OutBehavior)
	{
		static const TPair<const TCHAR*, EMassBattleGalleryBehavior> Names[] = {
			{ TEXT("Idle"), EMassBattleGalleryBehavior::Idle },
			{ TEXT("Move"), EMassBattleGalleryBehavior::Move },
			{ TEXT("Fall"), EMassBattleGalleryBehavior::Fall },
			{ TEXT("Appear"), EMassBattleGalleryBehavior::Appear },
			{ TEXT("Attack"), EMassBattleGalleryBehavior::Attack },
			{ TEXT("Hit"), EMassBattleGalleryBehavior::Hit },
			{ TEXT("Death"), EMassBattleGalleryBehavior::Death },
			{ TEXT("Other"), EMassBattleGalleryBehavior::Other }
		};
		for (const TPair<const TCHAR*, EMassBattleGalleryBehavior>& Pair : Names)
		{
			if (Value.Equals(Pair.Key, ESearchCase::IgnoreCase))
			{
				OutBehavior = Pair.Value;
				return true;
			}
		}
		return false;
	}

	bool ParsePlaybackName(const FString& Value, EMassBattleGalleryPlaybackMode& OutMode)
	{
		if (Value.Equals(TEXT("Sequential"), ESearchCase::IgnoreCase))
		{
			OutMode = EMassBattleGalleryPlaybackMode::Sequential;
			return true;
		}
		if (Value.Equals(TEXT("Random"), ESearchCase::IgnoreCase))
		{
			OutMode = EMassBattleGalleryPlaybackMode::Random;
			return true;
		}
		if (Value.Equals(TEXT("Repeat"), ESearchCase::IgnoreCase)
			|| Value.Equals(TEXT("RepeatOne"), ESearchCase::IgnoreCase))
		{
			OutMode = EMassBattleGalleryPlaybackMode::RepeatOne;
			return true;
		}
		return false;
	}
}

AMassBattleUnitGalleryStage::AMassBattleUnitGalleryStage()
{
	PrimaryActorTick.bCanEverTick = true;
	// Actor tick is reserved for optional diagnostics. Mass supplies the preview clock.
	PrimaryActorTick.TickInterval = 0.0f;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	PrimaryActorTick.EndTickGroup = TG_PostUpdateWork;
	// The platform is the entire visible world. Its deck is the only queryable
	// WorldStatic surface required by MassBattleFrame's ground probes.
	SetActorEnableCollision(true);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GallerySceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshFinder(
		TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* CylinderMesh = CylinderMeshFinder.Succeeded() ? CylinderMeshFinder.Object : nullptr;
	static ConstructorHelpers::FObjectFinder<UTextureCube> NeutralCubemapFinder(
		TEXT("/Engine/EngineResources/DefaultTextureCube.DefaultTextureCube"));

	auto ConfigureMesh = [](UStaticMeshComponent* Component, USceneComponent* Parent, UStaticMesh* Mesh)
	{
		Component->SetupAttachment(Parent);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCastShadow(true);
	};

	StageDeck = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StageDeck"));
	ConfigureMesh(StageDeck, SceneRoot, CylinderMesh);
	StageDeck->SetRelativeLocation(FVector(0.0f, 0.0f, 12.0f));
	StageDeck->SetRelativeScale3D(FVector(8.0f, 8.0f, 0.24f));
	StageDeck->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	StageDeck->SetCollisionObjectType(ECC_WorldStatic);
	StageDeck->SetCollisionResponseToAllChannels(ECR_Block);

	OverheadSpotLight = CreateDefaultSubobject<USpotLightComponent>(TEXT("GalleryOverheadSpotLight"));
	OverheadSpotLight->SetupAttachment(SceneRoot);
	OverheadSpotLight->SetRelativeLocation(FVector(300.0f, 300.0f, 950.0f));
	OverheadSpotLight->SetRelativeRotation(
		(FVector(0.0f, 0.0f, 120.0f) - OverheadSpotLight->GetRelativeLocation()).Rotation());
	OverheadSpotLight->SetIntensity(70000.0f);
	OverheadSpotLight->SetAttenuationRadius(2600.0f);
	OverheadSpotLight->SetInnerConeAngle(32.0f);
	OverheadSpotLight->SetOuterConeAngle(68.0f);
	OverheadSpotLight->SetSourceRadius(140.0f);
	OverheadSpotLight->SetSoftSourceRadius(260.0f);
	OverheadSpotLight->SetLightColor(FLinearColor::White);
	OverheadSpotLight->SetIndirectLightingIntensity(2.5f);
	OverheadSpotLight->SetCastShadows(true);

	// A neutral specified cubemap supplies true global diffuse illumination. It
	// remains independent of the black world background and lights every orbit
	// angle consistently without introducing a sky or a blue environmental tint.
	GlobalDiffuseLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("GalleryGlobalDiffuseLight"));
	GlobalDiffuseLight->SetupAttachment(SceneRoot);
	GlobalDiffuseLight->SourceType = ESkyLightSourceType::SLS_SpecifiedCubemap;
	GlobalDiffuseLight->SetCubemap(NeutralCubemapFinder.Succeeded() ? NeutralCubemapFinder.Object : nullptr);
	GlobalDiffuseLight->SetIntensity(2.5f);
	GlobalDiffuseLight->SetLightColor(FLinearColor::White);
	GlobalDiffuseLight->bLowerHemisphereIsBlack = false;
	GlobalDiffuseLight->SetLowerHemisphereColor(FLinearColor(0.35f, 0.35f, 0.35f, 1.0f));
	GlobalDiffuseLight->SetIndirectLightingIntensity(1.0f);
	GlobalDiffuseLight->SetCastShadows(false);

	// A very soft white frontal fill preserves facial and weapon detail while the
	// skylight provides the global component and the spotlight defines the stage.
	WhiteFillLight = CreateDefaultSubobject<URectLightComponent>(TEXT("GalleryWhiteFillLight"));
	WhiteFillLight->SetupAttachment(SceneRoot);
	WhiteFillLight->SetRelativeLocation(FVector(520.0f, 360.0f, 620.0f));
	WhiteFillLight->SetRelativeRotation(
		(FVector(0.0f, 0.0f, 130.0f) - WhiteFillLight->GetRelativeLocation()).Rotation());
	WhiteFillLight->SetIntensity(3200.0f);
	WhiteFillLight->SetAttenuationRadius(2200.0f);
	WhiteFillLight->SetSourceWidth(520.0f);
	WhiteFillLight->SetSourceHeight(420.0f);
	WhiteFillLight->SetBarnDoorAngle(75.0f);
	WhiteFillLight->SetLightColor(FLinearColor::White);
	WhiteFillLight->SetCastShadows(false);
}

void AMassBattleUnitGalleryStage::BeginPlay()
{
	Super::BeginPlay();
	// Authored and dynamically spawned stages share the same horizontal origin.
	SetActorLocation(
		FVector(0.0f, 0.0f, GetActorLocation().Z),
		false,
		nullptr,
		ETeleportType::TeleportPhysics);
	SetActorTickEnabled(FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryDiagnostics")));
	ApplyStageMaterials();
	if (InitializeReferencePreview())
	{
		return;
	}
	// This delegate runs before the agent binding and recycling queues are drained.
	UMassBattleSubsystem* Battle = UMassBattleSubsystem::GetPtr(this);
	if (!Battle)
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "MissingBattle", "图鉴关卡未启动 MassBattle。"));
		return;
	}
	Battle->MassBattleTick.AddUniqueDynamic(this, &AMassBattleUnitGalleryStage::HandleMassBattleTick);
	CatalogSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMassBattleUnitGallerySubsystem>() : nullptr;
	InitializeSelection();
}

void AMassBattleUnitGalleryStage::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UMassBattleSubsystem* Battle = UMassBattleSubsystem::GetPtr(this))
	{
		Battle->MassBattleTick.RemoveDynamic(this, &AMassBattleUnitGalleryStage::HandleMassBattleTick);
	}
	SaveSessionState();
	DestroyCurrentMassUnits();
	if (ReferenceSkeletalMeshActor)
	{
		ReferenceSkeletalMeshActor->Destroy();
		ReferenceSkeletalMeshActor = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AMassBattleUnitGalleryStage::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (ReferenceSkeletalMeshActor)
	{
		return;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryDiagnostics")))
	{
		if (auto* Bound = UMassBattleAgentComponent::GetComponentFromEntityHandle(this, PrimaryEntity))
		{
			for (auto* Mesh : TInlineComponentArray<USkeletalMeshComponent*>(Bound->GetOwner()))
				AddTickPrerequisiteComponent(Mesh);
		}
		FixedStageDiagnosticAccumulator += DeltaSeconds;
		const auto* GalleryAPI = UMassAPISubsystem::GetPtr(this);
		const auto* CurrentFire = GalleryAPI && GalleryAPI->IsValid(PrimaryEntity)
			? GalleryAPI->GetFragmentPtr<FMBSTMobileFireState>(PrimaryEntity) : nullptr;
		const int32 Sequence = CurrentFire ? CurrentFire->ShotSequence : 0;
		const bool bNewShot = Sequence != LastDiagnosticShot;
		LastDiagnosticShot = Sequence;
		if (bNewShot || FixedStageDiagnosticAccumulator >= 2.0f)
		{
			FixedStageDiagnosticAccumulator = 0.0f;
			UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
			const FLocating* PrimaryLocation = MassAPI
				? MassAPI->GetFragmentPtr<FLocating>(PrimaryEntity)
				: nullptr;
			if (PrimaryLocation)
			{
				const float WorldXYError = FVector2D(
					PrimaryLocation->Location.X,
					PrimaryLocation->Location.Y).Size();
				const float HistoryXYError = FMath::Max(
					FVector2D(PrimaryLocation->PreLocation.X, PrimaryLocation->PreLocation.Y).Size(),
					FVector2D(PrimaryLocation->InitialLocation.X, PrimaryLocation->InitialLocation.Y).Size());
				UE_LOG(LogMassBattleUnitGallery, Display,
					TEXT("World-origin invariant: Stage=(%.3f,%.3f) Primary=(%.3f,%.3f,%.3f) Pre=(%.3f,%.3f) Initial=(%.3f,%.3f) WorldXYError=%.6f HistoryXYError=%.6f"),
					GetActorLocation().X,
					GetActorLocation().Y,
					PrimaryLocation->Location.X,
					PrimaryLocation->Location.Y,
					PrimaryLocation->Location.Z,
					PrimaryLocation->PreLocation.X,
					PrimaryLocation->PreLocation.Y,
					PrimaryLocation->InitialLocation.X,
					PrimaryLocation->InitialLocation.Y,
					WorldXYError,
					HistoryXYError);
				if (CurrentAction == EMassBattleGalleryAction::CombatAttack && MassAPI->IsValid(SecondaryEntity))
				{
					if (const FLocating* Target = MassAPI->GetFragmentPtr<FLocating>(SecondaryEntity))
					{
						const FMBSTMobileFireState* Fire = MassAPI->GetFragmentPtr<FMBSTMobileFireState>(PrimaryEntity);
						const FMoving* Moving = MassAPI->GetFragmentPtr<FMoving>(PrimaryEntity);
						UE_LOG(LogMassBattleUnitGallery, Display,
							TEXT("Range preview: Range=%.3f Distance=%.3f TargetZ=%.3f MobileShots=%d Speed=%.2f Hold=%d MoveTask=%u Moving=%d Stop=%d Appearing=%d YawError=%.1f PitchError=%.1f"),
							CurrentUnitDistance, FVector::Dist(PrimaryLocation->Location, Target->Location),
							Target->Location.Z, Fire ? Fire->ShotSequence : 0,
							Moving ? Moving->CurrentVelocity.Size2D() : 0.0f,
							Fire && Fire->bMovementHoldRequested,
							Moving ? Moving->ActiveMoveToTaskID : 0,
							Moving && Moving->bMovingToGoal,
							Moving && Moving->bStopActiveMovement,
							MassAPI->HasFlag(PrimaryEntity, TEXT("Appearing")),
							Fire ? Fire->LastYawErrorDegrees : 0.0f,
							Fire ? Fire->LastPitchErrorDegrees : 0.0f);
					}
				}

				if (CurrentBehavior == EMassBattleGalleryBehavior::Move)
				{
					if (const FMoving* Moving = MassAPI->GetFragmentPtr<FMoving>(PrimaryEntity))
					{
						UE_LOG(LogMassBattleUnitGallery, Display,
							TEXT("Move preview: Goal=(%.2f,%.2f,%.2f) Velocity=(%.2f,%.2f) Desired=(%.2f,%.2f) Task=%u Moving=%d Stopped=%d Falling=%d PlayerDriven=%d Obstacle=%d"),
							Moving->Goal.X, Moving->Goal.Y, Moving->Goal.Z,
							Moving->CurrentVelocity.X, Moving->CurrentVelocity.Y,
							Moving->DesiredVelocity.X, Moving->DesiredVelocity.Y,
							Moving->ActiveMoveToTaskID, Moving->bMovingToGoal, Moving->bStopActiveMovement,
							MassAPI->HasFlag(PrimaryEntity, TEXT("Falling")), MassAPI->HasFlag(PrimaryEntity, TEXT("PlayerDriven")),
							Moving->bCachedTouchingObst);
						if (const FMove* Move = MassAPI->GetFragmentPtr<FMove>(PrimaryEntity))
						{
							UE_LOG(LogMassBattleUnitGallery, Display,
								TEXT("Move preview gate: Enabled=%d ComponentDriven=%d Speed=%.2f Acceptance=%.2f MoveState=%d Path=%d Appearing=%d Sleeping=%d Attacking=%d Dying=%d"),
								Move->bEnable, Moving->bComponentDrivenPosition, Move->XY.MoveSpeed, Move->XY.AcceptanceRadius,
								static_cast<int32>(Moving->MoveState), MassAPI->HasFlag(PrimaryEntity, TEXT("AStarMovingTo")),
								MassAPI->HasFlag(PrimaryEntity, TEXT("Appearing")), MassAPI->HasFlag(PrimaryEntity, TEXT("Sleeping")),
								MassAPI->HasFlag(PrimaryEntity, TEXT("Attacking")), MassAPI->HasFlag(PrimaryEntity, TEXT("Dying")));
						}
					}
				}

				if (MassAPI->HasTag<FMBSTSingleTurretTag>(PrimaryEntity))
				{
					const FRotating* BodyRotation =
						MassAPI->GetFragmentPtr<FRotating>(PrimaryEntity);
					const FMBSTSingleTurretState* TurretState =
						MassAPI->GetFragmentPtr<FMBSTSingleTurretState>(PrimaryEntity);
					FMBSTSingleTurretPose Pose;
					auto* Binding = UMassBattleAgentComponent::GetComponentFromEntityHandle(this, PrimaryEntity);
					if (Binding && UMBSTSingleTurretBlueprintLibrary::GetSingleTurretPose(this, PrimaryEntity, Pose))
					{
						for (auto* Part : TInlineComponentArray<USkeletalMeshComponent*>(Binding->GetOwner()))
						{
							for (FName Socket : { FName(TEXT("FX_Muzzle")), FName(TEXT("Muzzle")) })
							{
								if (!Part->DoesSocketExist(Socket)) continue;
								const FVector Point = Part->GetSocketLocation(Socket);
								UE_LOG(LogMassBattleUnitGallery, Display,
									TEXT("Gallery socket %s local=%s world=%s Mass=%s gap=%.6f cm"),
									*Socket.ToString(), *Binding->GetComponentTransform().InverseTransformPosition(Point).ToString(),
									*Point.ToString(), *Pose.MuzzleWorld.GetLocation().ToString(), FVector::Dist(Point, Pose.MuzzleWorld.GetLocation()));
							}
						}
					}
					UE_LOG(LogMassBattleUnitGallery, Display,
						TEXT("Static single-turret invariant: BodyYaw=%.6f CurrentTurretYaw=%.6f TargetTurretYaw=%.6f Z=%.6f InitialZ=%.6f"),
						BodyRotation ? BodyRotation->Rotation.Yaw : 0.0f,
						TurretState ? TurretState->CurrentYawDegrees : 0.0f,
						TurretState ? TurretState->TargetYawDegrees : 0.0f,
						PrimaryLocation->Location.Z,
						PrimaryLocation->InitialLocation.Z);
				}
			}
		}
	}
}

bool AMassBattleUnitGalleryStage::InitializeReferencePreview()
{
	FString SkeletalMeshPath;
	if (!FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryReferenceSkeletalMesh="), SkeletalMeshPath))
	{
		return false;
	}

	SkeletalMeshPath.TrimQuotesInline();
	USkeletalMesh* SkeletalMesh = LoadObject<USkeletalMesh>(nullptr, *SkeletalMeshPath);
	if (!SkeletalMesh)
	{
		SetStatus(FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "ReferenceMeshMissing", "无法加载参考 SkeletalMesh：{0}"),
			FText::FromString(SkeletalMeshPath)));
		TryScheduleCommandLineScreenshot();
		return true;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Name = MakeUniqueObjectName(GetWorld(), ASkeletalMeshActor::StaticClass(), TEXT("MassBattleGallerySourceReference"));
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	PrimarySpawnLocation = GetDisplaySurfaceOrigin();
	ReferenceSkeletalMeshActor = GetWorld()->SpawnActor<ASkeletalMeshActor>(
		ASkeletalMeshActor::StaticClass(),
		PrimarySpawnLocation,
		FRotator::ZeroRotator,
		SpawnParameters);
	USkeletalMeshComponent* SkeletalComponent = ReferenceSkeletalMeshActor
		? ReferenceSkeletalMeshActor->GetSkeletalMeshComponent()
		: nullptr;
	if (!SkeletalComponent)
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "ReferenceActorFailed", "无法创建参考 SkeletalMeshActor。"));
		TryScheduleCommandLineScreenshot();
		return true;
	}

	SkeletalComponent->SetSkeletalMeshAsset(SkeletalMesh);
	SkeletalComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkeletalComponent->SetGenerateOverlapEvents(false);
	SkeletalComponent->SetCastShadow(true);

	FString AnimationPath;
	UAnimSequence* Animation = nullptr;
	if (FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryReferenceAnimation="), AnimationPath))
	{
		AnimationPath.TrimQuotesInline();
		Animation = LoadObject<UAnimSequence>(nullptr, *AnimationPath);
	}
	float ReferenceTime = 0.0f;
	FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryReferenceTime="), ReferenceTime);
	if (Animation)
	{
		SkeletalComponent->PlayAnimation(Animation, true);
		SkeletalComponent->SetPosition(FMath::Clamp(ReferenceTime, 0.0f, Animation->GetPlayLength()), false);
		SkeletalComponent->SetPlayRate(
			FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryReferencePlay")) ? 1.0f : 0.0f);
		SkeletalComponent->TickAnimation(0.0f, false);
		SkeletalComponent->RefreshBoneTransforms();
		SkeletalComponent->UpdateBounds();
	}

	SetStatus(FText::Format(
		NSLOCTEXT("MassBattleUnitGallery", "ReferenceReady", "源 SkeletalMesh 参考：{0} · 动画 {1} · 时间 {2}s"),
		FText::FromString(SkeletalMesh->GetName()),
		FText::FromString(Animation ? Animation->GetName() : TEXT("RefPose")),
		FText::AsNumber(ReferenceTime)));
	UpdateCameraFraming();
	TryScheduleCommandLineScreenshot();
	OnStageChanged.Broadcast();
	return true;
}

void AMassBattleUnitGalleryStage::InitializeSelection()
{
	if (!CatalogSubsystem)
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "NoCatalogSubsystem", "无法创建 MassBattleFrame 单位目录。"));
		return;
	}

	CatalogSubsystem->RefreshCatalog();
	if (!CatalogSubsystem->IsCatalogReady())
	{
		bWaitingForCatalog = true;
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "CatalogScanning", "正在自动扫描项目中的 MassBattle AgentConfig…"));
		return;
	}
	bWaitingForCatalog = false;

	const UMassBattleUnitGallerySettings* Settings = GetDefault<UMassBattleUnitGallerySettings>();
	PrimaryUnit = Settings->DefaultPrimaryUnit.LoadSynchronous();
	SecondaryUnit = Settings->DefaultSecondaryUnit.LoadSynchronous();
	GallerySandbagUnit = Settings->GallerySandbagUnit.LoadSynchronous();
	// The Mass target snapshot reads FMove even for a stationary target. Create
	// the passive template once per stage and leave the catalog asset untouched.
	if (GallerySandbagUnit)
	{
		GallerySandbagUnit = DuplicateObject<UMassBattleAgentConfigDataAsset>(GallerySandbagUnit.Get(), this);
		GallerySandbagUnit->SetFlags(RF_Transient);
		ConfigureGalleryUnit(*GallerySandbagUnit);
	}

	FString SavedPrimaryPath;
	FString SavedSecondaryPath;
	int32 SavedAction = static_cast<int32>(EMassBattleGalleryAction::Idle);
	int32 SavedViewMode = static_cast<int32>(EMassBattleGalleryViewMode::Gallery);
	int32 SavedBehavior = static_cast<int32>(EMassBattleGalleryBehavior::Idle);
	int32 SavedPlaybackMode = static_cast<int32>(EMassBattleGalleryPlaybackMode::RepeatOne);
	int32 SavedBehaviorSlot = 0;
	bool bSavedBehaviorPreview = false;
	if (GConfig)
	{
		GConfig->GetString(GallerySessionSection, TEXT("PrimaryUnit"), SavedPrimaryPath, GGameUserSettingsIni);
		GConfig->GetString(GallerySessionSection, TEXT("SecondaryUnit"), SavedSecondaryPath, GGameUserSettingsIni);
		GConfig->GetInt(GallerySessionSection, TEXT("LastAction"), SavedAction, GGameUserSettingsIni);
		GConfig->GetInt(GallerySessionSection, TEXT("ViewMode"), SavedViewMode, GGameUserSettingsIni);
		GConfig->GetBool(GallerySessionSection, TEXT("BehaviorPreview"), bSavedBehaviorPreview, GGameUserSettingsIni);
		GConfig->GetInt(GallerySessionSection, TEXT("Behavior"), SavedBehavior, GGameUserSettingsIni);
		GConfig->GetInt(GallerySessionSection, TEXT("PlaybackMode"), SavedPlaybackMode, GGameUserSettingsIni);
		GConfig->GetInt(GallerySessionSection, TEXT("BehaviorSlot"), SavedBehaviorSlot, GGameUserSettingsIni);
	}
	ViewMode = static_cast<EMassBattleGalleryViewMode>(FMath::Clamp(
		SavedViewMode,
		static_cast<int32>(EMassBattleGalleryViewMode::Gallery),
		static_cast<int32>(EMassBattleGalleryViewMode::Laboratory)));
	CurrentBehavior = static_cast<EMassBattleGalleryBehavior>(FMath::Clamp(
		SavedBehavior,
		static_cast<int32>(EMassBattleGalleryBehavior::Idle),
		static_cast<int32>(EMassBattleGalleryBehavior::Other)));
	CurrentPlaybackMode = static_cast<EMassBattleGalleryPlaybackMode>(FMath::Clamp(
		SavedPlaybackMode,
		static_cast<int32>(EMassBattleGalleryPlaybackMode::RepeatOne),
		static_cast<int32>(EMassBattleGalleryPlaybackMode::Random)));
	CurrentBehaviorSlot = FMath::Clamp(SavedBehaviorSlot, 0, AnimationHelpers::SlotsPerBucket - 1);
	bBehaviorPreviewActive = bSavedBehaviorPreview;
	bAutoRepeat = true;
	SavedPrimaryPath = CatalogSubsystem->ResolveCatalogObjectPath(SavedPrimaryPath);
	SavedSecondaryPath = CatalogSubsystem->ResolveCatalogObjectPath(SavedSecondaryPath);
	
	if (Settings->ExcludedUnitPaths.Contains(SavedPrimaryPath))
	{
		SavedPrimaryPath.Reset();
	}
	if (Settings->ExcludedUnitPaths.Contains(SavedSecondaryPath))
	{
		SavedSecondaryPath.Reset();
	}
	if (UMassBattleAgentConfigDataAsset* SavedPrimary = LoadUnitFromPath(SavedPrimaryPath))
	{
		PrimaryUnit = SavedPrimary;
	}
	if (UMassBattleAgentConfigDataAsset* SavedSecondary = LoadUnitFromPath(SavedSecondaryPath))
	{
		SecondaryUnit = SavedSecondary;
	}

	FString CommandLineUnitPath;
	if (FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryPrimary="), CommandLineUnitPath))
	{
		CommandLineUnitPath.TrimQuotesInline();
		if (UMassBattleAgentConfigDataAsset* CommandLinePrimary = LoadUnitFromPath(CommandLineUnitPath))
		{
			PrimaryUnit = CommandLinePrimary;
		}
	}
	CommandLineUnitPath.Reset();
	if (FParse::Value(FCommandLine::Get(), TEXT("MassBattleGallerySecondary="), CommandLineUnitPath))
	{
		CommandLineUnitPath.TrimQuotesInline();
		if (UMassBattleAgentConfigDataAsset* CommandLineSecondary = LoadUnitFromPath(CommandLineUnitPath))
		{
			SecondaryUnit = CommandLineSecondary;
		}
	}

	const TArray<FMassBattleGalleryUnitEntry>& Catalog = CatalogSubsystem->GetCatalog();
	if (!PrimaryUnit && !Catalog.IsEmpty())
	{
		PrimaryUnit = Catalog[0].Unit.LoadSynchronous();
	}
	if (!SecondaryUnit && !Catalog.IsEmpty())
	{
		SecondaryUnit = Catalog[Catalog.Num() > 1 ? 1 : 0].Unit.LoadSynchronous();
	}
	LaboratorySecondaryUnit = SecondaryUnit;
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		SecondaryUnit = GallerySandbagUnit;
	}

	LastSelectedAction = static_cast<EMassBattleGalleryAction>(FMath::Clamp(
		SavedAction,
		static_cast<int32>(EMassBattleGalleryAction::Idle),
		static_cast<int32>(EMassBattleGalleryAction::Other4)));
	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryAttack")))
	{
		bBehaviorPreviewActive = true;
		CurrentBehavior = EMassBattleGalleryBehavior::Attack;
		LastSelectedAction = EMassBattleGalleryAction::CombatAttack;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryCentered")))
	{
		ViewMode = EMassBattleGalleryViewMode::Gallery;
		SecondaryUnit = GallerySandbagUnit;
	}
	FString BehaviorName;
	if (FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryBehavior="), BehaviorName))
	{
		BehaviorName.TrimQuotesInline();
		if (ParseBehaviorName(BehaviorName, CurrentBehavior))
		{
			bBehaviorPreviewActive = true;
			LastSelectedAction = EMassBattleGalleryAction::Idle;
		}
	}
	FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryBehaviorSlot="), CurrentBehaviorSlot);
	CurrentBehaviorSlot = FMath::Clamp(CurrentBehaviorSlot, 0, AnimationHelpers::SlotsPerBucket - 1);
	FString PlaybackName;
	if (FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryPlayback="), PlaybackName))
	{
		PlaybackName.TrimQuotesInline();
		ParsePlaybackName(PlaybackName, CurrentPlaybackMode);
	}
	// The gallery always enters one looping state. Legacy saved actions are folded
	// back into the authored state list so Attack is not a second, special API.
	if (!bBehaviorPreviewActive)
	{
		bBehaviorPreviewActive = true;
		switch (LastSelectedAction)
		{
		case EMassBattleGalleryAction::MoveLoop:
			CurrentBehavior = EMassBattleGalleryBehavior::Move;
			break;
		case EMassBattleGalleryAction::CombatAttack:
			CurrentBehavior = EMassBattleGalleryBehavior::Attack;
			break;
		default:
			CurrentBehavior = EMassBattleGalleryBehavior::Idle;
			break;
		}
	}
	LastSelectedAction = CurrentBehavior == EMassBattleGalleryBehavior::Attack
		? EMassBattleGalleryAction::CombatAttack
		: EMassBattleGalleryAction::Idle;
	RequestPreviewRebuild(LastSelectedAction);
}

void AMassBattleUnitGalleryStage::SetPrimaryUnit(UMassBattleAgentConfigDataAsset* NewUnit)
{
	if (!NewUnit)
	{
		return;
	}
	QueuedPrimary.Reset();
	PrimaryUnit = NewUnit;
	bBehaviorPreviewActive = true;
	if (AMassBattleUnitGalleryPawn* Pawn = GalleryPawn.Get())
	{
		Pawn->ResetZoom();
	}
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		SecondaryUnit = GallerySandbagUnit;
	}
	RequestPreviewRebuild(LastSelectedAction);
}

void AMassBattleUnitGalleryStage::SetSecondaryUnit(UMassBattleAgentConfigDataAsset* NewUnit)
{
	if (!NewUnit || ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		return;
	}
	QueuedSecondary.Reset();
	SecondaryUnit = NewUnit;
	LaboratorySecondaryUnit = NewUnit;
	RequestPreviewRebuild(LastSelectedAction);
}

void AMassBattleUnitGalleryStage::SwapUnits()
{
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		return;
	}
	Swap(PrimaryUnit, SecondaryUnit);
	LaboratorySecondaryUnit = SecondaryUnit;
	RequestPreviewRebuild(LastSelectedAction);
}

void AMassBattleUnitGalleryStage::SetViewMode(const EMassBattleGalleryViewMode NewViewMode)
{
	if (ViewMode == NewViewMode)
	{
		return;
	}
	if (ViewMode == EMassBattleGalleryViewMode::Laboratory)
	{
		LaboratorySecondaryUnit = SecondaryUnit;
	}
	QueuedSecondary.Reset();
	ViewMode = NewViewMode;
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		SecondaryUnit = GallerySandbagUnit;
	}
	else
	{
		SecondaryUnit = LaboratorySecondaryUnit ? LaboratorySecondaryUnit : PrimaryUnit;
	}
	RequestPreviewRebuild(LastSelectedAction);
}

void AMassBattleUnitGalleryStage::PlayBehavior(
	const EMassBattleGalleryBehavior Behavior,
	const int32 SlotIndex,
	const EMassBattleGalleryPlaybackMode PlaybackMode)
{
	const TArray<int32> ValidSlots = GetValidBehaviorSlots(Behavior);
	if (Behavior == EMassBattleGalleryBehavior::Hit && ValidSlots.IsEmpty())
	{
		if (IsEntityAlive(PrimaryEntity))
		{
			// A hit is a command to the current unit, not a reason to respawn it.
			FEntityArray Targets;
			Targets.Entities.Add(PrimaryEntity);
			FDamage_Point Damage;
			Damage.Damage = 0.0f;
			Damage.CritProbability = 0.0f;
			TArray<FDmgResult> Results;
			UMassBattleFuncLib::ApplyPointDamageAndDebuff(
				this, Results, Targets, FEntityArray(), FEntityHandle(), FEntityHandle(),
				SecondarySpawnLocation, Damage);
			SetStatus(NSLOCTEXT("MassBattleUnitGallery", "NativeHitSubmitted", "已向展示单位施加一次受击。"));
		}
		return;
	}
	if (ValidSlots.IsEmpty() && Behavior != EMassBattleGalleryBehavior::Attack)
	{
		SetStatus(FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "BehaviorNotAuthored", "{0}：此单位没有配置该 MassBattleFrame 动画。"),
			GetMassBattleGalleryBehaviorText(Behavior)));
		return;
	}

	const bool bAnimationOnly = ViewMode == EMassBattleGalleryViewMode::Gallery
		&& CurrentAction == EMassBattleGalleryAction::Idle
		&& Behavior != EMassBattleGalleryBehavior::Attack && PendingChange != EPreviewChange::Pair;
	CurrentBehavior = Behavior;
	CurrentPlaybackMode = PlaybackMode;
	CurrentBehaviorSlot = SlotIndex;
	bBehaviorPreviewActive = true;
	LastSelectedAction = Behavior == EMassBattleGalleryBehavior::Attack
		? EMassBattleGalleryAction::CombatAttack
		: EMassBattleGalleryAction::Idle;
	if (bAnimationOnly)
	{
		PendingChange = EPreviewChange::Playback;
		return;
	}
	RequestPreviewRebuild(LastSelectedAction);
}

void AMassBattleUnitGalleryStage::RebuildStage()
{
	RequestPreviewRebuild(LastSelectedAction);
}

void AMassBattleUnitGalleryStage::RunAction(const EMassBattleGalleryAction Action)
{
	// Backwards-compatible Blueprint entry point. All actions now resolve to the
	// same looping behavior list exposed by the UMG interface.
	switch (Action)
	{
	case EMassBattleGalleryAction::MoveLoop:
		PlayBehavior(EMassBattleGalleryBehavior::Move, 0, EMassBattleGalleryPlaybackMode::RepeatOne);
		break;
	case EMassBattleGalleryAction::CombatAttack:
		PlayBehavior(EMassBattleGalleryBehavior::Attack, 0, EMassBattleGalleryPlaybackMode::RepeatOne);
		break;
	case EMassBattleGalleryAction::Other0:
	case EMassBattleGalleryAction::Other1:
	case EMassBattleGalleryAction::Other2:
	case EMassBattleGalleryAction::Other3:
	case EMassBattleGalleryAction::Other4:
		PlayBehavior(EMassBattleGalleryBehavior::Other, ActionToOtherSlot(Action), EMassBattleGalleryPlaybackMode::RepeatOne);
		break;
	default:
		PlayBehavior(EMassBattleGalleryBehavior::Idle, 0, EMassBattleGalleryPlaybackMode::RepeatOne);
		break;
	}
}

void AMassBattleUnitGalleryStage::SetAutoRepeat(const bool bEnabled)
{
	// States in the gallery are intentionally continuous. Retain this method for
	// existing Blueprints, but no caller can accidentally turn looping off.
	bAutoRepeat = true;
	RepeatCountdown = -1.0f;
	OnStageChanged.Broadcast();
}

void AMassBattleUnitGalleryStage::AddTurntableInput(const float YawDelta)
{
	if (FMath::IsNearlyZero(YawDelta))
	{
		return;
	}
	if (AMassBattleUnitGalleryPawn* Pawn = GalleryPawn.Get())
	{
		Pawn->AddOrbitInput(YawDelta, 0.0f);
	}
}

void AMassBattleUnitGalleryStage::ResetTurntable()
{
	if (AMassBattleUnitGalleryPawn* Pawn = GalleryPawn.Get())
	{
		Pawn->ResetView();
	}
}

void AMassBattleUnitGalleryStage::RequestPreviewRebuild(const EMassBattleGalleryAction RequestedAction)
{
	// A new pair is committed only at the start of the next Mass logic frame.
	LastSelectedAction = RequestedAction;
	PendingChange = EPreviewChange::Pair;
}

void AMassBattleUnitGalleryStage::RebuildPreviewEntities(const EMassBattleGalleryAction RequestedAction)
{
	LastSelectedAction = RequestedAction;
	CurrentAction = EMassBattleGalleryAction::Idle;
	RepeatCountdown = -1.0f;
	bPendingBehaviorStart = false;
	bAwaitingBehaviorCompletion = false;
	DestroyCurrentMassUnits();

	if (!PrimaryUnit)
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "NoPrimary", "请选择一个 MassBattleFrame 主单位。"));
		OnStageChanged.Broadcast();
		return;
	}

	const UMassBattleUnitGallerySettings* Settings = GetDefault<UMassBattleUnitGallerySettings>();
	// A saved selection or a previous unit can have a different set of authored slots.
	CurrentBehaviorSlots = GetValidBehaviorSlots(CurrentBehavior);
	if (CurrentBehaviorSlots.IsEmpty() && CurrentBehavior != EMassBattleGalleryBehavior::Attack)
	{
		CurrentBehavior = EMassBattleGalleryBehavior::Idle;
		CurrentBehaviorSlots = GetValidBehaviorSlots(CurrentBehavior);
	}
	CurrentBehaviorSlot = CurrentPlaybackMode == EMassBattleGalleryPlaybackMode::Random
		? SelectVariant(CurrentBehaviorSlots, INDEX_NONE, CurrentPlaybackMode)
		: SelectVariant(CurrentBehaviorSlots, CurrentBehaviorSlot, EMassBattleGalleryPlaybackMode::RepeatOne);

	const bool bCenteredGallery = ViewMode == EMassBattleGalleryViewMode::Gallery;
	if (bCenteredGallery)
	{
		SecondaryUnit = GallerySandbagUnit;
		// A missing sandbag must never turn into a second instance of the selected unit.
		if (!SecondaryUnit)
		{
			SetStatus(NSLOCTEXT("MassBattleUnitGallery", "MissingSandbag", "图鉴沙袋资产未加载，请检查 GallerySandbagUnit。"));
			OnStageChanged.Broadcast();
			return;
		}
		CurrentUnitDistance = GalleryDistance(PrimaryUnit->Attack.Range, Settings->MinimumUnitDistance);
	}
	else
	{
		CurrentUnitDistance = ComputePreviewDistance(
			PrimaryUnit->Attack.Range, Settings->RangeDistanceFactor,
			Settings->MinimumUnitDistance, Settings->MaximumUnitDistance);
	}
	const FRotator Facing(0.0, bCenteredGallery ? GetActorRotation().Yaw : 0.0, 0.0);
	PrimarySpawnLocation = GetDisplaySurfaceOrigin();
	if (!bCenteredGallery && SecondaryUnit)
	{
		PrimarySpawnLocation.X -= CurrentUnitDistance * 0.5f;
	}

	ActivePrimaryTeam = FMath::Clamp(Settings->PrimaryTeam, 0, 9);
	// Only a combat preview places the passive target on the opposing team.
	const bool bInteractionPreview = RequestedAction == EMassBattleGalleryAction::CombatAttack
		|| (bBehaviorPreviewActive
			&& CurrentBehavior == EMassBattleGalleryBehavior::Attack);
	ActiveTargetTeam = bInteractionPreview
		? FMath::Clamp(Settings->TargetTeam, 0, 9)
		: ActivePrimaryTeam;
	if (bInteractionPreview && ActiveTargetTeam == ActivePrimaryTeam)
	{
		ActiveTargetTeam = (ActivePrimaryTeam + 1) % 10;
	}

	PrimaryEntity = SpawnPreviewEntity(
		PrimaryUnit,
		ActivePrimaryTeam,
		0.0f,
		PrimarySpawnLocation,
		Facing,
		true);

	// When switching from an attacking unit to an unarmed one, keep a valid loop.
	if (bCenteredGallery && CurrentBehavior == EMassBattleGalleryBehavior::Attack
		&& CurrentBehaviorSlots.IsEmpty() && !SupportsCombatPreview())
	{
		CurrentBehavior = EMassBattleGalleryBehavior::Idle;
		CurrentBehaviorSlots = GetValidBehaviorSlots(CurrentBehavior);
		CurrentBehaviorSlot = SelectVariant(CurrentBehaviorSlots, INDEX_NONE, CurrentPlaybackMode);
		ActiveTargetTeam = ActivePrimaryTeam;
		LastSelectedAction = EMassBattleGalleryAction::Idle;
	}

	// Use the altitude Mass assigned at spawn for both endpoints from the first frame.
	if (bCenteredGallery && PrimaryEntity.IsSet())
	{
		const UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
		if (const FLocating* Spawned = MassAPI ? MassAPI->GetFragmentPtr<FLocating>(PrimaryEntity) : nullptr)
		{
			PrimarySpawnLocation.Z = Spawned->Location.Z;
		}
	}
	SecondarySpawnLocation = GalleryTarget(PrimarySpawnLocation, Facing, CurrentUnitDistance);
	if (!bCenteredGallery && PrimaryUnit->Move.Z.bCanFly)
	{
		SecondarySpawnLocation.Z += FMath::Max(0.0f,
			(PrimaryUnit->Move.Z.FlyHeight.X + PrimaryUnit->Move.Z.FlyHeight.Y) * 0.5f);
	}
	SecondaryEntity = SecondaryUnit
		? SpawnPreviewEntity(
			SecondaryUnit,
			ActiveTargetTeam,
			Settings->TrainingTargetHealth,
			SecondarySpawnLocation,
			FRotator(0.0, Facing.Yaw + 180.0, 0.0),
			false)
		: FEntityHandle();

	if (!PrimaryEntity.IsSet() || (SecondaryUnit && !SecondaryEntity.IsSet()))
	{
		DestroyCurrentMassUnits();
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "PreviewSpawnFailed", "未能创建图鉴展示单位。"));
		OnStageChanged.Broadcast();
		return;
	}

	FinishPreviewRebuild();
}

void AMassBattleUnitGalleryStage::DestroyCurrentMassUnits()
{
	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	UMassBattleSubsystem* MassBattle = UMassBattleSubsystem::GetPtr(this);
	if (MassAPI && MassBattle)
	{
		UMassBattleAgentSubsystem* Agents = MassBattle->GetMassBattleAgentSubsystem();
		const auto RetirePreview = [MassAPI, MassBattle, Agents](const FEntityHandle& Entity)
		{
			if (!MassAPI->IsValid(Entity))
			{
				return;
			}
			const int32 UID = MassBattle->FindUIDByEntity(Entity);
			if (Agents)
			{
				Agents->ActivateAgent(Entity, false);
			}
			if (FVisualize* Visualize = MassAPI->GetFragmentPtr<FVisualize>(Entity))
			{
				Visualize->bEnable = false;
			}
			if (FVisualizing* Binding = MassAPI->GetFragmentPtr<FVisualizing>(Entity); Agents && Binding)
			{
				QueuePreviewRecycle(*Binding, Entity, UID, Agents->ActorRecycleQueue);
			}
			constexpr EEntityFlags Pending = static_cast<EEntityFlags>(EBattleFlags::PendingDestroy);
			if (!MassAPI->HasFlag(Entity, Pending))
			{
				MassAPI->SetFlag(Entity, Pending);
				MassBattle->EntitiesToDestroyQueue.GetThreadBuffer().Emplace(Entity, UID);
			}
		};
		RetirePreview(SecondaryEntity);
		RetirePreview(PrimaryEntity);
	}

	PrimaryEntity = FEntityHandle();
	SecondaryEntity = FEntityHandle();
	AttackTask = nullptr;
	bPendingBehaviorStart = false;
	bAwaitingBehaviorCompletion = false;
}

FEntityHandle AMassBattleUnitGalleryStage::SpawnPreviewEntity(
	UMassBattleAgentConfigDataAsset* Unit,
	const int32 Team,
	const float HealthOverride,
	const FVector& Location,
	const FRotator& Rotation,
	const bool bPrimary)
{
	if (!Unit)
	{
		return FEntityHandle();
	}

	UMassBattleAgentConfigDataAsset* SpawnUnit = Unit;
	if (bPrimary)
	{
		SpawnUnit = DuplicateObject<UMassBattleAgentConfigDataAsset>(
			Unit, this, MakeUniqueObjectName(this, Unit->GetClass(), Unit->GetFName()));
		SpawnUnit->SetFlags(RF_Transient);
		if (ViewMode == EMassBattleGalleryViewMode::Gallery)
		{
			ConfigureGalleryUnit(*SpawnUnit);
		}
		// A newly selected unit may lack the previously selected attack group.
		// Preload Idle for that case. Mobile controllers are identified after spawn.
		const bool bNoAttackClip = CurrentBehavior == EMassBattleGalleryBehavior::Attack
			&& CurrentBehaviorSlots.IsEmpty() && !PrimaryUnit->Attack.bEnable;
		const FAnimData* BehaviorData = GetBehaviorAnimData(
			bNoAttackClip ? EMassBattleGalleryBehavior::Idle : CurrentBehavior);
		if (BehaviorData)
		{
			SpawnUnit->AnimShared.AnimData.OtherAnimData = *BehaviorData;
		}
		if (CurrentBehavior == EMassBattleGalleryBehavior::Attack
			&& CurrentPlaybackMode == EMassBattleGalleryPlaybackMode::RepeatOne
			&& CurrentBehaviorSlot != INDEX_NONE)
		{
			LimitAttackToSlot(SpawnUnit->AnimShared.AnimData.AttackAnimData, CurrentBehaviorSlot);
		}
	}
	FAgentSpawnRectangleShapeData Shape;
	Shape.Region = FVector2D::ZeroVector;
	const TArray<FEntityHandle> Spawned = UMassBattleFuncLib::SpawnAgentsByConfigRectangular(
		this,
		SpawnUnit,
		1,
		Team,
		Location,
		Shape,
		FVector2D::ZeroVector,
		EInitialRotation::CustomRotation,
		Rotation);
	if (Spawned.IsEmpty())
	{
		return FEntityHandle();
	}

	const FEntityHandle Entity = Spawned[0];
	if (HealthOverride > 0.0f)
	{
		if (UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this))
		{
			if (FHealth* Health = MassAPI->GetFragmentPtr<FHealth>(Entity))
			{
				Health->Maximum = HealthOverride;
				Health->Current = HealthOverride;
			}
		}
	}
	return Entity;
}

bool AMassBattleUnitGalleryStage::SupportsCombatPreview() const
{
	if (PrimaryUnit && PrimaryUnit->Attack.bEnable)
	{
		return true;
	}
	const UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	return MassAPI && MassAPI->IsValid(PrimaryEntity) && MassAPI->HasTag<FMBSTMobileFireTag>(PrimaryEntity);
}

void AMassBattleUnitGalleryStage::FinishPreviewRebuild()
{
	CurrentAction = LastSelectedAction;
	ApplyPassiveSandbagPolicy();
	AnchorPrimaryEntityAtWorldOrigin();
	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryDiagnostics")))
	{
		if (UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this))
		{
			const FAttack* TargetAttack = MassAPI->GetFragmentPtr<FAttack>(SecondaryEntity);
			const FTrace* TargetTrace = MassAPI->GetFragmentPtr<FTrace>(SecondaryEntity);
			const FVisualize* TargetVisualize = MassAPI->GetFragmentPtr<FVisualize>(SecondaryEntity);
			const bool bHasActiveIntent = MassAPI->HasFlag(SecondaryEntity, TEXT("Attacking"))
				|| MassAPI->HasFlag(SecondaryEntity, TEXT("Chasing"))
				|| MassAPI->HasFlag(SecondaryEntity, TEXT("Patrolling"))
				|| MassAPI->HasFlag(SecondaryEntity, TEXT("BPTask_ChaseAttack"));
			UE_LOG(LogMassBattleUnitGallery, Display,
				TEXT("Passive sandbag invariant: Attack=%s Trace=%s ActiveIntent=%s PrimaryEqualsTarget=%s Render=%s TeamRelation=%s"),
				TargetAttack && TargetAttack->bEnable ? TEXT("enabled") : TEXT("disabled"),
				TargetTrace && TargetTrace->bEnable ? TEXT("enabled") : TEXT("disabled"),
				bHasActiveIntent ? TEXT("true") : TEXT("false"),
				PrimaryEntity == SecondaryEntity ? TEXT("true") : TEXT("false"),
				TargetVisualize && TargetVisualize->bEnable ? TEXT("visible") : TEXT("hidden"),
				ActiveTargetTeam == ActivePrimaryTeam ? TEXT("teammate") : TEXT("interaction-test-opponent"));
		}
	}
	SetStatus(FText::Format(
		NSLOCTEXT("MassBattleUnitGallery", "PreviewReady", "MassBattleFrame 图鉴就绪：{0} → {1}，间距 {2} uu。"),
		UnitName(PrimaryUnit),
		UnitName(SecondaryUnit),
		FText::AsNumber(FMath::RoundToInt(CurrentUnitDistance))));
	if (CurrentBehavior == EMassBattleGalleryBehavior::Attack)
	{
		bBehaviorPreviewActive = true;
		StartCombatAttack();
	}
	else
	{
		StartBehaviorPreview();
	}
	TryScheduleCommandLineScreenshot();
	UpdateCameraFraming();
	OnStageChanged.Broadcast();
}

void AMassBattleUnitGalleryStage::ApplyPassiveSandbagPolicy()
{
	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	if (!MassAPI || !MassAPI->IsValid(SecondaryEntity) || SecondaryEntity == PrimaryEntity)
	{
		return;
	}

	// PlayerDriven with no input is MassBattleFrame's native way to suspend the
	// normal AI movement/behavior path. Damage, BeingHit/HitAnim and death remain
	// ordinary MassBattle reactions on the target entity.
	UMassBattleFuncLib::SetAgentControlMode(this, SecondaryEntity, EAgentControlMode::PlayerDriven);
	const UMassBattleUnitGallerySettings* Settings = GetDefault<UMassBattleUnitGallerySettings>();
	// Pin the target before any Mass trace reads its position history.
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		if (FLocating* Target = MassAPI->GetFragmentPtr<FLocating>(SecondaryEntity))
		{
			Target->Location = SecondarySpawnLocation;
			Target->PreLocation = SecondarySpawnLocation;
			Target->InitialLocation = SecondarySpawnLocation;
		}
	}
	if (FVisualize* Visualize = MassAPI->GetFragmentPtr<FVisualize>(SecondaryEntity))
	{
		Visualize->bEnable = !(ViewMode == EMassBattleGalleryViewMode::Gallery
			&& Settings->bHideGallerySandbag);
	}

	if (FAttack* Attack = MassAPI->GetFragmentPtr<FAttack>(SecondaryEntity))
	{
		Attack->bEnable = false;
	}
	if (FAttacking* Attacking = MassAPI->GetFragmentPtr<FAttacking>(SecondaryEntity))
	{
		Attacking->Reset();
	}
	if (FTrace* Trace = MassAPI->GetFragmentPtr<FTrace>(SecondaryEntity))
	{
		Trace->bEnable = false;
	}
	if (FTracing* Tracing = MassAPI->GetFragmentPtr<FTracing>(SecondaryEntity))
	{
		Tracing->ClearTarget();
		Tracing->LastKnownTargetLocation = SecondarySpawnLocation;
		Tracing->ActiveChaseAttackTaskID = 0;
		Tracing->LockedTarget = FEntityHandle();
		Tracing->bChaseAttackInterruptible = false;
	}
	if (FChase* Chase = MassAPI->GetFragmentPtr<FChase>(SecondaryEntity))
	{
		Chase->bEnable = false;
		Chase->bCanTrace = false;
	}
	if (FPatrol* Patrol = MassAPI->GetFragmentPtr<FPatrol>(SecondaryEntity))
	{
		Patrol->bEnable = false;
		Patrol->bCanTrace = false;
	}
	if (FReinforce* Reinforce = MassAPI->GetFragmentPtr<FReinforce>(SecondaryEntity))
	{
		Reinforce->bEnable = false;
	}
	if (FReturn* Return = MassAPI->GetFragmentPtr<FReturn>(SecondaryEntity))
	{
		Return->bEnable = false;
	}
	if (FMove* Move = MassAPI->GetFragmentPtr<FMove>(SecondaryEntity))
	{
		Move->bEnable = false;
		Move->Z.bEnable = false;
	}
	if (FMoving* Moving = MassAPI->GetFragmentPtr<FMoving>(SecondaryEntity))
	{
		Moving->CurrentVelocity = FVector3f::ZeroVector;
		Moving->DesiredVelocity = FVector3f::ZeroVector;
		Moving->PendingInputVector = FVector3f::ZeroVector;
		Moving->LastInputVector = FVector3f::ZeroVector;
		Moving->CurrentAngularVelocity = 0.0f;
		Moving->bStopActiveMovement = true;
		Moving->Goal = SecondarySpawnLocation;
		Moving->MoveState = EMoveState::None;
		Moving->ActiveMoveToTaskID = 0;
		Moving->bMovingToGoal = false;
		Moving->bMoveToLocked = true;
		Moving->bMoveToSuspended = false;
		Moving->bMoveInputIgnored = true;
	}

	// Clear only active-intent state. Do not clear BeingHit/HitAnim: those are the
	// exact passive reactions the training target is meant to retain.
	static const FName ForbiddenIntentFlags[] = {
		TEXT("Attacking"),
		TEXT("AttackAnim"),
		TEXT("Chasing"),
		TEXT("Approaching"),
		TEXT("Patrolling"),
		TEXT("Reinforcing"),
		TEXT("Returning"),
		TEXT("AStarMovingTo"),
		TEXT("BPTask_MoveTo"),
		TEXT("BPTask_ChaseAttack")
	};
	for (const FName Flag : ForbiddenIntentFlags)
	{
		MassAPI->ClearFlag(SecondaryEntity, Flag);
	}
}

void AMassBattleUnitGalleryStage::AnchorPrimaryEntityAtWorldOrigin()
{
	// The laboratory keeps the selected unit's normal locomotion.
	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	if (ViewMode != EMassBattleGalleryViewMode::Gallery || !MassAPI || !MassAPI->IsValid(PrimaryEntity))
	{
		return;
	}
	if (FLocating* Locating = MassAPI->GetFragmentPtr<FLocating>(PrimaryEntity))
	{
		Locating->Location = PrimarySpawnLocation;
		Locating->PreLocation = PrimarySpawnLocation;
		Locating->InitialLocation = PrimarySpawnLocation;
	}
	// Disable the movement processor once, before assigning the target. This covers
	// collision pushes and mobile units without moving the exhibit back every tick.
	if (FMove* Move = MassAPI->GetFragmentPtr<FMove>(PrimaryEntity))
	{
		Move->bEnable = false;
	}
	if (FMoving* Moving = MassAPI->GetFragmentPtr<FMoving>(PrimaryEntity))
	{
		Moving->bStopActiveMovement = true;
		Moving->bMoveInputIgnored = true;
		Moving->Goal = PrimarySpawnLocation;
		Moving->bMovingToGoal = false;
		Moving->CurrentVelocity = FVector3f::ZeroVector;
		Moving->DesiredVelocity = FVector3f::ZeroVector;
	}
	// A stationary exhibit can still face the target through its native controller.
	if (MassAPI->HasTag<FMBSTSingleTurretTag>(PrimaryEntity)
		&& !MassAPI->HasTag<FMBSTMobileFireTag>(PrimaryEntity))
	{
		UMBSTSingleTurretBlueprintLibrary::AimTurretAtWorldLocation(
			this, PrimaryEntity, SecondarySpawnLocation, false);
	}
}

FVector AMassBattleUnitGalleryStage::GetDisplaySurfaceOrigin() const
{
	return FVector(0.0f, 0.0f, GetActorLocation().Z + DisplaySurfaceHeight);
}

void AMassBattleUnitGalleryStage::ApplyStageMaterials()
{
	UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(
		nullptr,
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!BaseMaterial)
	{
		return;
	}

	auto ApplyColor = [this, BaseMaterial](UStaticMeshComponent* Component, const FLinearColor& Color)
	{
		if (!Component)
		{
			return;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		if (Material)
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Component->SetMaterial(0, Material);
		}
	};

	ApplyColor(StageDeck, FLinearColor::White);
}

void AMassBattleUnitGalleryStage::StartCombatAttack()
{
	if (!PrimaryUnit)
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "NoPrimary", "请选择一个 MassBattleFrame 主单位。"));
		return;
	}
	if (!IsEntityAlive(PrimaryEntity) || !IsEntityAlive(SecondaryEntity))
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "AttackMissingEntity", "攻击预览需要展示单位和沙袋。"));
		return;
	}

	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		// The only target is already known. Mass refreshes its snapshot before
		// behavior processing, even with autonomous target acquisition disabled.
		UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
		if (FTracing* Tracing = MassAPI->GetFragmentPtr<FTracing>(PrimaryEntity))
		{
			Tracing->WriteTarget(SecondaryEntity, SecondarySpawnLocation);
			Tracing->bTraceResultValid = MassAPI->IsValid(SecondaryEntity);
		}
		if (MassAPI->HasTag<FMBSTMobileFireTag>(PrimaryEntity))
		{
			UMBSTSingleTurretBlueprintLibrary::SetMobileFireTargetEntity(this, PrimaryEntity, SecondaryEntity);
		}
		// Some entries have an authored attack clip but no native attack animation driver.
		if ((!PrimaryUnit->Attack.bEnable || !PrimaryUnit->Attack.bCanPlayAnim) && !CurrentBehaviorSlots.IsEmpty())
		{
			PlayCurrentBehaviorVariant();
		}
	}
	else
	{
		// A free-moving target in the two-unit laboratory still requires a chase order.
		FMBMoveFailCondition FailConditions;
		FailConditions.StuckTimeLimit = 0.0f;
		AttackTask = UMassBattleBPTaskAgentsChaseAttack::AgentsChaseAttack(
			this, {PrimaryEntity}, SecondaryEntity, false, FailConditions, FAgentTaskVisualizationConfig());
		if (AttackTask)
		{
			AttackTask->Activate();
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryDiagnostics")))
	{
		UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
		const FLocating* PrimaryLocating = MassAPI
			? MassAPI->GetFragmentPtr<FLocating>(PrimaryEntity)
			: nullptr;
		const FLocating* TargetLocating = MassAPI
			? MassAPI->GetFragmentPtr<FLocating>(SecondaryEntity)
			: nullptr;
		if (PrimaryLocating && TargetLocating)
		{
			const FVector ToTarget = TargetLocating->Location - PrimaryLocating->Location;
			UE_LOG(LogMassBattleUnitGallery, Display,
				TEXT("Attack alignment: Primary=(%.3f,%.3f,%.3f) Target=(%.3f,%.3f,%.3f) Delta=(%.3f,%.3f,%.3f) Direction=(%.6f,%.6f,%.6f)"),
				PrimaryLocating->Location.X,
				PrimaryLocating->Location.Y,
				PrimaryLocating->Location.Z,
				TargetLocating->Location.X,
				TargetLocating->Location.Y,
				TargetLocating->Location.Z,
				ToTarget.X,
				ToTarget.Y,
				ToTarget.Z,
				ToTarget.GetSafeNormal().X,
				ToTarget.GetSafeNormal().Y,
				ToTarget.GetSafeNormal().Z);
		}
	}
	RepeatCountdown = -1.0f;
	SetStatus(FText::Format(
		NSLOCTEXT("MassBattleUnitGallery", "CombatRunning", "攻击预览中。射程 {0} uu，靶距 {1} uu。"),
		FText::AsNumber(FMath::RoundToInt(PrimaryUnit->Attack.Range)),
		FText::AsNumber(FMath::RoundToInt(CurrentUnitDistance))));
}

const FAnimData* AMassBattleUnitGalleryStage::GetBehaviorAnimData(const EMassBattleGalleryBehavior Behavior) const
{
	if (!PrimaryUnit)
	{
		return nullptr;
	}

	const FAnimsData& AnimData = PrimaryUnit->AnimShared.AnimData;
	switch (Behavior)
	{
	case EMassBattleGalleryBehavior::Idle: return &AnimData.IdleAnimData;
	case EMassBattleGalleryBehavior::Move: return &AnimData.MoveAnimData;
	case EMassBattleGalleryBehavior::Fall: return &AnimData.FallAnimData;
	case EMassBattleGalleryBehavior::Appear: return &AnimData.AppearAnimData;
	case EMassBattleGalleryBehavior::Attack: return &AnimData.AttackAnimData;
	case EMassBattleGalleryBehavior::Hit: return &AnimData.HitAnimData;
	case EMassBattleGalleryBehavior::Death: return &AnimData.DeathAnimData;
	case EMassBattleGalleryBehavior::Other: return &AnimData.OtherAnimData;
	default: return nullptr;
	}
}

TArray<int32> AMassBattleUnitGalleryStage::GetValidBehaviorSlots(const EMassBattleGalleryBehavior Behavior) const
{
	TArray<int32> Slots;
	const FAnimData* AnimData = GetBehaviorAnimData(Behavior);
	if (AnimData)
	{
		for (int32 Slot = 0; Slot < AnimationHelpers::SlotsPerBucket; ++Slot)
		{
			const FVector4f Record = AnimationHelpers::GetDataFromIndex(*AnimData, Slot);
			// The native montage player rejects missing rows and empty frame intervals.
			if (Record.X >= 0.0f && Record.X < AnimationHelpers::INVALID_ANIM_INDEX && Record.W > Record.Z)
			{
				Slots.Add(Slot);
			}
		}
	}
	if (Slots.IsEmpty() && PrimaryUnit && !PrimaryUnit->Visualize.SoftBindingActorClass.IsNull())
	{
		if (UClass* ActorClass = PrimaryUnit->Visualize.SoftBindingActorClass.LoadSynchronous())
		{
			if (const AMassBattleSceneModel* SceneCDO = Cast<AMassBattleSceneModel>(ActorClass->GetDefaultObject()))
			{
				EAnimState TargetState = EAnimState::Idle;
				switch (Behavior)
				{
				case EMassBattleGalleryBehavior::Idle: TargetState = EAnimState::Idle; break;
				case EMassBattleGalleryBehavior::Move: TargetState = EAnimState::Move; break;
				case EMassBattleGalleryBehavior::Fall: TargetState = EAnimState::Falling; break;
				case EMassBattleGalleryBehavior::Appear: TargetState = EAnimState::Appearing; break;
				case EMassBattleGalleryBehavior::Attack: TargetState = EAnimState::Attacking; break;
				case EMassBattleGalleryBehavior::Hit: TargetState = EAnimState::BeingHit; break;
				case EMassBattleGalleryBehavior::Death: TargetState = EAnimState::Dying; break;
				default: TargetState = EAnimState::Idle; break;
				}
				TSet<FString> SeenClipNames;
				for (const FMassBattleSceneClip& Clip : SceneCDO->Clips)
				{
					if (Clip.State == TargetState && Clip.Sequence)
					{
						FString BaseName = Clip.Sequence->GetName();
						while (!BaseName.IsEmpty() && FChar::IsDigit(BaseName[BaseName.Len() - 1]))
						{
							BaseName.LeftChopInline(1);
						}
						SeenClipNames.Add(BaseName);
					}
				}
				const int32 Count = FMath::Min(SeenClipNames.Num(), AnimationHelpers::SlotsPerBucket);
				for (int32 i = 0; i < Count; ++i)
				{
					Slots.Add(i);
				}
			}
		}
	}
	return Slots;
}

bool AMassBattleUnitGalleryStage::TryPlayOnCurrentPair()
{
	if (!IsEntityAlive(PrimaryEntity) || !IsEntityAlive(SecondaryEntity))
	{
		return false;
	}

	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	const FAnimShared* Bound = MassAPI->GetSharedFragmentPtr<FAnimShared>(PrimaryEntity);
	const FAnimData* Requested = GetBehaviorAnimData(CurrentBehavior);
	if (!Bound || !Requested)
	{
		return false;
	}

	// Numbered buttons within a category require no structural changes. On category
	// changes, replace only this entity's reference to the immutable montage data.
	if (!(Bound->AnimData.OtherAnimData == *Requested))
	{
		FAnimShared Animation = *Bound;
		Animation.AnimData.OtherAnimData = *Requested;
		if (!MassAPI->RemoveSharedFragment<FAnimShared>(PrimaryEntity)
			|| !MassAPI->AddSharedFragment<FAnimShared>(PrimaryEntity, Animation))
		{
			return false;
		}
	}
	CurrentBehaviorSlots = GetValidBehaviorSlots(CurrentBehavior);
	CurrentBehaviorSlot = SelectVariant(CurrentBehaviorSlots, CurrentBehaviorSlot,
		CurrentPlaybackMode == EMassBattleGalleryPlaybackMode::Random
			? EMassBattleGalleryPlaybackMode::Random : EMassBattleGalleryPlaybackMode::RepeatOne);
	StartBehaviorPreview();
	OnStageChanged.Broadcast();
	return true;
}

void AMassBattleUnitGalleryStage::StartBehaviorPreview()
{
	// Hit and Move are authored animation groups just like Idle. Neither should
	// re-enter PlayBehavior, respawn the pair, or submit navigation.
	bBehaviorPreviewActive = !CurrentBehaviorSlots.IsEmpty() && IsEntityAlive(PrimaryEntity);
	if (!bBehaviorPreviewActive)
	{
		SetStatus(FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "BehaviorPreviewUnavailable", "{0}：无可播放动画，或展示单位尚未进入 MassBattleFrame。"),
			GetMassBattleGalleryBehaviorText(CurrentBehavior)));
		return;
	}
	PlayCurrentBehaviorVariant();
}

void AMassBattleUnitGalleryStage::PlayCurrentBehaviorVariant()
{
	bPendingBehaviorStart = false;
	bAwaitingBehaviorCompletion = false;
	const FAnimData* BehaviorData = GetBehaviorAnimData(CurrentBehavior);
	if (!BehaviorData || !IsEntityAlive(PrimaryEntity))
	{
		return;
	}

	const FVector4f AnimData = AnimationHelpers::GetDataFromIndex(*BehaviorData, CurrentBehaviorSlot);
	if (AnimData.X < 0.0f)
	{
		return;
	}

	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	FAnimating* Animating = MassAPI ? MassAPI->GetFragmentPtr<FAnimating>(PrimaryEntity) : nullptr;
	if (!Animating)
	{
		return;
	}
	if (Animating->PreviousAnimState == EAnimState::Dirty)
	{
		// A new preview must complete its initial Mass animation update first.
		bPendingBehaviorStart = true;
		return;
	}

	// Mass owns playback and completion. Fixed selections loop in the native
	// montage, so there is no intervening idle frame between two repetitions.
	const bool bLoop = CurrentPlaybackMode == EMassBattleGalleryPlaybackMode::RepeatOne
		|| CurrentBehaviorSlots.Num() == 1;
	if (CurrentBehaviorSlot < 5)
	{
		UMassBattleFuncLib::PlayMontage(this, PrimaryEntity, CurrentBehaviorSlot, 1.0f, bLoop);
	}
	else
	{
		// The pinned 1.20 PlayMontage wrapper clamps to slot 4. Its native state
		// and renderer support all eight slots. Submit the same request for 5–7.
		Animating->SelectedMontageAnimIndex = static_cast<uint8>(CurrentBehaviorSlot);
		Animating->MontagePlayRate = 1.0f;
		Animating->bMontageLooping = bLoop;
		Animating->AnimState = EAnimState::Montage;
		Animating->bUpdateAnimState = true;
	}
	bAwaitingBehaviorCompletion = !bLoop;

	const int32 VariantOrdinal = FMath::Max(0, CurrentBehaviorSlots.IndexOfByKey(CurrentBehaviorSlot)) + 1;
	SetStatus(FText::Format(
		NSLOCTEXT("MassBattleUnitGallery", "BehaviorPreviewRunning", "状态循环：{0} {1} · {2}。当前动画播放结束后再继续。"),
		GetMassBattleGalleryBehaviorText(CurrentBehavior),
		FText::AsNumber(VariantOrdinal),
		GetMassBattleGalleryPlaybackModeText(CurrentPlaybackMode)));
}

void AMassBattleUnitGalleryStage::AdvanceBehaviorPreview()
{
	if (CurrentBehaviorSlots.IsEmpty() || !IsEntityAlive(PrimaryEntity))
	{
		return;
	}

	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	FAnimating* Animating = MassAPI ? MassAPI->GetFragmentPtr<FAnimating>(PrimaryEntity) : nullptr;
	if (!Animating)
	{
		return;
	}
	if (bPendingBehaviorStart)
	{
		if (Animating->PreviousAnimState != EAnimState::Dirty)
		{
			PlayCurrentBehaviorVariant();
		}
		return;
	}
	if (!bAwaitingBehaviorCompletion)
	{
		return;
	}
	if (Animating->AnimState == EAnimState::Montage)
	{
		return;
	}
	bAwaitingBehaviorCompletion = false;
	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryDiagnostics")))
	{
		UE_LOG(LogMassBattleUnitGallery, Display,
			TEXT("Animation completed: Behavior=%d Slot=%d Mode=%d; advancing on MassBattleFrame completion"),
			static_cast<int32>(CurrentBehavior),
			CurrentBehaviorSlot,
			static_cast<int32>(CurrentPlaybackMode));
	}

	CurrentBehaviorSlot = SelectVariant(CurrentBehaviorSlots, CurrentBehaviorSlot, CurrentPlaybackMode);
	PlayCurrentBehaviorVariant();
}

void AMassBattleUnitGalleryStage::UpdateCameraFraming() const
{
	if (AMassBattleUnitGalleryPawn* Pawn = GalleryPawn.Get())
	{
		Pawn->FrameStage(GetStageFocusLocation(), GetStageFramingRadius());
	}
}

void AMassBattleUnitGalleryStage::UpdateRuntimeStatus()
{
	if (CurrentAction != EMassBattleGalleryAction::CombatAttack || !IsEntityAlive(SecondaryEntity))
	{
		return;
	}

	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	const FHealth* Health = MassAPI ? MassAPI->GetFragmentPtr<FHealth>(SecondaryEntity) : nullptr;
	if (Health)
	{
		SetStatus(FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "CombatHealth", "MassBattleFrame 攻击中：沙袋 HP {0}/{1}，距离 {2} uu。"),
			FText::AsNumber(FMath::Max(0, FMath::RoundToInt(Health->Current))),
			FText::AsNumber(FMath::RoundToInt(Health->Maximum)),
			FText::AsNumber(FMath::RoundToInt(CurrentUnitDistance))));
	}
}

void AMassBattleUnitGalleryStage::SaveSessionState() const
{
	if (!GConfig || FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryNoSave")))
	{
		return;
	}

	GConfig->SetString(
		GallerySessionSection,
		TEXT("PrimaryUnit"),
		PrimaryUnit ? *PrimaryUnit->GetPathName() : TEXT(""),
		GGameUserSettingsIni);
	GConfig->SetString(
		GallerySessionSection,
		TEXT("SecondaryUnit"),
		LaboratorySecondaryUnit ? *LaboratorySecondaryUnit->GetPathName() : (SecondaryUnit ? *SecondaryUnit->GetPathName() : TEXT("")),
		GGameUserSettingsIni);
	GConfig->SetInt(
		GallerySessionSection,
		TEXT("LastAction"),
		static_cast<int32>(LastSelectedAction),
		GGameUserSettingsIni);
	GConfig->SetBool(GallerySessionSection, TEXT("AutoRepeat"), bAutoRepeat, GGameUserSettingsIni);
	GConfig->SetInt(GallerySessionSection, TEXT("ViewMode"), static_cast<int32>(ViewMode), GGameUserSettingsIni);
	GConfig->SetBool(GallerySessionSection, TEXT("BehaviorPreview"), bBehaviorPreviewActive, GGameUserSettingsIni);
	GConfig->SetInt(GallerySessionSection, TEXT("Behavior"), static_cast<int32>(CurrentBehavior), GGameUserSettingsIni);
	GConfig->SetInt(GallerySessionSection, TEXT("PlaybackMode"), static_cast<int32>(CurrentPlaybackMode), GGameUserSettingsIni);
	GConfig->SetInt(GallerySessionSection, TEXT("BehaviorSlot"), CurrentBehaviorSlot, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void AMassBattleUnitGalleryStage::TryScheduleCommandLineScreenshot()
{
	if (bCommandLineScreenshotScheduled)
	{
		return;
	}

	FString ScreenshotPath;
	if (!FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryScreenshot="), ScreenshotPath))
	{
		return;
	}

	bCommandLineScreenshotScheduled = true;
	if (GEngine)
	{
		GEngine->Exec(GetWorld(), TEXT("DisableAllScreenMessages"));
	}
	float Delay = 3.0f;
	FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryScreenshotDelay="), Delay);
	FTimerHandle ScreenshotTimer;
	GetWorldTimerManager().SetTimer(
		ScreenshotTimer,
		this,
		&AMassBattleUnitGalleryStage::CaptureCommandLineScreenshot,
		FMath::Max(0.1f, Delay),
		false);
}

void AMassBattleUnitGalleryStage::CaptureCommandLineScreenshot()
{
	FString ScreenshotPath;
	if (!FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryScreenshot="), ScreenshotPath))
	{
		return;
	}
	ScreenshotPath.TrimQuotesInline();
	ScreenshotPath = FPaths::ConvertRelativePathToFull(ScreenshotPath);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(ScreenshotPath), true);

	if (GEngine && GEngine->GameViewport && FSlateApplication::IsInitialized())
	{
		if (const TSharedPtr<SViewport> ViewportWidget = GEngine->GameViewport->GetGameViewportWidget())
		{
			TArray<FColor> Bitmap;
			FIntVector Size = FIntVector::ZeroValue;
			if (FSlateApplication::Get().TakeScreenshot(ViewportWidget.ToSharedRef(), Bitmap, Size)
				&& Size.X > 0 && Size.Y > 0 && Bitmap.Num() == Size.X * Size.Y)
			{
				const FImageView Image(Bitmap.GetData(), Size.X, Size.Y);
				if (FImageUtils::SaveImageByExtension(*ScreenshotPath, Image))
				{
					UE_LOG(LogMassBattleUnitGallery, Display,
						TEXT("Saved gallery UI screenshot: %s (%dx%d)"), *ScreenshotPath, Size.X, Size.Y);
					return;
				}
			}
		}
	}

	FScreenshotRequest::RequestScreenshot(ScreenshotPath, true, false);
	UE_LOG(LogMassBattleUnitGallery, Warning,
		TEXT("Slate UI capture failed; requested viewport fallback screenshot: %s"), *ScreenshotPath);
}

void AMassBattleUnitGalleryStage::SetStatus(const FText& NewStatus)
{
	if (StatusText.EqualTo(NewStatus))
	{
		return;
	}
	StatusText = NewStatus;
	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryDiagnostics")))
	{
		UE_LOG(LogMassBattleUnitGallery, Display, TEXT("%s"), *StatusText.ToString());
	}
	OnStatusChanged.Broadcast(StatusText);
}

bool AMassBattleUnitGalleryStage::IsEntityAlive(const FEntityHandle& Entity) const
{
	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	if (!MassAPI || !MassAPI->IsValid(Entity) || !MassAPI->HasFlag(Entity, TEXT("Activated")))
	{
		return false;
	}
	const FHealth* Health = MassAPI->GetFragmentPtr<FHealth>(Entity);
	return Health && Health->Current > 0.0f;
}

FVector AMassBattleUnitGalleryStage::GetStageFocusLocation() const
{
	if (ReferenceSkeletalMeshActor)
	{
		const FBox Bounds = ReferenceSkeletalMeshActor->GetComponentsBoundingBox(true);
		if (Bounds.IsValid)
		{
			return Bounds.GetCenter();
		}
	}
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		return PrimarySpawnLocation;
	}
	FVector PrimaryLocation = PrimarySpawnLocation;
	FVector SecondaryLocation = SecondarySpawnLocation;
	if (UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this))
	{
		if (MassAPI->IsValid(PrimaryEntity))
		{
			if (const FLocating* Locating = MassAPI->GetFragmentPtr<FLocating>(PrimaryEntity))
			{
				PrimaryLocation = Locating->Location;
			}
		}
		if (MassAPI->IsValid(SecondaryEntity))
		{
			if (const FLocating* Locating = MassAPI->GetFragmentPtr<FLocating>(SecondaryEntity))
			{
				SecondaryLocation = Locating->Location;
			}
		}
	}
	const FVector Midpoint = SecondaryUnit ? (PrimaryLocation + SecondaryLocation) * 0.5 : PrimaryLocation;
	return FVector(Midpoint.X, Midpoint.Y, FMath::Max(24.0f, Midpoint.Z));
}

float AMassBattleUnitGalleryStage::GetStageFramingRadius() const
{
	if (ReferenceSkeletalMeshActor)
	{
		const FBox Bounds = ReferenceSkeletalMeshActor->GetComponentsBoundingBox(true);
		if (Bounds.IsValid)
		{
			return FMath::Max(24.0f, Bounds.GetExtent().Size() * 1.35f);
		}
	}
	const float PrimarySize = PrimaryUnit
		? (PrimaryUnit->Collider.Radius + PrimaryUnit->Collider.Height * 0.5f) * PrimaryUnit->Scaling.Scale
		: 100.0f;
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		return GalleryRadius(CurrentUnitDistance, PrimarySize);
	}
	const float SecondarySize = SecondaryUnit
		? (SecondaryUnit->Collider.Radius + SecondaryUnit->Collider.Height * 0.5f) * SecondaryUnit->Scaling.Scale
		: 100.0f;
	return FMath::Max3(CurrentUnitDistance * 0.55f, PrimarySize * 2.0f, SecondarySize * 2.0f);
}

float AMassBattleUnitGalleryStage::ComputePreviewDistance(
	const float AttackRange,
	const float DistanceFactor,
	const float MinimumDistance,
	const float MaximumDistance)
{
	const float SafeMinimum = FMath::Max(1.0f, MinimumDistance);
	const float SafeMaximum = FMath::Max(SafeMinimum, MaximumDistance);
	return FMath::Clamp(
		FMath::Max(1.0f, AttackRange) * FMath::Clamp(DistanceFactor, 0.05f, 0.98f),
		SafeMinimum,
		SafeMaximum);
}

int32 AMassBattleUnitGalleryStage::ActionToOtherSlot(const EMassBattleGalleryAction Action)
{
	switch (Action)
	{
	case EMassBattleGalleryAction::Other0: return 0;
	case EMassBattleGalleryAction::Other1: return 1;
	case EMassBattleGalleryAction::Other2: return 2;
	case EMassBattleGalleryAction::Other3: return 3;
	case EMassBattleGalleryAction::Other4: return 4;
	default: return INDEX_NONE;
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGalleryRangePreviewTest,
	"MassBattle.UnitGallery.RangePreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGalleryRangePreviewTest::RunTest(const FString&)
{
	const FVector Origin(0.0, 0.0, 324.0);
	for (const float Range : {16.f, 320.f, 1600.f, 16000.f})
	{
		const FVector Target = GalleryTarget(Origin, FRotator(0.0, 37.0, 0.0), GalleryDistance(Range, 120.f));
		TestTrue(TEXT("3D target distance equals authored range"),
			FMath::IsNearlyEqual(FVector::Dist(Origin, Target), static_cast<double>(Range), 0.001));
		TestEqual(TEXT("Target and aircraft use the same height"), Target.Z, Origin.Z);
	}
	TestEqual(TEXT("No range uses preview spacing"), GalleryDistance(0.f, 120.f), 120.f);
	TestEqual(TEXT("Double range doubles normal framing"),
		GalleryRadius(1600.f, 32.f), 2.f * GalleryRadius(800.f, 32.f));
	TestTrue(TEXT("Short range still fits the model"), GalleryRadius(16.f, 80.f) >= 88.f);

	FVisualizing Binding{};
	TQueue<FAgentSpawnRequest, EQueueMode::Mpsc> Recycles;
	const FEntityHandle Entity(FMassEntityHandle(3, 7));
	Binding.BindingActorClassPtr = AActor::StaticClass();
	QueuePreviewRecycle(Binding, Entity, 41, Recycles);
	TestTrue(TEXT("Permanent bindings are untouched"), Binding.BindingActorClassPtr != nullptr);
	Binding.bIsBindingActorSwappable = true;
	QueuePreviewRecycle(Binding, Entity, 41, Recycles);
	TestTrue(TEXT("Pending bind has no actor to recycle"), Recycles.IsEmpty());
	TestTrue(TEXT("Retired preview cannot bind later"), Binding.BindingActorClassPtr == nullptr);
	Binding.BindingActorPtr = GetMutableDefault<AActor>();
	QueuePreviewRecycle(Binding, Entity, 41, Recycles);
	FAgentSpawnRequest Request;
	TestTrue(TEXT("One recycle request preserves handle, generation and UID"),
		Recycles.Dequeue(Request) && FEntityHandle(Request.Entity) == Entity
			&& Request.UniqueID == 41 && Recycles.IsEmpty());

	UMassBattleAgentConfigDataAsset* Preview = NewObject<UMassBattleAgentConfigDataAsset>();
	Preview->Move.XY.MoveSpeed = 0.f;
	Preview->Attack.Range = 800.f;
	Preview->Move.Z.bCanFly = true;
	Preview->Move.Z.FlyHeight = FVector2f(200.f, 400.f);
	ConfigureGalleryUnit(*Preview);
	TestTrue(TEXT("Preserve Mass fragments"), Preview->Move.bEnable && Preview->Move.XY.MoveSpeed > 0.f);
	TestTrue(TEXT("No approach from spawn"), Preview->Move.XY.bStopActiveMovement && !Preview->Chase.bEnable);
	TestEqual(TEXT("Range unchanged"), Preview->Attack.Range, 800.f);
	TestEqual(TEXT("Stable altitude"), Preview->Move.Z.FlyHeight.X, Preview->Move.Z.FlyHeight.Y);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGalleryPlaybackTest,
	"MassBattle.UnitGallery.Playback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGalleryPlaybackTest::RunTest(const FString&)
{
	using EMode = EMassBattleGalleryPlaybackMode;
	const TArray<int32> Slots = {1, 4, 7};
	int32 Previous = INDEX_NONE;
	for (int32 Round = 0; Round < 32; ++Round)
	{
		const int32 Next = SelectVariant(Slots, Previous, EMode::Random);
		TestTrue(TEXT("Random group uses a different valid slot"), Slots.Contains(Next) && Next != Previous);
		TestEqual(TEXT("A numbered selection remains fixed"), SelectVariant(Slots, Next, EMode::RepeatOne), Next);
		Previous = Next;
	}
	TestEqual(TEXT("New unit without previous slot"), SelectVariant(Slots, 5, EMode::RepeatOne), 1);
	TestEqual(TEXT("Single valid slot"), SelectVariant({6}, 6, EMode::Random), 6);
	TestEqual(TEXT("Empty group"), SelectVariant({}, 1, EMode::Random), INDEX_NONE);
	FAnimData Attacks;
	Attacks.Anim1 = FVector4f(12.f, 1.f, 0.f, 30.f);
	Attacks.Anim7 = FVector4f(42.f, 1.f, 60.f, 90.f);
	LimitAttackToSlot(Attacks, 7);
	FRandomStream Stream(17);
	for (int32 Round = 0; Round < 32; ++Round)
	{
		TestEqual(TEXT("Mass cannot replace a numbered attack"), AnimationHelpers::PickRandomIndex(Attacks, Stream), 7);
	}
	TestEqual(TEXT("Preserve the original clip"), Attacks.Anim7.X, 42.f);
	return true;
}
#endif
