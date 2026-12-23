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
class UHorizontalBox;
class UMassBattleAgentConfigDataAsset;
class UMassBattleGalleryDirectoryAction;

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
	/**
	 * @brief 将目录项绑定到现有按钮，更新文字和选中状态，保留原点击事件。 @ProductDocument
	 * @param InCatalogIndex 该行当前代表的目录下标或筛选命令。
	 * @param Label 行标题。
	 * @param bSelected 选中时使用高亮色。
	**/
	void ShowEntry(int32 InCatalogIndex, const FText& Label, bool bSelected);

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
	/**
	 * @brief 连接图鉴与当前场景。更换场景时解除旧场景的事件绑定。 @ProductDocument
	 * @param InStage 当前展示场景。传入空指针可解除绑定。
	**/
	UFUNCTION(BlueprintCallable, Category = "MassBattle Gallery")
	void SetStage(AMassBattleUnitGalleryStage* InStage);


	const TArray<TPair<FName, FText>>& GetFactionDirectoryOptions() const;

	TArray<TPair<FName, FText>> GetTechnologyCategoryOptions() const;

	UMassBattleGalleryUnitButton* AddDirectoryButton(UScrollBox* Parent, const int32 CatalogIndex, const FText& Label, const bool bSelected);

	void RebuildTechnologyDirectory();
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	friend class UMassBattleGalleryDirectoryAction;
	void BindDirectoryButton(UScrollBox* Parent, int32 SlotIndex, int32 Command, const FText& Label, bool bSelected);
	/**
	 * @brief 按单位行、科技线和最大同类分组预留按钮。只有目录容量增长时才增加控件。
	**/
	void PrepareCatalogButtons(const TArray<FMassBattleGalleryUnitEntry>& Catalog, int32 LargestFamilySize);
	void BuildInterface();
	void ResolveWidgetBindings();
	/**
	 * @brief 对稳定的行应用筛选条件。同类单位共用一个位置，优先使用所选阵营的配置。
	**/
	void ApplyCatalogFilters();
	/**
	 * @brief 更新前后两行的高亮，只在选中单位所在的分组内查找同类和外观。
	**/
	void RefreshCatalogSelection();
	void RefreshDirectoryFilterOptions(const TArray<FMassBattleGalleryUnitEntry>& Catalog);
	/**
	 * @brief 首次创建动作按钮。换单位时依次读取有效动画下标，只显示有动画的编号。
	**/
	void RefreshBehaviorButtons();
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

	/**
	 * @brief 区分目录变更、单位变更和动作变更，动作通知只更新动作面板。
	**/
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

	// The widget tree owns every button. Each command object adapts one designer
	// UButton (whose OnClicked has no payload) to a fixed directory choice.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMassBattleGalleryDirectoryAction>> DirectoryActions;

	struct FBehaviorRow
	{
		TWeakObjectPtr<UMassBattleGalleryBehaviorButton> Header;
		TWeakObjectPtr<UHorizontalBox> Details;
		bool bHasAnimations = false;
		bool bExpanded = false;
		int32 SelectedIndex = INDEX_NONE;
		TArray<TWeakObjectPtr<UMassBattleGalleryBehaviorButton>> Buttons;
	};
	TArray<FBehaviorRow> BehaviorRows;
	TWeakObjectPtr<UMassBattleAgentConfigDataAsset> BehaviorUnit;
	TWeakObjectPtr<UMassBattleAgentConfigDataAsset> DetailsPrimary;
	TWeakObjectPtr<UMassBattleAgentConfigDataAsset> DetailsSecondary;
	TOptional<EMassBattleGalleryViewMode> DetailsMode;
	TOptional<int32> DisplayedCatalogIndex;
	// The panel owns its children. Keep direct references in catalog order.
	TArray<TWeakObjectPtr<UMassBattleGalleryUnitButton>> UnitButtons;
	TArray<TWeakObjectPtr<UMassBattleGalleryUnitButton>> LineButtons;
	TArray<TWeakObjectPtr<UMassBattleGalleryUnitButton>> FamilyButtons;
	TArray<TWeakObjectPtr<UMassBattleGalleryUnitButton>> VariantButtons;
	TArray<int32> RowUnits;
	TArray<int32> LineUnits;
	TBitArray<> FilteredEntries;
	uint32 PreparedRevision = 0;
	uint32 BehaviorRevision = 0;
	FName DisplayedFactionId;
	FName DisplayedTechnologyId;
	TWeakObjectPtr<UScrollBox> FamilyRows;
	TWeakObjectPtr<UScrollBox> VariantRows;
	TWeakObjectPtr<UButton> FamilyToggle;
	TWeakObjectPtr<UTextBlock> FamilyLabel;
	TWeakObjectPtr<UTextBlock> VariantLabel;
	FString SearchString;
	FString DirectoryFilterString;
	FName SelectedFactionId = NAME_None;
	FName SelectedTechnologyId = NAME_None;
	bool bRefreshingDirectoryOptions = false;
	bool bDirectoryButtonsInitialized = false;
	EMassBattleGalleryBrowserMode BrowserMode = EMassBattleGalleryBrowserMode::PrimaryUnit;
};

UCLASS(Transient)
class UMassBattleGalleryDirectoryAction : public UObject
{
	GENERATED_BODY()

public:
	int32 Command = INDEX_NONE;

	UFUNCTION()
	void Select();
};
