#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MassAPIStructs.h"
#include "MassBattleUnitGalleryTypes.h"
#include "MassBattleUnitGalleryStage.generated.h"

class AMassUnitInHere;
class ASkeletalMeshActor;
class UMassBattleAgentConfigDataAsset;
class UMassBattleBPTaskAgentsChaseAttack;
class UMassBattleUnitGallerySubsystem;
class URectLightComponent;
class USceneComponent;
class USkyLightComponent;
class USpotLightComponent;
class UStaticMeshComponent;
struct FAnimData;

/**
 * Thin MassBattleFrame gallery controller.
 *
 * Units are never authored or spawned by a parallel gallery implementation.
 * Every preview slot is materialized through the project's existing
 * AMassUnitInHere actor, and every action is executed by MassBattleFrame.
 */
UCLASS(BlueprintType, Blueprintable)
class MASSBATTLEUNITGALLERY_API AMassBattleUnitGalleryStage : public AActor
{
	GENERATED_BODY()

public:
	AMassBattleUnitGalleryStage();

	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SetPrimaryUnit(UMassBattleAgentConfigDataAsset* NewUnit);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SetSecondaryUnit(UMassBattleAgentConfigDataAsset* NewUnit);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SwapUnits();

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SetViewMode(EMassBattleGalleryViewMode NewViewMode);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void PlayBehavior(EMassBattleGalleryBehavior Behavior, int32 SlotIndex, EMassBattleGalleryPlaybackMode PlaybackMode);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void RebuildStage();

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void RunAction(EMassBattleGalleryAction Action);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SetAutoRepeat(bool bEnabled);

