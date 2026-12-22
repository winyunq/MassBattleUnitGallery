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
#include "EngineUtils.h"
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
#include "Subsystems/MassBattleSubsystem.h"
#include "Tasks/MassBattleBPTaskAgentsMoveTo.h"

DEFINE_LOG_CATEGORY_STATIC(LogMassBattleUnitGallery, Log, All);

namespace
{
	const TCHAR* GallerySessionSection = TEXT("MassBattleUnitGallery.Session");

	namespace GalleryAnimation
	{
		void SeedAnimationState(
			FPerLevelAnimState& State,
			const uint8 AnimIndex,
			const uint16 StartFrame,
			const uint16 EndFrame,
			const float PlayRate,
			const bool bLooping,
			const uint8 Lerp0,
			const uint8 Lerp1)
		{
			State = FPerLevelAnimState();
			State.Index0 = AnimIndex;
			State.PlayRate0 = PlayRate;
			State.CurrentFrame0 = StartFrame;
			State.StartFrame0 = StartFrame;
			State.EndFrame0 = EndFrame;
			State.bLoop0 = bLooping;

			State.Index1 = AnimIndex;
			State.PlayRate1 = PlayRate;
			State.CurrentFrame1 = StartFrame;
			State.StartFrame1 = StartFrame;
			State.EndFrame1 = EndFrame;
			State.bLoop1 = bLooping;

			// MassBattleFrame's native montage completion check reads slot 2 even
			// for a level-1 animation. Keep a synchronized shadow there so the
			// existing state machine can still return to its previous state.
			State.Index2 = AnimIndex;
			State.PlayRate2 = PlayRate;
			State.CurrentFrame2 = StartFrame;
			State.StartFrame2 = StartFrame;
			State.EndFrame2 = EndFrame;
			State.bLoop2 = bLooping;
			State.Lerp0 = Lerp0;
			State.Lerp1 = Lerp1;
		}

		bool PlayAnimationData(
			const UObject* WorldContextObject,
			const FEntityHandle& Entity,
			const FVector4f& AnimData,
			const float PlayRate,
			const bool bLooping)
		{
			if (!FMath::IsFinite(AnimData.X)
				|| !FMath::IsFinite(AnimData.Z)
				|| !FMath::IsFinite(AnimData.W)
				|| AnimData.X < 0.0f
				|| AnimData.X >= AnimationHelpers::INVALID_ANIM_INDEX
				|| AnimData.Z < 0.0f
				|| AnimData.W < AnimData.Z)
			{
				return false;
			}

			UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(WorldContextObject);
			FAnimating* Animating = MassAPI ? MassAPI->GetFragmentPtr<FAnimating>(Entity) : nullptr;
			if (!Animating || Animating->PreviousAnimState == EAnimState::Dirty)
			{
				return false;
			}

			const uint8 AnimIndex = static_cast<uint8>(FMath::RoundToInt(AnimData.X));
			const uint16 StartFrame = static_cast<uint16>(FMath::Clamp(
				FMath::RoundToInt(AnimData.Z), 0, static_cast<int32>(MAX_uint16)));
			const uint16 EndFrame = static_cast<uint16>(FMath::Clamp(
				FMath::RoundToInt(AnimData.W), static_cast<int32>(StartFrame), static_cast<int32>(MAX_uint16)));
			const float SafePlayRate = FMath::Max(KINDA_SMALL_NUMBER, PlayRate);

			EAnimState ReturnState = Animating->AnimState;
			if (ReturnState == EAnimState::Montage)
			{
				ReturnState = Animating->PreviousAnimState;
			}
			if (ReturnState == EAnimState::Dirty || ReturnState == EAnimState::Montage)
			{
				ReturnState = EAnimState::Idle;
			}

			// Level 1 renders slot 0, level 2 renders slot 1, and level 3 renders
			// slot 2. Seed all three representations so a pending LOD refresh cannot
			// expose a stale animation before the preview config selects level 1.
			SeedAnimationState(
				Animating->Level1State,
				AnimIndex,
				StartFrame,
				EndFrame,
				SafePlayRate,
				bLooping,
				0,
				0);
			SeedAnimationState(
				Animating->Level2State,
				AnimIndex,
				StartFrame,
				EndFrame,
				SafePlayRate,
				bLooping,
				MAX_uint8,
				0);
			SeedAnimationState(
				Animating->Level3State,
				AnimIndex,
				StartFrame,
				EndFrame,
				SafePlayRate,
				bLooping,
				0,
				MAX_uint8);

			Animating->CurrentAnimBlendLevel = 1;
			Animating->AnimBlendResult = Animating->Level1State;
			Animating->SelectedMontageAnimIndex = AnimationHelpers::INVALID_ANIM_INDEX;
			Animating->MontagePlayRate = SafePlayRate;
			Animating->bMontageLooping = bLooping;
			Animating->PreviousAnimState = ReturnState;
			Animating->AnimState = EAnimState::Montage;
			// The gallery initialized every renderer layer above. Asking the native
			// renderer to initialize Montage would resolve OtherAnimData and replace
			// the raw record, so only its existing advance/completion path is used.
			Animating->bUpdateAnimState = false;
			return true;
		}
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
	// The exhibit anchor is a hard per-frame invariant. Run after normal Mass
	// simulation so no movement/behavior processor can leave the displayed entity
	// away from the world origin at the end of a frame.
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
	// The gallery map may contain an authored Stage actor. Normalize its transform
	// as well as dynamically spawned stages so the platform and displayed entity
	// displayed Mass Entity all share the same world-space origin contract.
	SetActorLocation(
		FVector(0.0f, 0.0f, GetActorLocation().Z),
		false,
		nullptr,
		ETeleportType::TeleportPhysics);
	ApplyStageMaterials();
	if (InitializeReferencePreview())
	{
		return;
	}
	CatalogSubsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMassBattleUnitGallerySubsystem>() : nullptr;
	InitializeSelection();
}

void AMassBattleUnitGalleryStage::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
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
	if (bWaitingForCatalog && CatalogSubsystem && CatalogSubsystem->IsCatalogReady())
	{
		InitializeSelection();
	}

