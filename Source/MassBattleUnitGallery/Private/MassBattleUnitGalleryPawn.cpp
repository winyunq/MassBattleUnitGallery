#include "MassBattleUnitGalleryPawn.h"

#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "MassBattleUnitGalleryStage.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"

namespace
{
	const TCHAR* GalleryViewSection = TEXT("MassBattleUnitGallery.View");
	constexpr float DefaultZoomScale = 1.0f;
	constexpr float InteractiveMinZoomScale = 0.18f;
	constexpr float InteractiveMaxZoomScale = 5.0f;
	constexpr float RestoredMinZoomScale = 0.5f;
	constexpr float RestoredMaxZoomScale = 2.0f;
}

AMassBattleUnitGalleryPawn::AMassBattleUnitGalleryPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	SetRootComponent(Pivot);

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(Pivot);
	SpringArm->bDoCollisionTest = false;
	SpringArm->bEnableCameraLag = true;
	SpringArm->CameraLagSpeed = 12.0f;
	SpringArm->TargetArmLength = TargetArmLength;
	SpringArm->SetRelativeRotation(FRotator(OrbitPitch, OrbitYaw, 0.0f));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
	Camera->bUsePawnControlRotation = false;

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;
}

void AMassBattleUnitGalleryPawn::BeginPlay()
{
	Super::BeginPlay();
	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		PlayerController->bShowMouseCursor = true;
		PlayerController->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false));
	}
	ResetView();
	LoadViewState();
}

void AMassBattleUnitGalleryPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SaveViewState();
	Super::EndPlay(EndPlayReason);
}

void AMassBattleUnitGalleryPawn::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	PollMouseInput();
	ApplyCameraState(DeltaSeconds);
}

void AMassBattleUnitGalleryPawn::FrameStage(const FVector& FocusLocation, const float FramingRadius)
{
	TargetFocus = FocusLocation;
	// FramingRadius is presentation data computed from the showcased unit. Keep
	// it independent of Attack.Range, but do not impose a 1024 uu floor: that
	// made deliberately small strategic units (for example 32 uu aircraft)
	// occupy only a few pixels in the gallery.
	BaseArmLength = FMath::Clamp(FramingRadius * 2.4f, 64.0f, 30000.0f);
	TargetArmLength = FMath::Clamp(BaseArmLength * ZoomScale, 24.0f, 40000.0f);
}

void AMassBattleUnitGalleryPawn::SetGalleryStage(AMassBattleUnitGalleryStage* InStage)
{
	GalleryStage = InStage;
}

void AMassBattleUnitGalleryPawn::AddOrbitInput(const float YawDelta, const float PitchDelta)
{
	OrbitYaw = FMath::UnwindDegrees(OrbitYaw + YawDelta);
	OrbitPitch = FMath::Clamp(OrbitPitch + PitchDelta, -82.0f, -5.0f);
}

void AMassBattleUnitGalleryPawn::AddZoomInput(const float ZoomSteps)
{
	ZoomScale = FMath::Clamp(
		ZoomScale * FMath::Pow(0.82f, ZoomSteps),
		InteractiveMinZoomScale,
		InteractiveMaxZoomScale);
	TargetArmLength = FMath::Clamp(BaseArmLength * ZoomScale, 24.0f, 40000.0f);
}

void AMassBattleUnitGalleryPawn::ResetView()
{
	OrbitYaw = -90.0f;
	OrbitPitch = -25.0f;
	ResetZoom();
	TargetArmLength = BaseArmLength;
}

void AMassBattleUnitGalleryPawn::ResetZoom()
{
	ZoomScale = DefaultZoomScale;
	TargetArmLength = BaseArmLength;
}