	/** Legacy Blueprint entry point; now orbits the camera without moving the platform or Mass entities. */
	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery|Stage")
	void AddTurntableInput(float YawDelta);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery|Stage")
	void ResetTurntable();

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery|Stage")
	float GetTurntableYaw() const { return 0.0f; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	UMassBattleAgentConfigDataAsset* GetPrimaryUnit() const { return PrimaryUnit; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	UMassBattleAgentConfigDataAsset* GetSecondaryUnit() const { return SecondaryUnit; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	float GetCurrentUnitDistance() const { return CurrentUnitDistance; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	EMassBattleGalleryAction GetCurrentAction() const { return CurrentAction; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	bool GetAutoRepeat() const { return bAutoRepeat; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	EMassBattleGalleryViewMode GetViewMode() const { return ViewMode; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	bool IsBehaviorPreviewActive() const { return bBehaviorPreviewActive; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	EMassBattleGalleryBehavior GetCurrentBehavior() const { return CurrentBehavior; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	EMassBattleGalleryPlaybackMode GetCurrentPlaybackMode() const { return CurrentPlaybackMode; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	int32 GetCurrentBehaviorSlot() const { return CurrentBehaviorSlot; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	TArray<int32> GetValidBehaviorSlots(EMassBattleGalleryBehavior Behavior) const;

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	FText GetStatusText() const { return StatusText; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	FVector GetStageFocusLocation() const;

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	float GetStageFramingRadius() const;

	static float ComputePreviewDistance(float AttackRange, float DistanceFactor, float MinimumDistance, float MaximumDistance);

	UPROPERTY(BlueprintAssignable, Category = "MassBattle Gallery")
	FMassBattleGalleryStageChanged OnStageChanged;

	UPROPERTY(BlueprintAssignable, Category = "MassBattle Gallery")
	FMassBattleGalleryStatusChanged OnStatusChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void InitializeSelection();
	/**
	 * Optional command-line QA path that renders the pre-VAT assembled skeletal
	 * mesh under the gallery's normal lighting and camera without creating Mass
	 * entities.  This makes source-vs-VAT screenshots directly comparable.
	 */
	bool InitializeReferencePreview();
	void BeginUnitHereRebuild(EMassBattleGalleryAction RequestedAction);
	void DestroyCurrentMassUnits();
	/**
	 * Submits the project's existing one-shot AMassUnitInHere placement actor.
	 * This controller never creates a Mass entity itself.
	 */
	bool SubmitUnitHere(
		UMassBattleAgentConfigDataAsset* Unit,
		int32 Team,
		float HealthOverride,
		const FVector& Location,
		const FRotator& Rotation) const;
	void ResolveUnitHereEntities();
	FEntityHandle FindUnitHereEntity(
		int32 Team,
		const FVector& SlotLocation,
		const UMassBattleAgentConfigDataAsset* Unit,
		const FEntityHandle& ExcludedEntity) const;
	void FinishUnitHereRebuild();
	/** Keeps the target as a damage-reactive MassBattleFrame unit with no autonomous intent. */
	void ApplyPassiveSandbagPolicy();
	/** Pins the centered gallery's displayed Mass Entity to world X=0, Y=0. */
	void AnchorPrimaryEntityAtWorldOrigin();
	void ExecuteCurrentAction();
	void StartCombatAttack();
	void StartMoveLoop();
	void StartOtherMontage(int32 SlotIndex);
	void StartBehaviorPreview();
	void PlayCurrentBehaviorVariant();
	void AdvanceBehaviorPreview();
	UMassBattleAgentConfigDataAsset* PreparePrimaryPreviewConfig();
	void UpdateAttackAnimationSelection();
	const FAnimData* GetBehaviorAnimData(EMassBattleGalleryBehavior Behavior) const;
	void UpdateSandbagMotion(float DeltaSeconds);
	void UpdateTurntablePresentation();
	void ApplyStageMaterials();
	FVector GetDisplaySurfaceOrigin() const;
	void UpdateCameraFraming() const;
	void UpdateRuntimeStatus();
	void SaveSessionState() const;
	void TryScheduleCommandLineScreenshot();
	void CaptureCommandLineScreenshot();
	void SetStatus(const FText& NewStatus);
	bool IsEntityAlive(const FEntityHandle& Entity) const;
	static int32 ActionToOtherSlot(EMassBattleGalleryAction Action);

	UPROPERTY(Transient)
	TObjectPtr<UMassBattleUnitGallerySubsystem> CatalogSubsystem;

	UPROPERTY(Transient)
	TObjectPtr<UMassBattleAgentConfigDataAsset> PrimaryUnit;

	UPROPERTY(Transient)
	TObjectPtr<UMassBattleAgentConfigDataAsset> SecondaryUnit;

	/** Preserved while Gallery mode temporarily locks the target to PrimaryUnit. */
	UPROPERTY(Transient)
	TObjectPtr<UMassBattleAgentConfigDataAsset> LaboratorySecondaryUnit;

	/** Dedicated invisible/passive AgentConfig used only by the centered gallery. */
	UPROPERTY(Transient)
	TObjectPtr<UMassBattleAgentConfigDataAsset> GallerySandbagUnit;

	/**
	 * Runtime-only copy used by the gallery's raw VAT animation player. The copy
	 * keeps source assets untouched while forcing a deterministic single layer.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UMassBattleAgentConfigDataAsset> PrimaryPreviewConfig;

	UPROPERTY(Transient)
	TObjectPtr<UMassBattleBPTaskAgentsChaseAttack> AttackTask;

	UPROPERTY(Transient)
	TObjectPtr<ASkeletalMeshActor> ReferenceSkeletalMeshActor;

	UPROPERTY(VisibleAnywhere, Category = "Gallery Stage")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Gallery Stage")
	TObjectPtr<UStaticMeshComponent> StageDeck;

	UPROPERTY(VisibleAnywhere, Category = "Gallery Stage")
	TObjectPtr<USpotLightComponent> OverheadSpotLight;

	/** Neutral specified-cubemap skylight used as global diffuse illumination. */
	UPROPERTY(VisibleAnywhere, Category = "Gallery Stage")
	TObjectPtr<USkyLightComponent> GlobalDiffuseLight;

	UPROPERTY(VisibleAnywhere, Category = "Gallery Stage")
	TObjectPtr<URectLightComponent> WhiteFillLight;

	FEntityHandle PrimaryEntity;
	FEntityHandle SecondaryEntity;
	FVector PrimarySpawnLocation = FVector::ZeroVector;
	FVector SecondarySpawnLocation = FVector::ZeroVector;
	FVector SecondaryAnchorLocation = FVector::ZeroVector;

	float CurrentUnitDistance = 0.0f;
	float RepeatCountdown = -1.0f;
	float StatusAccumulator = 0.0f;
	float FixedStageDiagnosticAccumulator = 0.0f;
	float SandbagMotionPhase = 0.0f;
	float DisplaySurfaceHeight = 24.0f;
	int32 ResolveAttemptsRemaining = 0;
	int32 ActivePrimaryTeam = 0;
	int32 ActiveTargetTeam = 1;
	bool bAutoRepeat = true;
	bool bWaitingForUnitHere = false;
	bool bWaitingForCatalog = false;
	bool bCommandLineScreenshotScheduled = false;
	bool bBehaviorPreviewActive = false;
	bool bPendingBehaviorStart = false;
	bool bAwaitingBehaviorCompletion = false;
	bool bAttackVariantPrimed = false;
	EMassBattleGalleryViewMode ViewMode = EMassBattleGalleryViewMode::Gallery;
	EMassBattleGalleryBehavior CurrentBehavior = EMassBattleGalleryBehavior::Idle;
	EMassBattleGalleryPlaybackMode CurrentPlaybackMode = EMassBattleGalleryPlaybackMode::RepeatOne;
	int32 CurrentBehaviorSlot = 0;
	TArray<int32> CurrentBehaviorSlots;
	EMassBattleGalleryAction CurrentAction = EMassBattleGalleryAction::Idle;
	EMassBattleGalleryAction PendingAction = EMassBattleGalleryAction::Idle;
	EMassBattleGalleryAction LastSelectedAction = EMassBattleGalleryAction::Idle;
	FText StatusText;
};