	if (SecondaryEntity.IsSet())
	{
		UpdateSandbagMotion(DeltaSeconds);
	}

	if (bBehaviorPreviewActive
		&& CurrentBehavior == EMassBattleGalleryBehavior::Attack
		&& CurrentAction == EMassBattleGalleryAction::CombatAttack)
	{
		UpdateAttackAnimationSelection();
		if (!IsEntityAlive(SecondaryEntity))
		{
			if (RepeatCountdown < 0.0f)
			{
				RepeatCountdown = GetDefault<UMassBattleUnitGallerySettings>()->RepeatDelay;
				SetStatus(NSLOCTEXT("MassBattleUnitGallery", "RepeatWaiting", "沙袋单位已结束，准备重建攻击测试。"));
			}
			else
			{
				RepeatCountdown -= DeltaSeconds;
				if (RepeatCountdown <= 0.0f)
				{
					RequestPreviewRebuild(EMassBattleGalleryAction::CombatAttack);
				}
			}
		}
		else
		{
			RepeatCountdown = -1.0f;
		}
	}

	if (bBehaviorPreviewActive
		&& CurrentBehavior != EMassBattleGalleryBehavior::Attack)
	{
		AdvanceBehaviorPreview();
	}

	AnchorPrimaryEntityAtWorldOrigin();

	StatusAccumulator += DeltaSeconds;
	if (StatusAccumulator >= 0.25f)
	{
		StatusAccumulator = 0.0f;
		UpdateRuntimeStatus();
	}

	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryDiagnostics"))
		)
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
							TEXT("Range preview: TargetZ=%.3f MobileShots=%d Speed=%.2f Hold=%d MoveTask=%u Moving=%d Stop=%d Appearing=%d YawError=%.1f PitchError=%.1f"),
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
	CurrentBehaviorSlot = FMath::Clamp(SavedBehaviorSlot, 0, 4);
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
		SecondaryUnit = GallerySandbagUnit ? GallerySandbagUnit : PrimaryUnit;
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
		SecondaryUnit = GallerySandbagUnit ? GallerySandbagUnit : PrimaryUnit;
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
	CurrentBehaviorSlot = FMath::Clamp(CurrentBehaviorSlot, 0, 4);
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
	UpdateTurntablePresentation();
	RequestPreviewRebuild(LastSelectedAction);
}

void AMassBattleUnitGalleryStage::SetPrimaryUnit(UMassBattleAgentConfigDataAsset* NewUnit)
{
	if (!NewUnit)
	{
		return;
	}
	PrimaryUnit = NewUnit;
	for (TActorIterator<AMassBattleUnitGalleryPawn> It(GetWorld()); It; ++It)
	{
		It->ResetZoom();
		break;
	}
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		SecondaryUnit = GallerySandbagUnit ? GallerySandbagUnit.Get() : NewUnit;
	}
	SaveSessionState();
	RequestPreviewRebuild(LastSelectedAction);
}

void AMassBattleUnitGalleryStage::SetSecondaryUnit(UMassBattleAgentConfigDataAsset* NewUnit)
{
	if (!NewUnit || ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		return;
	}
	SecondaryUnit = NewUnit;
	LaboratorySecondaryUnit = NewUnit;
	SaveSessionState();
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
	SaveSessionState();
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
	ViewMode = NewViewMode;
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		SecondaryUnit = GallerySandbagUnit ? GallerySandbagUnit : PrimaryUnit;
	}
	else
	{
		SecondaryUnit = LaboratorySecondaryUnit ? LaboratorySecondaryUnit : PrimaryUnit;
	}
	SaveSessionState();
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

	CurrentBehavior = Behavior;
	CurrentPlaybackMode = PlaybackMode;
	CurrentBehaviorSlot = ValidSlots.Contains(SlotIndex) ? SlotIndex
		: (ValidSlots.IsEmpty() ? INDEX_NONE : ValidSlots[0]);
	CurrentBehaviorSlots = ValidSlots;
	bBehaviorPreviewActive = true;
	LastSelectedAction = Behavior == EMassBattleGalleryBehavior::Attack
		? EMassBattleGalleryAction::CombatAttack
		: EMassBattleGalleryAction::Idle;
	SaveSessionState();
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
	SaveSessionState();
	OnStageChanged.Broadcast();
}

void AMassBattleUnitGalleryStage::AddTurntableInput(const float YawDelta)
{
	if (FMath::IsNearlyZero(YawDelta))
	{
		return;
	}
	for (TActorIterator<AMassBattleUnitGalleryPawn> It(GetWorld()); It; ++It)
	{
		It->AddOrbitInput(YawDelta, 0.0f);
		break;
	}
	SaveSessionState();
}

void AMassBattleUnitGalleryStage::ResetTurntable()
{
	for (TActorIterator<AMassBattleUnitGalleryPawn> It(GetWorld()); It; ++It)
	{
		It->ResetView();
		break;
	}
	SaveSessionState();
}

