#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "MassBattleUnitGallerySettings.generated.h"

class UMassBattleAgentConfigDataAsset;
class UMassBattleUnitGalleryWidget;
class AActor;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "MassBattle 单位图鉴"))
class MASSBATTLEUNITGALLERY_API UMassBattleUnitGallerySettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UMassBattleUnitGallerySettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	UPROPERTY(Config, EditAnywhere, Category = "Catalog", meta = (DisplayName = "单位搜索根目录"))
	TArray<FString> UnitSearchRoots;

	UPROPERTY(Config, EditAnywhere, Category = "Catalog", meta = (DisplayName = "显示不可渲染/内部测试单位"))
	bool bIncludeNonRenderableUnits = true;

	/** Authoring copies under Articulated folders are implementation inputs, not separate gallery units. */
	UPROPERTY(Config, EditAnywhere, Category = "Catalog", meta = (DisplayName = "显示炮塔制作中间单位"))
	bool bIncludeAuthoringIntermediateUnits = false;

	UPROPERTY(Config, EditAnywhere, Category = "Defaults", meta = (DisplayName = "默认主单位"))
	TSoftObjectPtr<UMassBattleAgentConfigDataAsset> DefaultPrimaryUnit;

	UPROPERTY(Config, EditAnywhere, Category = "Defaults", meta = (DisplayName = "默认目标单位"))
	TSoftObjectPtr<UMassBattleAgentConfigDataAsset> DefaultSecondaryUnit;

	/** Gallery-only passive target authored through the MassBattle unit workflow. */
	UPROPERTY(Config, EditAnywhere, Category = "Defaults", meta = (DisplayName = "图鉴专用隐形沙袋单位"))
	TSoftObjectPtr<UMassBattleAgentConfigDataAsset> GallerySandbagUnit;

	/** Editable UMG front end. Falls back to the native widget if the asset is unavailable. */
	UPROPERTY(Config, EditAnywhere, Category = "Defaults", meta = (DisplayName = "图鉴 UMG 界面"))
	TSoftClassPtr<UMassBattleUnitGalleryWidget> GalleryWidgetClass;

	/** Project-side MassBattle Batch FX renderers required by unit SpawnFx entries. */
	UPROPERTY(Config, EditAnywhere, Category = "Defaults", meta = (DisplayName = "批处理特效 Renderer"))
	TArray<TSoftClassPtr<AActor>> BatchFxRendererClasses;

	UPROPERTY(Config, EditAnywhere, Category = "Stage", meta = (ClampMin = "0.05", ClampMax = "0.98", DisplayName = "射程距离比例"))
	float RangeDistanceFactor = 0.82f;

	UPROPERTY(Config, EditAnywhere, Category = "Stage", meta = (ClampMin = "1.0", DisplayName = "最小单位间距"))
	float MinimumUnitDistance = 120.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Stage", meta = (ClampMin = "100.0", DisplayName = "最大单位间距"))
	float MaximumUnitDistance = 12000.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Stage", meta = (ClampMin = "0.0", DisplayName = "重复测试间隔"))
	float RepeatDelay = 1.0f;

	/** Centered gallery only: the target stays a real Mass entity but is not rendered. */
	UPROPERTY(Config, EditAnywhere, Category = "Stage", meta = (DisplayName = "图鉴模式隐藏沙袋"))
	bool bHideGallerySandbag = true;

	/** Sweep the hidden target around the displayed unit's forward direction. */
	UPROPERTY(Config, EditAnywhere, Category = "Stage", meta = (DisplayName = "图鉴沙袋启用水平扇扫"))
	bool bEnableGallerySandbagYawSweep = true;

	UPROPERTY(Config, EditAnywhere, Category = "Stage", meta = (ClampMin = "1.0", ClampMax = "60.0", DisplayName = "沙袋水平扇扫周期（秒）"))
	float GallerySandbagYawSweepPeriod = 9.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Stage", meta = (ClampMin = "0.0", ClampMax = "90.0", DisplayName = "沙袋水平扇扫半角（度）"))
	float GallerySandbagYawAmplitudeDegrees = 30.0f;

	/** MassUnitInHere 使用的主单位队伍。 */
	UPROPERTY(Config, EditAnywhere, Category = "MassBattleFrame", meta = (ClampMin = "0", ClampMax = "9", DisplayName = "主单位队伍"))
	int32 PrimaryTeam = 8;

	/** Used only while previewing Attack/Hit; all ordinary gallery states keep both entities on PrimaryTeam. */
	UPROPERTY(Config, EditAnywhere, AdvancedDisplay, Category = "MassBattleFrame", meta = (ClampMin = "0", ClampMax = "9", DisplayName = "攻击/受击测试目标队伍"))
	int32 TargetTeam = 9;

	/** 通过 MassUnitInHere::HealthOverride 写入目标实体。 */
	UPROPERTY(Config, EditAnywhere, Category = "MassBattleFrame", meta = (ClampMin = "1.0", DisplayName = "沙袋生命值"))
	float TrainingTargetHealth = 100000.0f;

	/** 等待 MassUnitInHere 生成结果进入 MassBattleFrame 空间索引的最大轮询次数。 */
	UPROPERTY(Config, EditAnywhere, Category = "MassBattleFrame", meta = (ClampMin = "1", ClampMax = "600", DisplayName = "UnitHere 定位重试次数"))
	int32 UnitHereResolveAttempts = 120;

	UPROPERTY(Config, EditAnywhere, Category = "Bootstrap", meta = (DisplayName = "图鉴关卡名称"))
	FName GalleryMapName = TEXT("L_MassBattleUnitGallery");
};
