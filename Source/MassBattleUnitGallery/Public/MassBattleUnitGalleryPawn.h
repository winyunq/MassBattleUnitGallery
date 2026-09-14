#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "MassBattleUnitGalleryPawn.generated.h"

class UCameraComponent;
class USceneComponent;
class USpringArmComponent;
class AMassBattleUnitGalleryStage;

UCLASS(BlueprintType, Blueprintable)
class MASSBATTLEUNITGALLERY_API AMassBattleUnitGalleryPawn : public APawn
{
	GENERATED_BODY()

public:
	AMassBattleUnitGalleryPawn();

	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery|Camera")
	void FrameStage(const FVector& FocusLocation, float FramingRadius);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery|Camera")
	void SetGalleryStage(AMassBattleUnitGalleryStage* InStage);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery|Camera")
	void AddOrbitInput(float YawDelta, float PitchDelta);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery|Camera")
	void AddZoomInput(float ZoomSteps);

	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery|Camera")
	void ResetView();

	/** Fits the newly selected unit while preserving the user's orbit angle. */
	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery|Camera")
	void ResetZoom();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void PollMouseInput();
	void ApplyCameraState(float DeltaSeconds);
	void LoadViewState();
	void SaveViewState() const;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USceneComponent> Pivot;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(Transient)
	TObjectPtr<AMassBattleUnitGalleryStage> GalleryStage;

	FVector TargetFocus = FVector::ZeroVector;
	float TargetArmLength = 1024.0f;
	float BaseArmLength = 1024.0f;
	float OrbitYaw = -90.0f;
	float OrbitPitch = -25.0f;
	float ZoomScale = 1.0f;
	bool bHasCommandLineViewOverride = false;
};
