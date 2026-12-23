#pragma once

#include "CoreMinimal.h"
#include "Components/Button.h"
#include "Blueprint/UserWidget.h"
#include "MassBattleUnitGalleryTypes.h"
#include "MassBattleUnitGalleryWidget.generated.h"

class AMassBattleUnitGalleryStage;
class UComboBoxString;
class UEditableTextBox;
class UScrollBox;
class UTextBlock;
class UVerticalBox;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMassBattleGalleryUnitButtonClicked, int32, CatalogIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMassBattleGalleryBehaviorCommandClicked, int32, EncodedCommand);

enum class EMassBattleGalleryBrowserMode : uint8
{
	PrimaryUnit,
	SecondaryUnit
};

UCLASS()
class MASSBATTLEUNITGALLERY_API UMassBattleGalleryBehaviorButton : public UButton
{
	GENERATED_BODY()

public:
	void InitializeForCommand(int32 InEncodedCommand);

	UPROPERTY(BlueprintAssignable)
	FMassBattleGalleryBehaviorCommandClicked OnBehaviorCommandClicked;

private:
	UFUNCTION()
	void HandleClicked();

	int32 EncodedCommand = INDEX_NONE;
};

UCLASS()
class MASSBATTLEUNITGALLERY_API UMassBattleGalleryUnitButton : public UButton
{
	GENERATED_BODY()

public:
	void InitializeForCatalogIndex(int32 InCatalogIndex);

	UPROPERTY(BlueprintAssignable)
	FMassBattleGalleryUnitButtonClicked OnUnitButtonClicked;

private:
	UFUNCTION()
	void HandleClicked();

	int32 CatalogIndex = INDEX_NONE;
};

UCLASS(BlueprintType, Blueprintable)
class MASSBATTLEUNITGALLERY_API UMassBattleUnitGalleryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SetStage(AMassBattleUnitGalleryStage* InStage);


	const TArray<TPair<FName, FText>>& GetFactionDirectoryOptions() const;

	TArray<TPair<FName, FText>> GetTechnologyCategoryOptions() const;

	void AddDirectoryButton(UScrollBox* Parent, const int32 CatalogIndex, const FText& Label, const bool bSelected);

	void RebuildTechnologyDirectory();
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void BuildInterface();
	void ResolveWidgetBindings();
	void RebuildCatalogList();
	void RefreshCatalogSelection();
	void RefreshDirectoryFilterOptions(const TArray<FMassBattleGalleryUnitEntry>& Catalog);
	void RebuildBehaviorList();
	void RefreshDetails();
	void BindStage();
	void UnbindStage();
	void EnsureReturnButton();
	UTextBlock* AddText(UVerticalBox* Parent, const FText& Text, int32 FontSize, const FLinearColor& Color, bool bWrap = false);
	UButton* AddActionButton(UVerticalBox* Parent, const FText& Label, FName WidgetName = NAME_None);
	UMassBattleGalleryBehaviorButton* AddBehaviorButton(UVerticalBox* Parent, const FText& Label, int32 EncodedCommand, bool bSelected = false);
	void SetBrowserMode(EMassBattleGalleryBrowserMode NewMode);

	UFUNCTION()
	void HandleUnitChosen(int32 CatalogIndex);

	UFUNCTION()
	void HandleSearchChanged(const FText& Text);

	UFUNCTION()
	void HandleDirectoryChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UFUNCTION()
	void HandleBehaviorCommand(int32 EncodedCommand);

	UFUNCTION()
	void HandleStageChanged();

	UFUNCTION()
	void HandleStatusChanged(const FText& Status);

	UFUNCTION()
	void SelectPrimaryMode();

	UFUNCTION()
	void SelectSecondaryMode();

	UFUNCTION()
	void SelectGalleryView();

	UFUNCTION()
	void SelectLaboratoryView();

	UFUNCTION()
	void RefreshProjectCatalog();

	UFUNCTION()
	void ResetStage();

	UFUNCTION()
	void SwapUnits();

	UFUNCTION()
	void ReturnToMainPage();

	UPROPERTY(Transient)
	TObjectPtr<AMassBattleUnitGalleryStage> Stage;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> SearchBox;

	UPROPERTY(Transient)
	TObjectPtr<UComboBoxString> DirectoryFilter;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> UnitScroll;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SelectionModeText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> UnitTitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> UnitStatsText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> BehaviorList;

	UPROPERTY(Transient)
	TObjectPtr<UButton> GalleryViewButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> LaboratoryViewButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> PrimaryModeButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> SecondaryModeButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> RefreshCatalogButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ResetButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> SwapButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ReturnButton;

	// A displayed family can represent several filtered catalog entries.
	TMap<int32, TWeakObjectPtr<UMassBattleGalleryUnitButton>> CatalogRows;
	TOptional<int32> DisplayedCatalogIndex;
	FString SearchString;
	FString DirectoryFilterString;
	FName SelectedFactionId = NAME_None;
	FName SelectedTechnologyId = NAME_None;
	bool bRefreshingDirectoryOptions = false;
	bool bDirectoryButtonsInitialized = false;
	EMassBattleGalleryBrowserMode BrowserMode = EMassBattleGalleryBrowserMode::PrimaryUnit;
};