void AMassBattleUnitGalleryStage::RequestPreviewRebuild(const EMassBattleGalleryAction RequestedAction)
{
	// A unit click changes the desired state; it is not a request to preserve an
	// intermediate exhibit.  Hide and destroy the two current slots immediately,
	// then let this frame's final selection create exactly one replacement pair.
	LastSelectedAction = RequestedAction;
	PendingAction = RequestedAction;
	if (bPreviewRebuildScheduled)
	{
		return;
	}

	DestroyCurrentMassUnits();
	bPreviewRebuildScheduled = true;
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		bPreviewRebuildScheduled = false;
		RebuildPreviewEntities(PendingAction);
	}));
}

void AMassBattleUnitGalleryStage::RebuildPreviewEntities(const EMassBattleGalleryAction RequestedAction)
{
	LastSelectedAction = RequestedAction;
	PendingAction = RequestedAction;
	CurrentAction = EMassBattleGalleryAction::Idle;
	RepeatCountdown = -1.0f;
	bPendingBehaviorStart = false;
	bAwaitingBehaviorCompletion = false;
	bAttackVariantPrimed = false;
	// Start the Gerono figure-eight at its range-most point: the target is first
	// materialized at the authored Attack.Range anchor and moves continuously
	// from there without an initial teleport.
	SandbagMotionPhase = UE_HALF_PI;
	DestroyCurrentMassUnits();

	if (!PrimaryUnit)
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "NoPrimary", "请选择一个 MassBattleFrame 主单位。"));
		OnStageChanged.Broadcast();
		return;
	}

	const UMassBattleUnitGallerySettings* Settings = GetDefault<UMassBattleUnitGallerySettings>();
	// Unit spacing always comes from MassBattleFrame's authored attack range.
	// Camera observation distance is a separate concern handled by the gallery
	// pawn; it must never leak into or fabricate gameplay range data.
	const float AuthoredAttackRange = PrimaryUnit->Attack.Range;
	const bool bCenteredGallery = ViewMode == EMassBattleGalleryViewMode::Gallery;
	if (bCenteredGallery)
	{
		// The showcased unit remains at the stage origin. A dedicated invisible,
		// passive MassBattle unit sits exactly Attack.Range uu in front.
		SecondaryUnit = GallerySandbagUnit ? GallerySandbagUnit : PrimaryUnit;
		CurrentUnitDistance = FMath::Max(1.0f, AuthoredAttackRange);
	}
	else
	{
		CurrentUnitDistance = ComputePreviewDistance(
			AuthoredAttackRange,
			Settings->RangeDistanceFactor,
			Settings->MinimumUnitDistance,
			Settings->MaximumUnitDistance);
	}

	const float PrimaryX = bCenteredGallery ? 0.0f : (SecondaryUnit ? -CurrentUnitDistance * 0.5f : 0.0f);
	const float SecondaryX = bCenteredGallery ? CurrentUnitDistance : CurrentUnitDistance * 0.5f;
	const FVector SurfaceOrigin = GetDisplaySurfaceOrigin();
	// Keep the passive preview target at the displayed unit's authored flight
	// height so an aircraft does not aim every tracer diagonally at the deck.
	const float PrimaryFlightHeight = PrimaryUnit->Move.Z.bCanFly
		? FMath::Max(0.0f, (PrimaryUnit->Move.Z.FlyHeight.X + PrimaryUnit->Move.Z.FlyHeight.Y) * 0.5f)
		: 0.0f;
	PrimarySpawnLocation = SurfaceOrigin + FVector(PrimaryX, 0.0f, 0.0f);
	SecondaryAnchorLocation = SurfaceOrigin + FVector(SecondaryX, 0.0f, PrimaryFlightHeight);
	SecondarySpawnLocation = SecondaryAnchorLocation;

	ActivePrimaryTeam = FMath::Clamp(Settings->PrimaryTeam, 0, 9);
	// Ordinary gallery states are genuinely teammate-only. MassBattleFrame still
	// applies its native team filter to an explicit ChaseAttack target, however,
	// so Attack previews temporarily use the configured test team. Passivity
	// is independent of team: only the showcased entity is submitted to the task,
	// and ApplyPassiveSandbagPolicy disables every active intent on the sandbag.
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
		FRotator::ZeroRotator);
	SecondaryEntity = SecondaryUnit
		? SpawnPreviewEntity(
			SecondaryUnit,
			ActiveTargetTeam,
			Settings->TrainingTargetHealth,
			SecondarySpawnLocation,
			FRotator(0.0f, 180.0f, 0.0f))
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
		if (MassAPI->IsValid(SecondaryEntity))
		{
			// Mass deletion is applied by its next processing pass. Hide this
			// gallery-owned slot immediately so rapid selection changes never show
			// the outgoing target alongside the newly spawned preview.
			if (FVisualize* Visualize = MassAPI->GetFragmentPtr<FVisualize>(SecondaryEntity))
			{
				Visualize->bEnable = false;
			}
			MassAPI->SetFlag(SecondaryEntity, static_cast<EEntityFlags>(EBattleFlags::PendingDestroy));
			MassBattle->EntitiesToDestroyQueue.GetThreadBuffer().Emplace(
				SecondaryEntity, MassBattle->FindUIDByEntity(SecondaryEntity));
		}
		if (MassAPI->IsValid(PrimaryEntity))
		{
			if (FVisualize* Visualize = MassAPI->GetFragmentPtr<FVisualize>(PrimaryEntity))
			{
				Visualize->bEnable = false;
			}
			MassAPI->SetFlag(PrimaryEntity, static_cast<EEntityFlags>(EBattleFlags::PendingDestroy));
			MassBattle->EntitiesToDestroyQueue.GetThreadBuffer().Emplace(
				PrimaryEntity, MassBattle->FindUIDByEntity(PrimaryEntity));
		}
	}

	PrimaryEntity = FEntityHandle();
	SecondaryEntity = FEntityHandle();
	AttackTask = nullptr;
	bPendingBehaviorStart = false;
	bAwaitingBehaviorCompletion = false;
	bAttackVariantPrimed = false;
}