void AMassBattleUnitGalleryPawn::PollMouseInput()
{
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController)
	{
		return;
	}

	// Product-gallery interaction: the showcased Mass entity and platform remain
	// fixed. Mouse motion changes the camera's spherical coordinates directly;
	// no mouse button chord is required.
	float MouseX = 0.0f;
	float MouseY = 0.0f;
	PlayerController->GetInputMouseDelta(MouseX, MouseY);
	AddOrbitInput(MouseX * 0.28f, MouseY * 0.22f);

	if (PlayerController->WasInputKeyJustPressed(EKeys::MouseScrollUp))
	{
		AddZoomInput(1.0f);
	}
	if (PlayerController->WasInputKeyJustPressed(EKeys::MouseScrollDown))
	{
		AddZoomInput(-1.0f);
	}

	const float KeyOrbitSpeed = 1.5f;
	if (PlayerController->IsInputKeyDown(EKeys::Left))
	{
		AddOrbitInput(-KeyOrbitSpeed, 0.0f);
	}
	if (PlayerController->IsInputKeyDown(EKeys::Right))
	{
		AddOrbitInput(KeyOrbitSpeed, 0.0f);
	}
	if (PlayerController->IsInputKeyDown(EKeys::Up))
	{
		AddOrbitInput(0.0f, -KeyOrbitSpeed);
	}
	if (PlayerController->IsInputKeyDown(EKeys::Down))
	{
		AddOrbitInput(0.0f, KeyOrbitSpeed);
	}
	if (PlayerController->WasInputKeyJustPressed(EKeys::Home))
	{
		ResetView();
	}
}

void AMassBattleUnitGalleryPawn::ApplyCameraState(const float DeltaSeconds)
{
	SetActorLocation(FMath::VInterpTo(GetActorLocation(), TargetFocus, DeltaSeconds, 8.0f));
	SpringArm->TargetArmLength = FMath::FInterpTo(SpringArm->TargetArmLength, TargetArmLength, DeltaSeconds, 10.0f);
	const FRotator DesiredRotation(OrbitPitch, OrbitYaw, 0.0f);
	SpringArm->SetRelativeRotation(FMath::RInterpTo(SpringArm->GetRelativeRotation(), DesiredRotation, DeltaSeconds, 14.0f));
}

void AMassBattleUnitGalleryPawn::LoadViewState()
{
	if (!GConfig)
	{
		return;
	}
	GConfig->GetFloat(GalleryViewSection, TEXT("OrbitPitch"), OrbitPitch, GGameUserSettingsIni);
	GConfig->GetFloat(GalleryViewSection, TEXT("OrbitYaw"), OrbitYaw, GGameUserSettingsIni);
	GConfig->GetFloat(GalleryViewSection, TEXT("ZoomScale"), ZoomScale, GGameUserSettingsIni);
	ZoomScale = FMath::IsFinite(ZoomScale)
		? FMath::Clamp(ZoomScale, RestoredMinZoomScale, RestoredMaxZoomScale)
		: DefaultZoomScale;
	// Deterministic command-line framing is useful for automated unit/VAT QA and
	// deliberately overrides only the transient view used by this process.
	bHasCommandLineViewOverride = FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryZoom="), ZoomScale);
	bHasCommandLineViewOverride = FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryYaw="), OrbitYaw)
		|| bHasCommandLineViewOverride;
	bHasCommandLineViewOverride = FParse::Value(FCommandLine::Get(), TEXT("MassBattleGalleryPitch="), OrbitPitch)
		|| bHasCommandLineViewOverride;
	OrbitYaw = FMath::IsFinite(OrbitYaw) ? OrbitYaw : -90.0f;
	OrbitPitch = FMath::IsFinite(OrbitPitch) ? OrbitPitch : -25.0f;
	ZoomScale = FMath::IsFinite(ZoomScale) ? ZoomScale : DefaultZoomScale;
	OrbitYaw = FMath::UnwindDegrees(OrbitYaw);
	OrbitPitch = FMath::Clamp(OrbitPitch, -82.0f, -5.0f);
	ZoomScale = FMath::Clamp(ZoomScale, InteractiveMinZoomScale, InteractiveMaxZoomScale);
	TargetArmLength = FMath::Clamp(BaseArmLength * ZoomScale, 24.0f, 40000.0f);
}

void AMassBattleUnitGalleryPawn::SaveViewState() const
{
	if (!GConfig
		|| bHasCommandLineViewOverride
		|| FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryNoSave")))
	{
		return;
	}
	GConfig->SetFloat(GalleryViewSection, TEXT("OrbitPitch"), OrbitPitch, GGameUserSettingsIni);
	GConfig->SetFloat(GalleryViewSection, TEXT("OrbitYaw"), OrbitYaw, GGameUserSettingsIni);
	GConfig->SetFloat(
		GalleryViewSection,
		TEXT("ZoomScale"),
		FMath::Clamp(ZoomScale, RestoredMinZoomScale, RestoredMaxZoomScale),
		GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}
