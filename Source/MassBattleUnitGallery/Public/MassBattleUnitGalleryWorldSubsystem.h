#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MassBattleUnitGalleryWorldSubsystem.generated.h"

class AMassBattleUnitGalleryPawn;
class AMassBattleUnitGalleryStage;
class UMassBattleUnitGalleryWidget;
class AActor;

UCLASS()
class MASSBATTLEUNITGALLERY_API UMassBattleUnitGalleryWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	friend class FGallerySwitchCommand;
	bool IsGalleryWorld(const UWorld& World) const;
	void InitializeGallery();
	void InitializeBatchFxRenderers(UWorld& World);

	UPROPERTY(Transient, BlueprintReadOnly, Category = "MassBattle Gallery", meta = (AllowPrivateAccess = "true"))
		TObjectPtr<AMassBattleUnitGalleryStage> Stage;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "MassBattle Gallery", meta = (AllowPrivateAccess = "true"))
		TObjectPtr<AMassBattleUnitGalleryPawn> GalleryPawn;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "MassBattle Gallery", meta = (AllowPrivateAccess = "true"))
		TObjectPtr<UMassBattleUnitGalleryWidget> GalleryWidget;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> SpawnedBatchFxRenderers;
};