FEntityHandle AMassBattleUnitGalleryStage::SpawnPreviewEntity(
	UMassBattleAgentConfigDataAsset* Unit,
	const int32 Team,
	const float HealthOverride,
	const FVector& Location,
	const FRotator& Rotation)
{
	if (!Unit)
	{
		return FEntityHandle();
	}

	UMassBattleAgentConfigDataAsset* SpawnUnit = Unit;
	if (Unit == PrimaryUnit && bBehaviorPreviewActive)
	{
		if (const FAnimData* BehaviorData = GetBehaviorAnimData(CurrentBehavior))
		{
			SpawnUnit = DuplicateObject<UMassBattleAgentConfigDataAsset>(
				Unit, this, MakeUniqueObjectName(this, Unit->GetClass(), Unit->GetFName()));
			SpawnUnit->SetFlags(RF_Transient);
			SpawnUnit->AnimShared.AnimData.OtherAnimData = *BehaviorData;
			if (ViewMode == EMassBattleGalleryViewMode::Gallery && CurrentBehavior == EMassBattleGalleryBehavior::Move)
			{
				// The selected movement preview owns animation from the first frame.
				SpawnUnit->Appear.bEnable = false;
			}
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

void AMassBattleUnitGalleryStage::FinishPreviewRebuild()
{
	CurrentAction = PendingAction;
	if (ViewMode == EMassBattleGalleryViewMode::Gallery && PrimaryUnit && !PrimaryUnit->Move.Z.bCanFly)
	{
		if (UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this))
		{
			if (FMove* Move = MassAPI->GetFragmentPtr<FMove>(PrimaryEntity))
			{
				Move->Z.bEnable = false;
			}
		}
	}
	AnchorPrimaryEntityAtWorldOrigin();
	ApplyPassiveSandbagPolicy();
	// Snap the target to its gallery-owned airborne anchor before activating an
	// attack task so even the first burst uses the level flight line.
	UpdateSandbagMotion(0.0f);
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
	if (bBehaviorPreviewActive && CurrentBehavior == EMassBattleGalleryBehavior::Attack)
	{
		StartCombatAttack();
	}
	else if (bBehaviorPreviewActive)
	{
		StartBehaviorPreview();
	}
	else
	{
		ExecuteCurrentAction();
	}
	SaveSessionState();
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
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		// The renderer places the mesh pivot below the spawned collider center.
		if (const FLocating* Target = MassAPI->GetFragmentPtr<FLocating>(SecondaryEntity))
		{
			SecondaryAnchorLocation.Z = Target->Location.Z;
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
		Tracing->LastKnownTargetLocation = SecondaryAnchorLocation;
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
		Move->XY.bStopActiveMovement = true;
	}
	if (FMoving* Moving = MassAPI->GetFragmentPtr<FMoving>(SecondaryEntity))
	{
		Moving->CurrentVelocity = FVector3f::ZeroVector;
		Moving->DesiredVelocity = FVector3f::ZeroVector;
		Moving->PendingInputVector = FVector3f::ZeroVector;
		Moving->LastInputVector = FVector3f::ZeroVector;
		Moving->CurrentAngularVelocity = 0.0f;
		Moving->Goal = SecondaryAnchorLocation;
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
	const bool bMovingExhibit = PrimaryUnit && PrimaryUnit->Move.bEnable
		&& (CurrentAction == EMassBattleGalleryAction::MoveLoop
			|| (bBehaviorPreviewActive && CurrentBehavior == EMassBattleGalleryBehavior::Move));
	if (ViewMode != EMassBattleGalleryViewMode::Gallery || bMovingExhibit)
	{
		return;
	}

	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	if (!MassAPI || !MassAPI->IsValid(PrimaryEntity))
	{
		return;
	}
	if (CurrentAction == EMassBattleGalleryAction::CombatAttack && PrimaryUnit && PrimaryUnit->Move.bEnable)
	{
		const FMBSTMobileFireShared* Fire = MassAPI->GetSharedFragmentPtr<FMBSTMobileFireShared>(PrimaryEntity);
		if (Fire && Fire->MobilityPolicy == EMBSTFireMobilityPolicy::AimAndFireWhileMoving)
		{
			return;
		}
	}

	const bool bSingleTurretExhibit = MassAPI->HasTag<FMBSTSingleTurretTag>(PrimaryEntity);

	if (FLocating* Locating = MassAPI->GetFragmentPtr<FLocating>(PrimaryEntity))
	{
		const FVector PreviousLocation = Locating->Location;
		// The gallery owns only the horizontal showcase anchor. MassBattleFrame
		// still owns Z (ground offset, collider centre, flying height, and so on).
		// Keeping all three location histories on world XY zero also prevents a
		// movement/animation transition from restoring the randomized spawn point.
		Locating->Location.X = 0.0f;
		Locating->Location.Y = 0.0f;
		Locating->PreLocation.X = 0.0f;
		Locating->PreLocation.Y = 0.0f;
		Locating->InitialLocation.X = 0.0f;
		Locating->InitialLocation.Y = 0.0f;
		if (bSingleTurretExhibit)
		{
			// Static exhibits are presentation objects, not ground-simulation
			// participants. Preserve the authored spawn altitude as well as XY.
			Locating->Location.Z = Locating->InitialLocation.Z;
			Locating->PreLocation.Z = Locating->InitialLocation.Z;
		}

		if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryDiagnostics"))
			&& (!FMath::IsNearlyZero(PreviousLocation.X, UE_KINDA_SMALL_NUMBER)
				|| !FMath::IsNearlyZero(PreviousLocation.Y, UE_KINDA_SMALL_NUMBER)))
		{
			UE_LOG(LogMassBattleUnitGallery, Display,
				TEXT("Corrected displayed Mass Entity to world XY origin: From=(%.6f,%.6f,%.6f) To=(0.000000,0.000000,%.6f)"),
				PreviousLocation.X,
				PreviousLocation.Y,
				PreviousLocation.Z,
				Locating->Location.Z);
		}
	}

	// Do not let an accumulated movement intent re-apply displacement next frame.
	// Attack remains a native ChaseAttack task; at authored range it can attack the
	// invisible target without translating the showcased entity.
	//
	// A single-turret exhibit has a stronger invariant: the vehicle hull is a
	// static presentation platform. Native ChaseAttack may still publish chassis
	// steering, but the gallery consumes only its target/combat intent. The turret
	// receives that target explicitly below and remains the sole rotating part.
	if (bSingleTurretExhibit)
	{
		if (FMove* Move = MassAPI->GetFragmentPtr<FMove>(PrimaryEntity))
		{
			Move->XY.bStopActiveMovement = true;
			Move->Z.bEnable = false;
		}
		if (FRotating* Rotating = MassAPI->GetFragmentPtr<FRotating>(PrimaryEntity))
		{
			const FRotator3f LaneFacing(0.0f, static_cast<float>(GetActorRotation().Yaw), 0.0f);
			Rotating->Rotation = LaneFacing;
			Rotating->Direction = LaneFacing.Vector();
			Rotating->RotationQuat = LaneFacing.Quaternion();
			Rotating->DesiredRotationQuat = Rotating->RotationQuat;
		}

		const bool bMobileFireAiming = CurrentAction == EMassBattleGalleryAction::CombatAttack
			&& MassAPI->HasTag<FMBSTMobileFireTag>(PrimaryEntity);
		if (!bMobileFireAiming && MassAPI->IsValid(SecondaryEntity))
		{
			if (const FLocating* TargetLocation =
				MassAPI->GetFragmentPtr<FLocating>(SecondaryEntity))
			{
				UMBSTSingleTurretBlueprintLibrary::AimTurretAtWorldLocation(
					this,
					PrimaryEntity,
					TargetLocation->Location,
					false);
			}
		}
	}
	if (FMoving* Moving = MassAPI->GetFragmentPtr<FMoving>(PrimaryEntity))
	{
		Moving->CurrentVelocity.X = 0.0f;
		Moving->CurrentVelocity.Y = 0.0f;
		Moving->DesiredVelocity.X = 0.0f;
		Moving->DesiredVelocity.Y = 0.0f;
		Moving->PendingInputVector.X = 0.0f;
		Moving->PendingInputVector.Y = 0.0f;
		Moving->LastInputVector.X = 0.0f;
		Moving->LastInputVector.Y = 0.0f;
		Moving->Goal.X = 0.0f;
		Moving->Goal.Y = 0.0f;
		Moving->bMovingToGoal = false;
		if (bSingleTurretExhibit)
		{
			Moving->CurrentVelocity = FVector3f::ZeroVector;
			Moving->DesiredVelocity = FVector3f::ZeroVector;
			Moving->PendingInputVector = FVector3f::ZeroVector;
			Moving->LastInputVector = FVector3f::ZeroVector;
			Moving->CurrentAngularVelocity = 0.0f;
			Moving->bMoveInputIgnored = true;
		}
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

void AMassBattleUnitGalleryStage::UpdateSandbagMotion(const float DeltaSeconds)
{
	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	if (!MassAPI || !MassAPI->IsValid(SecondaryEntity) || SecondaryEntity == PrimaryEntity)
	{
		return;
	}

	const UMassBattleUnitGallerySettings* Settings = GetDefault<UMassBattleUnitGallerySettings>();
	FVector TargetLocation = SecondaryAnchorLocation;
	FRotator TargetFacing(0.0f, 180.0f, 0.0f);
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		const float Period = FMath::Max(1.0f, Settings->GallerySandbagYawSweepPeriod);
		SandbagMotionPhase = FMath::Fmod(
			SandbagMotionPhase + DeltaSeconds * UE_TWO_PI / Period, UE_TWO_PI);

		float SweepYaw = 0.0f;
		if (Settings->bEnableGallerySandbagYawSweep)
		{

			// Leave room for the board on both sides of the firing lane.
			constexpr float TargetLaneHalfWidth = 120.0f;
			float LaneHalfAngle = FMath::RadiansToDegrees(FMath::Asin(
				FMath::Min(1.0f, TargetLaneHalfWidth / CurrentUnitDistance)));
			if (const FMBSTSingleTurretShared* Turret = MassAPI->GetSharedFragmentPtr<FMBSTSingleTurretShared>(PrimaryEntity))
			{
				const float TraverseHalfAngle = FMath::Min(-Turret->YawLimitsDegrees.X, Turret->YawLimitsDegrees.Y);
				LaneHalfAngle = FMath::Min(LaneHalfAngle, FMath::Max(0.0f, TraverseHalfAngle));
			}
			const float SweepHalfAngle = FMath::Clamp(
				Settings->GallerySandbagYawAmplitudeDegrees, 0.0f, LaneHalfAngle);
			SweepYaw = SweepHalfAngle * FMath::Sin(SandbagMotionPhase);
		}

		const float LaneYaw = GetActorRotation().Yaw + SweepYaw;
		TargetLocation = PrimarySpawnLocation + FRotator(0.0f, LaneYaw, 0.0f).Vector() * CurrentUnitDistance;
		constexpr float TargetLiftHeight = 72.0f;
		TargetLocation.Z = SecondaryAnchorLocation.Z
			+ TargetLiftHeight * (0.5f - 0.5f * FMath::Cos(SandbagMotionPhase));
		TargetFacing.Yaw = LaneYaw + 180.0f;
	}

	SecondarySpawnLocation = TargetLocation;
	UMassBattleFuncLib::SetAgentLocation(this, SecondaryEntity, TargetLocation);
	UMassBattleFuncLib::SetAgentRotation(this, SecondaryEntity, TargetFacing);
	if (FRotating* Rotating = MassAPI->GetFragmentPtr<FRotating>(SecondaryEntity))
	{
		Rotating->DesiredRotationQuat = FQuat4f(TargetFacing.Quaternion());
	}

	if (FMoving* Moving = MassAPI->GetFragmentPtr<FMoving>(SecondaryEntity))
	{
		Moving->CurrentVelocity = FVector3f::ZeroVector;
		Moving->DesiredVelocity = FVector3f::ZeroVector;
		Moving->PendingInputVector = FVector3f::ZeroVector;
		Moving->LastInputVector = FVector3f::ZeroVector;
		Moving->Goal = TargetLocation;
		Moving->MoveState = EMoveState::None;
		Moving->bMovingToGoal = false;
	}
}

void AMassBattleUnitGalleryStage::UpdateTurntablePresentation()
{
	const bool bCenteredGallery = ViewMode == EMassBattleGalleryViewMode::Gallery;
	const float PrimaryX = bCenteredGallery ? 0.0f : (SecondaryUnit ? -CurrentUnitDistance * 0.5f : 0.0f);
	const float SecondaryX = bCenteredGallery ? CurrentUnitDistance : CurrentUnitDistance * 0.5f;
	const FVector SurfaceOrigin = GetDisplaySurfaceOrigin();
	PrimarySpawnLocation = SurfaceOrigin + FVector(PrimaryX, 0.0f, 0.0f);
	SecondaryAnchorLocation = SurfaceOrigin + FVector(SecondaryX, 0.0f, 0.0f);
}

void AMassBattleUnitGalleryStage::ExecuteCurrentAction()
{
	switch (CurrentAction)
	{
	case EMassBattleGalleryAction::Idle:
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "IdleRunning", "MassBattleFrame 待机状态：两个单位同队，不触发额外指令。"));
		break;
	case EMassBattleGalleryAction::MoveLoop:
		StartMoveLoop();
		break;
	case EMassBattleGalleryAction::CombatAttack:
		StartCombatAttack();
		break;
	default:
		StartOtherMontage(ActionToOtherSlot(CurrentAction));
		break;
	}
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
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "AttackMissingEntity", "攻击状态需要展示单位与专用隐形沙袋两个有效 Mass Entity。"));
		return;
	}

	TArray<FEntityHandle> Attackers;
	Attackers.Add(PrimaryEntity);
	FMBMoveFailCondition FailConditions;
	FailConditions.StuckTimeLimit = 0.0f;
	AttackTask = UMassBattleBPTaskAgentsChaseAttack::AgentsChaseAttack(
		this,
		Attackers,
		SecondaryEntity,
		false,
		FailConditions,
		FAgentTaskVisualizationConfig());
	if (AttackTask)
	{
		AttackTask->Activate();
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

void AMassBattleUnitGalleryStage::StartMoveLoop()
{
	if (!PrimaryUnit || !PrimaryUnit->Move.bEnable || !IsEntityAlive(PrimaryEntity))
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "MoveDisabled", "主单位的 MassBattleFrame Move 未启用。"));
		return;
	}

	const bool bCombatMove = CurrentAction == EMassBattleGalleryAction::CombatAttack;
	if (!bCombatMove)
	{
		CurrentBehavior = EMassBattleGalleryBehavior::Move;
		CurrentBehaviorSlots = GetValidBehaviorSlots(CurrentBehavior);
		if (CurrentBehaviorSlots.IsEmpty())
		{
			return;
		}
		CurrentBehaviorSlot = CurrentBehaviorSlots.Contains(CurrentBehaviorSlot)
			? CurrentBehaviorSlot
			: CurrentBehaviorSlots[0];
		bBehaviorPreviewActive = true;
	}

	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		float NearLeg = 170.0f;
		float FarLeg = 170.0f;
		if (UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this))
		{
			if (FMove* Move = MassAPI->GetFragmentPtr<FMove>(PrimaryEntity))
			{
				Move->XY.bStopActiveMovement = false;
				if (bCombatMove)
				{
					const FMBSTSingleTurretShared* Turret = MassAPI->GetSharedFragmentPtr<FMBSTSingleTurretShared>(PrimaryEntity);
					const FMBSTMobileFireShared* Fire = MassAPI->GetSharedFragmentPtr<FMBSTMobileFireShared>(PrimaryEntity);
					if (Turret && Fire && Turret->YawSpeedDegreesPerSecond > 0.0f)
					{
						const float AimSeconds = 180.0f / Turret->YawSpeedDegreesPerSecond + Fire->WindupSeconds;
						FarLeg = CurrentUnitDistance + Move->XY.MoveSpeed * AimSeconds + Move->XY.AcceptanceRadius;
						NearLeg = FMath::Min(NearLeg, CurrentUnitDistance * 0.5f);
					}
				}
			}
			if (FMoving* Moving = MassAPI->GetFragmentPtr<FMoving>(PrimaryEntity))
			{
				Moving->bMoveInputIgnored = false;
			}
			MassAPI->ClearFlag(PrimaryEntity, TEXT("Appearing"));
		}
		const FVector LaneAxis = GetActorForwardVector().GetSafeNormal2D();
		const FVector NearPoint = PrimarySpawnLocation + LaneAxis * NearLeg;
		const FVector FarPoint = PrimarySpawnLocation - LaneAxis * FarLeg;
		const FVector FirstPoint = bCombatMove ? FarPoint : NearPoint;
		FMBMoveGoal Goal;
		Goal.Locations.Add(FirstPoint);
		FMBMoveNavigation Navigation;
		Navigation.Mode = ENavMode::Custom;
		Navigation.CustomPathMode = ECustomPathMode::PingPong;
		Navigation.CustomPaths.AddDefaulted_GetRef().Points = {FirstPoint, bCombatMove ? NearPoint : FarPoint};
		if (UMassBattleBPTaskAgentsMoveTo* Task = UMassBattleBPTaskAgentsMoveTo::AgentsMoveTo(
			this, {PrimaryEntity}, MoveTemp(Goal), MoveTemp(Navigation)))
		{
			Task->Activate();
		}
	}
	if (!bCombatMove)
	{
		PlayCurrentBehaviorVariant();
	}
}

