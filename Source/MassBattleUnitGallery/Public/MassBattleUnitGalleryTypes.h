#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "MassBattleUnitGalleryTypes.generated.h"

class UMassBattleAgentConfigDataAsset;

UENUM(BlueprintType)
enum class EMassBattleGalleryViewMode : uint8
{
	Gallery UMETA(DisplayName = "图鉴系统"),
	Laboratory UMETA(DisplayName = "双单位实验室")
};

/** The eight authored animation groups exposed by MassBattleFrame::FAnimsData. */
UENUM(BlueprintType)
enum class EMassBattleGalleryBehavior : uint8
{
	Idle UMETA(DisplayName = "待机"),
	Move UMETA(DisplayName = "移动"),
	Fall UMETA(DisplayName = "坠落"),
	Appear UMETA(DisplayName = "出现"),
	Attack UMETA(DisplayName = "攻击"),
	Hit UMETA(DisplayName = "受击"),
	Death UMETA(DisplayName = "死亡"),
	Other UMETA(DisplayName = "附加")
};

UENUM(BlueprintType)
enum class EMassBattleGalleryPlaybackMode : uint8
{
	RepeatOne UMETA(DisplayName = "重复单个"),
	Sequential UMETA(DisplayName = "顺序循环"),
	Random UMETA(DisplayName = "随机循环")
};

UENUM(BlueprintType)
enum class EMassBattleGalleryAction : uint8
{
	Idle UMETA(DisplayName = "待机"),
	MoveLoop UMETA(DisplayName = "移动往返"),
	CombatAttack UMETA(DisplayName = "攻击"),
	Other0 UMETA(DisplayName = "附加动作 1"),
	Other1 UMETA(DisplayName = "附加动作 2"),
	Other2 UMETA(DisplayName = "附加动作 3"),
	Other3 UMETA(DisplayName = "附加动作 4"),
	Other4 UMETA(DisplayName = "附加动作 5")
};

USTRUCT(BlueprintType)
struct MASSBATTLEUNITGALLERY_API FMassBattleGalleryUnitEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	FString ObjectPath;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	FString GroupPath;
	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	FName FactionId;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	FText FactionName;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	FName TechnologyId;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	FText TechnologyName;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	FName FamilyId;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	TSoftObjectPtr<UMassBattleAgentConfigDataAsset> Unit;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	float AttackRange = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	float MoveSpeed = 0.0f;

	// Assigned after sorting, valid until the next catalog scan.
	FString FamilyName;
	FString ModelName;
	FString SearchText;
	FText RowLabel;
	FText LineLabel;
	int32 RowSlot = INDEX_NONE;
	int32 LineSlot = INDEX_NONE;
	bool bGenericCategory = false;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	bool bRenderable = false;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	bool bCanAttack = false;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	bool bCanMove = false;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	bool bInternalTestAsset = false;

	UPROPERTY(BlueprintReadOnly, Category = "MassBattle Gallery")
	int32 AdditionalActionCount = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMassBattleGalleryStageChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMassBattleGalleryStatusChanged, const FText&, Status);

MASSBATTLEUNITGALLERY_API FText GetMassBattleGalleryActionText(EMassBattleGalleryAction Action);
MASSBATTLEUNITGALLERY_API FText GetMassBattleGalleryViewModeText(EMassBattleGalleryViewMode ViewMode);
MASSBATTLEUNITGALLERY_API FText GetMassBattleGalleryBehaviorText(EMassBattleGalleryBehavior Behavior);
MASSBATTLEUNITGALLERY_API FText GetMassBattleGalleryPlaybackModeText(EMassBattleGalleryPlaybackMode PlaybackMode);
/** Uses the existing RTS unit protocol for player-facing names, with authored asset data as a fallback. */
MASSBATTLEUNITGALLERY_API FText GetMassBattleGalleryUnitDisplayName(const UMassBattleAgentConfigDataAsset* Unit);

USTRUCT(BlueprintType)
struct MASSBATTLEUNITGALLERY_API FMassBattleGalleryTaxonomyRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MassBattle Gallery")
	FSoftObjectPath UnitPath;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MassBattle Gallery")
	FName FactionId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MassBattle Gallery")
	FText FactionName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MassBattle Gallery")
	FName TechnologyId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MassBattle Gallery")
	FText TechnologyName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MassBattle Gallery")
	FName FamilyId;
};
