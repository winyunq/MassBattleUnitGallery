#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MassAPIStructs.h"
#include "MassBattleUnitGalleryTypes.h"
#include "MassBattleUnitGalleryStage.generated.h"

class ASkeletalMeshActor;
class AMassBattleUnitGalleryPawn;
class UMassBattleAgentConfigDataAsset;
class UMassBattleBPTaskAgentsChaseAttack;
class UMassBattleUnitGallerySubsystem;
class URectLightComponent;
class USceneComponent;
class USkyLightComponent;
class USpotLightComponent;
class UStaticMeshComponent;
struct FAnimData;

// Thin MassBattleFrame gallery controller. It owns exactly two preview
// entities (the shown unit and its optional target) through MassBattleFrame's
// existing spawn API; every action is executed by MassBattleFrame.
UCLASS(BlueprintType, Blueprintable)
class MASSBATTLEUNITGALLERY_API AMassBattleUnitGalleryStage : public AActor
{
	GENERATED_BODY()

public:
	AMassBattleUnitGalleryStage();

	virtual void Tick(float DeltaSeconds) override;

	/** @brief 记录目录选择。每个逻辑帧只解析最后选中的资源。 @ProductDocument */
	void QueueCatalogUnit(const TSoftObjectPtr<UMassBattleAgentConfigDataAsset>& Unit, bool bSecondary);
	int32 GetSelectedCatalogIndex(bool bSecondary) const;
	void SetGalleryPawn(AMassBattleUnitGalleryPawn* InPawn);


	/**
	 * @brief 记录选中单位，下一次场景更新只处理最后一次选择。 @ProductDocument
	 * @param NewUnit 展示用的单位配置。空引用不改变当前选择。
	**/
	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SetPrimaryUnit(UMassBattleAgentConfigDataAsset* NewUnit);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SetSecondaryUnit(UMassBattleAgentConfigDataAsset* NewUnit);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SwapUnits();

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SetViewMode(EMassBattleGalleryViewMode NewViewMode);

	/**
	 * @brief 按动作类别随机循环，或重复播放指定的一段动画。 @ProductDocument
	 * @param Behavior 当前单位的动作类别。
	 * @param PlaybackMode 类别按钮选择随机模式，编号按钮选择固定模式。
	 * @param SlotIndex 该类动画中从零开始的下标。随机模式忽略该值。
	**/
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

	/**
	 * @brief 按配置顺序读取当前单位可播放的动画下标。
	 * @param Behavior 待查询的动作类别。
	 * @return 从零开始的下标数组。没有可播放动画时返回空数组。
	**/
	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	TArray<int32> GetValidBehaviorSlots(EMassBattleGalleryBehavior Behavior) const;

	/** Native attacks and mobile controllers can both preview without a VAT slot. */
	bool SupportsCombatPreview() const;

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
	friend class FGallerySwitchCommand;
	/** @brief 在 Mass 处理绑定队列前提交最后一次选择。模型的回收和创建使用同一条逻辑时间线。 */
	UFUNCTION()
	void HandleMassBattleTick(float DeltaTime, int32 TickNumber);
	void ApplyQueuedSelection();
	/** @brief 同一单位切换普通动画时保留原实体和沙袋。 */
	bool TryPlayOnCurrentPair();
	void InitializeSelection();
	/**
	 * Optional command-line QA path that renders the pre-VAT assembled skeletal
	 * mesh under the gallery's normal lighting and camera without creating Mass
	 * entities.  This makes source-vs-VAT screenshots directly comparable.
	 */
	bool InitializeReferencePreview();
	/** Coalesces rapid UI selections so only the final two preview entities are ever spawned. */
	void RequestPreviewRebuild(EMassBattleGalleryAction RequestedAction);
	void RebuildPreviewEntities(EMassBattleGalleryAction RequestedAction);
	/**
	 * @brief 取消尚未执行的绑定，把当前场景的模型交给 Mass 回收，再由 Mass 移除旧实体。
	**/
	void DestroyCurrentMassUnits();
	FEntityHandle SpawnPreviewEntity(
		UMassBattleAgentConfigDataAsset* Unit,
		int32 Team,
		float HealthOverride,
		const FVector& Location,
		const FRotator& Rotation,
		bool bPrimary);
	void FinishPreviewRebuild();
	/** Keeps the target as a damage-reactive MassBattleFrame unit with no autonomous intent. */
	void ApplyPassiveSandbagPolicy();
	/** Pins the centered gallery's displayed Mass Entity to world X=0, Y=0. */
	void AnchorPrimaryEntityAtWorldOrigin();
	void StartCombatAttack();
	void StartBehaviorPreview();
	void PlayCurrentBehaviorVariant();
	void AdvanceBehaviorPreview();
	const FAnimData* GetBehaviorAnimData(EMassBattleGalleryBehavior Behavior) const;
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

	/** Preserved while Gallery mode uses a dedicated target. */
	UPROPERTY(Transient)
	TObjectPtr<UMassBattleAgentConfigDataAsset> LaboratorySecondaryUnit;

	/** Dedicated passive AgentConfig used only by the centered gallery. */
	UPROPERTY(Transient)
	TObjectPtr<UMassBattleAgentConfigDataAsset> GallerySandbagUnit;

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

	TWeakObjectPtr<AMassBattleUnitGalleryPawn> GalleryPawn;
	TSoftObjectPtr<UMassBattleAgentConfigDataAsset> QueuedPrimary;
	TSoftObjectPtr<UMassBattleAgentConfigDataAsset> QueuedSecondary;
	FEntityHandle PrimaryEntity;
	FEntityHandle SecondaryEntity;
	FVector PrimarySpawnLocation = FVector::ZeroVector;
	FVector SecondarySpawnLocation = FVector::ZeroVector;

	float CurrentUnitDistance = 0.0f;
	float RepeatCountdown = -1.0f;
	float StatusAccumulator = 0.0f;
	int32 LastDiagnosticShot = 0;
	float FixedStageDiagnosticAccumulator = 0.0f;
	float DisplaySurfaceHeight = 24.0f;
	int32 ActivePrimaryTeam = 0;
	int32 ActiveTargetTeam = 1;
	bool bAutoRepeat = true;
	enum class EPreviewChange : uint8 { None, Playback, Pair };
	EPreviewChange PendingChange = EPreviewChange::None;
	bool bWaitingForCatalog = false;
	bool bCommandLineScreenshotScheduled = false;
	bool bBehaviorPreviewActive = false;
	bool bPendingBehaviorStart = false;
	bool bAwaitingBehaviorCompletion = false;
	EMassBattleGalleryViewMode ViewMode = EMassBattleGalleryViewMode::Gallery;
	EMassBattleGalleryBehavior CurrentBehavior = EMassBattleGalleryBehavior::Idle;
	EMassBattleGalleryPlaybackMode CurrentPlaybackMode = EMassBattleGalleryPlaybackMode::RepeatOne;
	int32 CurrentBehaviorSlot = 0;
	TArray<int32> CurrentBehaviorSlots;
	EMassBattleGalleryAction CurrentAction = EMassBattleGalleryAction::Idle;
	EMassBattleGalleryAction LastSelectedAction = EMassBattleGalleryAction::Idle;
	FText StatusText;
};