void AMassBattleUnitGalleryStage::StartOtherMontage(const int32 SlotIndex)
{
	if (!PrimaryUnit || !IsEntityAlive(PrimaryEntity) || SlotIndex < 0 || SlotIndex > 4)
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "MontageInvalid", "MassBattleFrame 附加动作不可用。"));
		return;
	}

	const FVector4f AnimData = AnimationHelpers::GetDataFromIndex(PrimaryUnit->AnimShared.AnimData.OtherAnimData, SlotIndex);
	if (AnimData.X < 0.0f)
	{
		SetStatus(FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "MontageMissing", "此 MassBattleFrame 单位没有配置附加动作槽 {0}。"),
			FText::AsNumber(SlotIndex + 1)));
		return;
	}

	UMassBattleFuncLib::PlayMontage(this, PrimaryEntity, SlotIndex, 1.0f, true);
	SetStatus(FText::Format(
		NSLOCTEXT("MassBattleUnitGallery", "MontageRunning", "MassBattleFrame 正在循环附加动作槽 {0}。"),
		FText::AsNumber(SlotIndex + 1)));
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
	if (!AnimData)
	{
		return Slots;
	}
	for (int32 Slot = 0; Slot < 5; ++Slot)
	{
		if (AnimationHelpers::GetDataFromIndex(*AnimData, Slot).X >= 0.0f)
		{
			Slots.Add(Slot);
		}
	}
	return Slots;
}

