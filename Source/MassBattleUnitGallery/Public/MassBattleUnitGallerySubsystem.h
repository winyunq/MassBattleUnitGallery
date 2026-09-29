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

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
		void RefreshCatalog(const bool bForce = false);

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	const TArray<FMassBattleGalleryUnitEntry>& GetCatalog() const { return Catalog; }

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	int32 FindUnitIndexByPath(const FString& ObjectPath) const;

	/** Resolves a hidden authoring AgentConfig to its canonical catalog unit. */
	FString ResolveCatalogObjectPath(const FString& ObjectPath) const;

	UFUNCTION(BlueprintPure, Category = "MassBattle Gallery")
	bool IsCatalogReady() const { return bCatalogInitialized; }

private:
	UPROPERTY(Transient)
	TArray<FMassBattleGalleryUnitEntry> Catalog;

	TMap<FString, FString> CatalogPathAliases;

	bool bCatalogInitialized = false;
};
