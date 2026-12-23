#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "MassBattleUnitGalleryTypes.h"
#include "MassBattleUnitGallerySubsystem.generated.h"

UCLASS()
class MASSBATTLEUNITGALLERY_API UMassBattleUnitGallerySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * @brief 完成资源扫描和排序后，统一建立路径、同类、单位行和科技线索引。 @ProductDocument
	 * @param bForce 重新扫描项目资源。目录已就绪时，普通搜索和切换单位无需强制扫描。
	**/
	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void RefreshCatalog(const bool bForce = false);

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	const TArray<FMassBattleGalleryUnitEntry>& GetCatalog() const { return Catalog; }

	/**
	 * @brief 在本次目录快照中按资源路径定位单位。 @ProductDocument
	 * @param ObjectPath 单位配置的完整对象路径。
	 * @return 当前目录下标。路径未收录时返回 INDEX_NONE。重新扫描后应按路径重新查询。
	**/
	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	int32 FindUnitIndexByPath(const FString& ObjectPath) const;

	/** Resolves a hidden authoring AgentConfig to its canonical catalog unit. */
	FString ResolveCatalogObjectPath(const FString& ObjectPath) const;

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	bool IsCatalogReady() const { return bCatalogInitialized; }

	const TArray<int32>* FindFamily(const FString& Family) const { return FamilyMembers.Find(Family); }
	int32 GetLargestFamilySize() const { return LargestFamilySize; }
	uint32 GetCatalogRevision() const { return CatalogRevision; }

private:
	UPROPERTY(Transient)
	TArray<FMassBattleGalleryUnitEntry> Catalog;

	TMap<FString, FString> CatalogPathAliases;

	TMap<FName, int32> CatalogIndexByPath;
	TMap<FString, TArray<int32>> FamilyMembers;
	int32 LargestFamilySize = 0;
	uint32 CatalogRevision = 0;
	bool bCatalogInitialized = false;
};