void AMassBattleUnitGalleryStage::StartBehaviorPreview()
{
	if (CurrentBehavior == EMassBattleGalleryBehavior::Attack)
	{
		StartCombatAttack();
		return;
	}
	if (CurrentBehavior == EMassBattleGalleryBehavior::Hit)
	{
		PlayBehavior(CurrentBehavior, CurrentBehaviorSlot, CurrentPlaybackMode);
		return;
	}
	if (ViewMode == EMassBattleGalleryViewMode::Gallery
		&& CurrentBehavior == EMassBattleGalleryBehavior::Move
		&& PrimaryUnit && PrimaryUnit->Move.bEnable)
	{
		StartMoveLoop();
		return;
	}
	CurrentBehaviorSlots = GetValidBehaviorSlots(CurrentBehavior);
	if (CurrentBehaviorSlots.IsEmpty() || !IsEntityAlive(PrimaryEntity))
	{
		bBehaviorPreviewActive = false;
		SetStatus(FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "BehaviorPreviewUnavailable", "{0} 无可播放动画，或展示单位尚未进入 MassBattleFrame。"),
			GetMassBattleGalleryBehaviorText(CurrentBehavior)));
		return;
	}
	if (!CurrentBehaviorSlots.Contains(CurrentBehaviorSlot))
	{
		CurrentBehaviorSlot = CurrentBehaviorSlots[0];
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
		// A newly created preview entity needs its first native render-state
		// update before an override montage can be retained. This waits on that
		// state transition rather than on elapsed time.
		bPendingBehaviorStart = true;
		return;
	}

	// The raw-record player belongs to this gallery plugin. MassBattleFrame still
	// owns frame advancement and the Montage end transition, but its public API and
	// runtime fragments remain unchanged.
	UMassBattleFuncLib::PlayMontage(this, PrimaryEntity, CurrentBehaviorSlot, 1.0f, false);
	bAwaitingBehaviorCompletion = true;

	const int32 VariantOrdinal = FMath::Max(0, CurrentBehaviorSlots.IndexOfByKey(CurrentBehaviorSlot)) + 1;
	SetStatus(FText::Format(
		NSLOCTEXT("MassBattleUnitGallery", "BehaviorPreviewRunning", "状态循环：{0} {1} · {2}。当前动画播放结束后再继续。"),
		GetMassBattleGalleryBehaviorText(CurrentBehavior),
		FText::AsNumber(VariantOrdinal),
		GetMassBattleGalleryPlaybackModeText(CurrentPlaybackMode)));
}

void AMassBattleUnitGalleryStage::UpdateAttackAnimationSelection()
{
	if (CurrentBehaviorSlots.IsEmpty())
	{
		CurrentBehaviorSlots = GetValidBehaviorSlots(EMassBattleGalleryBehavior::Attack);
	}
	if (CurrentBehaviorSlots.IsEmpty() || !IsEntityAlive(PrimaryEntity))
	{
		return;
	}

	UMassAPISubsystem* MassAPI = UMassAPISubsystem::GetPtr(this);
	FAnimating* Animating = MassAPI ? MassAPI->GetFragmentPtr<FAnimating>(PrimaryEntity) : nullptr;
	if (!Animating || Animating->SelectedAttackAnimIndex != AnimationHelpers::INVALID_ANIM_INDEX)
	{
		return;
	}

	if (!CurrentBehaviorSlots.Contains(CurrentBehaviorSlot))
	{
		CurrentBehaviorSlot = CurrentBehaviorSlots[0];
	}
	else if (bAttackVariantPrimed)
	{
		if (CurrentPlaybackMode == EMassBattleGalleryPlaybackMode::Sequential)
		{
			const int32 CurrentIndex = CurrentBehaviorSlots.IndexOfByKey(CurrentBehaviorSlot);
			CurrentBehaviorSlot = CurrentBehaviorSlots[(FMath::Max(0, CurrentIndex) + 1) % CurrentBehaviorSlots.Num()];
		}
		else if (CurrentPlaybackMode == EMassBattleGalleryPlaybackMode::Random)
		{
			int32 NextIndex = FMath::RandHelper(CurrentBehaviorSlots.Num());
			if (CurrentBehaviorSlots.Num() > 1 && CurrentBehaviorSlots[NextIndex] == CurrentBehaviorSlot)
			{
				NextIndex = (NextIndex + 1) % CurrentBehaviorSlots.Num();
			}
			CurrentBehaviorSlot = CurrentBehaviorSlots[NextIndex];
		}
	}

	Animating->SelectedAttackAnimIndex = static_cast<uint8>(CurrentBehaviorSlot);
	bAttackVariantPrimed = true;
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

	if (CurrentPlaybackMode == EMassBattleGalleryPlaybackMode::Sequential)
	{
		const int32 CurrentIndex = CurrentBehaviorSlots.IndexOfByKey(CurrentBehaviorSlot);
		CurrentBehaviorSlot = CurrentBehaviorSlots[(FMath::Max(0, CurrentIndex) + 1) % CurrentBehaviorSlots.Num()];
	}
	else if (CurrentPlaybackMode == EMassBattleGalleryPlaybackMode::Random)
	{
		int32 NextIndex = FMath::RandHelper(CurrentBehaviorSlots.Num());
		if (CurrentBehaviorSlots.Num() > 1 && CurrentBehaviorSlots[NextIndex] == CurrentBehaviorSlot)
		{
			NextIndex = (NextIndex + 1) % CurrentBehaviorSlots.Num();
		}
		CurrentBehaviorSlot = CurrentBehaviorSlots[NextIndex];
	}
	PlayCurrentBehaviorVariant();
}

void AMassBattleUnitGalleryStage::UpdateCameraFraming() const
{
	for (TActorIterator<AMassBattleUnitGalleryPawn> It(GetWorld()); It; ++It)
	{
		FVector Focus = GetStageFocusLocation();
		float Radius = GetStageFramingRadius();
		if (ViewMode == EMassBattleGalleryViewMode::Gallery)
		{
			if (CurrentAction == EMassBattleGalleryAction::CombatAttack)
			{
				Focus += GetActorForwardVector().GetSafeNormal2D() * (CurrentUnitDistance * 0.5f);
				Radius = FMath::Max(Radius, CurrentUnitDistance * 0.65f);
			}
			else if (bBehaviorPreviewActive && CurrentBehavior == EMassBattleGalleryBehavior::Move)
			{
				Radius = FMath::Max(Radius, 215.0f);
			}
		}
		It->FrameStage(Focus, Radius);
		break;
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
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		return GetDisplaySurfaceOrigin();
	}
	if (ReferenceSkeletalMeshActor)
	{
		const FBox Bounds = ReferenceSkeletalMeshActor->GetComponentsBoundingBox(true);
		if (Bounds.IsValid)
		{
			return Bounds.GetCenter();
		}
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
	const FVector Midpoint = ViewMode == EMassBattleGalleryViewMode::Gallery
		? PrimaryLocation
		: (SecondaryUnit
		? (PrimaryLocation + SecondaryLocation) * 0.5f
		: PrimaryLocation);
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
	const float SecondarySize = SecondaryUnit
		? (SecondaryUnit->Collider.Radius + SecondaryUnit->Collider.Height * 0.5f) * SecondaryUnit->Scaling.Scale
		: 100.0f;
	if (ViewMode == EMassBattleGalleryViewMode::Gallery)
	{
		// The camera orbits the showcased unit, never the midpoint to a distant
		// artillery target. The dedicated invisible sandbag remains at range in front.
		return FMath::Max(24.0f, PrimarySize * 2.0f);
	}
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
