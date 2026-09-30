#include "MassBattleUnitGalleryWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/ExpandableArea.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "DataAssets/MassBattleAgentConfigDataAsset.h"
#include "Kismet/GameplayStatics.h"
#include "MassBattleUnitGalleryStage.h"
#include "MassBattleUnitGallerySubsystem.h"
#include "Styling/CoreStyle.h"
#include "UObject/UnrealType.h"
#include "RTSInputPanelSettings.h"
#include "Modules/ModuleManager.h"
#include "GameFramework/PlayerState.h"
#include "UObject/StructOnScope.h"
#include "../public/massbattleunitgallerywidget.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "UI/RTSTooltipWidget.h"

namespace
{
	const FLinearColor PanelColor(0.025f, 0.04f, 0.055f, 0.94f);
	const FLinearColor AccentColor(0.18f, 0.70f, 0.78f, 1.0f);
	const FLinearColor TextColor(0.90f, 0.94f, 0.96f, 1.0f);
	const FLinearColor MutedTextColor(0.55f, 0.64f, 0.69f, 1.0f);
	// One visual language for the whole catalog, matching the project's readable
	// UI baseline instead of preserving unrelated UMG default fonts per control.
	constexpr int32 GalleryFontSize = 26;
	// Interactive geometry intentionally uses powers of two. These are large
	// enough to remain easy to hit after project DPI scaling.
	constexpr float GalleryControlPadding = 16.0f;
	constexpr float GalleryRowSpacing = 8.0f;
	constexpr float GalleryScrollbarThickness = 32.0f;
	constexpr float GalleryScrollbarPadding = 8.0f;

	FString AllDirectoriesOption()
	{
		return NSLOCTEXT("MassBattleUnitGallery", "AllDirectories", "全部目录").ToString();
	}

	FString DirectoryLeafName(FString GroupPath)
	{
		while (GroupPath.EndsWith(TEXT("/")))
		{
			GroupPath.LeftChopInline(1);
		}
		int32 LastSeparator = INDEX_NONE;
		return GroupPath.FindLastChar(TEXT('/'), LastSeparator)
			? GroupPath.Mid(LastSeparator + 1)
			: GroupPath;
	}

	FSlateChildSize MakeSize(const ESlateSizeRule::Type Rule, const float Value = 1.0f)
	{
		FSlateChildSize Size;
		Size.SizeRule = Rule;
		Size.Value = Value;
		return Size;
	}

	FText ReadableUnitName(const UMassBattleAgentConfigDataAsset* Unit)
	{
		if (!Unit)
		{
			return NSLOCTEXT("MassBattleUnitGallery", "NoSelection", "未选择单位");
		}
		return GetMassBattleGalleryUnitDisplayName(Unit);
	}

	const FAnimData* GetBehaviorData(const UMassBattleAgentConfigDataAsset* Unit, const EMassBattleGalleryBehavior Behavior)
	{
		if (!Unit)
		{
			return nullptr;
		}
		const FAnimsData& Data = Unit->AnimShared.AnimData;
		switch (Behavior)
		{
		case EMassBattleGalleryBehavior::Idle: return &Data.IdleAnimData;
		case EMassBattleGalleryBehavior::Move: return &Data.MoveAnimData;
		case EMassBattleGalleryBehavior::Fall: return &Data.FallAnimData;
		case EMassBattleGalleryBehavior::Appear: return &Data.AppearAnimData;
		case EMassBattleGalleryBehavior::Attack: return &Data.AttackAnimData;
		case EMassBattleGalleryBehavior::Hit: return &Data.HitAnimData;
		case EMassBattleGalleryBehavior::Death: return &Data.DeathAnimData;
		case EMassBattleGalleryBehavior::Other: return &Data.OtherAnimData;
		default: return nullptr;
		}
	}

	FSlateFontInfo GetGalleryFont()
	{
		return FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), GalleryFontSize);
	}

	void SetTextSize(UTextBlock* TextBlock, const int32 /*RequestedFontSize*/)
	{
		TextBlock->SetFont(GetGalleryFont());
	}

	void ConfigureGalleryScrollBox(UScrollBox* ScrollBox)
	{
		if (!ScrollBox)
		{
			return;
		}

		// ScrollbarThickness controls the actual Slate hit geometry. Do not replace
		// the complete FScrollBoxStyle at runtime: Blueprint-authored brush resources
		// belong to the UMG asset and must retain their serialized ownership.
		ScrollBox->SetScrollbarThickness(FVector2D(
			GalleryScrollbarThickness,
			GalleryScrollbarThickness));
		ScrollBox->SetScrollbarPadding(FMargin(GalleryScrollbarPadding));
		ScrollBox->SetAlwaysShowScrollbarTrack(true);
	}

	void ConfigureGalleryButton(UButton* Button)
	{
		if (Button)
		{
			if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->GetContentSlot()))
			{
				ContentSlot->SetPadding(FMargin(GalleryControlPadding));
			}
		}
	}
}

void UMassBattleGalleryUnitButton::InitializeForCatalogIndex(const int32 InCatalogIndex)
{
	CatalogIndex = InCatalogIndex;
	if (const UMassBattleUnitGalleryWidget* Gallery = GetTypedOuter<UMassBattleUnitGalleryWidget>())
	{
		if (const UButton* StyleSource = Cast<UButton>(Gallery->GetWidgetFromName(TEXT("SameFamilyButton"))))
		{
			SetStyle(StyleSource->GetStyle());
		}
	}
	OnClicked.RemoveDynamic(this, &UMassBattleGalleryUnitButton::HandleClicked);
	OnClicked.AddDynamic(this, &UMassBattleGalleryUnitButton::HandleClicked);
}

void UMassBattleGalleryUnitButton::HandleClicked()
{
	OnUnitButtonClicked.Broadcast(CatalogIndex);
}

void UMassBattleGalleryBehaviorButton::InitializeForCommand(const int32 InEncodedCommand)
{
	EncodedCommand = InEncodedCommand;
	OnClicked.RemoveDynamic(this, &UMassBattleGalleryBehaviorButton::HandleClicked);
	OnClicked.AddDynamic(this, &UMassBattleGalleryBehaviorButton::HandleClicked);
}

void UMassBattleGalleryBehaviorButton::HandleClicked()
{
	OnBehaviorCommandClicked.Broadcast(EncodedCommand);
}

void UMassBattleUnitGalleryWidget::SetStage(AMassBattleUnitGalleryStage* InStage)
{
	if (Stage == InStage)
	{
		return;
	}
	UnbindStage();
	Stage = InStage;
	BindStage();
	RebuildCatalogList();
	RebuildBehaviorList();
	RefreshDetails();
}

TSharedRef<SWidget> UMassBattleUnitGalleryWidget::RebuildWidget()
{
	// A programmatically-authored UUserWidget must create its WidgetTree before
	// UUserWidget builds the backing Slate hierarchy. NativeConstruct happens after
	// that point and would leave the viewport attached to an SNullWidget.
	if (!WidgetTree->RootWidget)
	{
		BuildInterface();
	}
	EnsureReturnButton();
	// Apply presentation values before Super builds the Slate hierarchy. Several
	// Slate text widgets retain pointers into their owning style; replacing a
	// complete style after construction can invalidate those pointers.
	WidgetTree->ForEachWidget([](UWidget* Widget)
	{
		if (UTextBlock* TextBlock = Cast<UTextBlock>(Widget))
		{
			  if (UWorld* World = TextBlock->GetWorld())
			{
				UClass* TextScaleSubsystemClass = FindObject<UClass>(
					nullptr,
					TEXT("/Script/Winyunq.WinyunqTextScaleSubsystem"));
				UObject* TextScaleSubsystem = TextScaleSubsystemClass
					? World->GetSubsystemBase(TextScaleSubsystemClass)
					: nullptr;
				UFunction* RegisterTextFunction = TextScaleSubsystem
					? TextScaleSubsystem->FindFunction(FName(TEXT("RegisterReadableTextBlock")))
					: nullptr;
				FObjectPropertyBase* TextBlockParameter = RegisterTextFunction
					? FindFProperty<FObjectPropertyBase>(RegisterTextFunction, TEXT("TextBlock"))
					: nullptr;
				if (TextScaleSubsystem && RegisterTextFunction && TextBlockParameter)
				{
					FStructOnScope FunctionParameters(RegisterTextFunction);
					TextBlockParameter->SetObjectPropertyValue_InContainer(
						FunctionParameters.GetStructMemory(),
						TextBlock);
					TextScaleSubsystem->ProcessEvent(
						RegisterTextFunction,
						FunctionParameters.GetStructMemory());
				}
			}
		}
	});
	// UComboBoxString exposes its font only as construction-time state. Apply the
	// numeric size before Super builds its Slate widget, while preserving UMG's
	// authored font resource.
	if (UComboBoxString* ComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("UnitDirectoryFilter"))))
	{
		ComboBox->SetContentPadding(FMargin(GalleryControlPadding));
		if (const FStructProperty* FontProperty = FindFProperty<FStructProperty>(ComboBox->GetClass(), TEXT("Font")))
		{
			if (FSlateFontInfo* DirectoryFont = FontProperty->ContainerPtrToValuePtr<FSlateFontInfo>(ComboBox))
			{
				*DirectoryFont = GetGalleryFont();
			}
		}
	}
	if (UEditableTextBox* EditableText = Cast<UEditableTextBox>(WidgetTree->FindWidget(TEXT("UnitSearch"))))
	{
		FEditableTextBoxStyle SearchStyle = EditableText->GetWidgetStyle();
		SearchStyle.SetFont(GetGalleryFont());
		SearchStyle.SetPadding(FMargin(GalleryControlPadding));
		EditableText->SetWidgetStyle(SearchStyle);
	}
	ConfigureGalleryScrollBox(Cast<UScrollBox>(WidgetTree->FindWidget(TEXT("UnitList"))));
	ConfigureGalleryScrollBox(Cast<UScrollBox>(WidgetTree->FindWidget(TEXT("RightScroll"))));
	ConfigureGalleryButton(Cast<UButton>(WidgetTree->FindWidget(TEXT("CatalogRefreshButton"))));
	ConfigureGalleryButton(Cast<UButton>(WidgetTree->FindWidget(TEXT("ResetStageButton"))));
	ConfigureGalleryButton(Cast<UButton>(WidgetTree->FindWidget(TEXT("SwapUnitsButton"))));
	ConfigureGalleryButton(Cast<UButton>(WidgetTree->FindWidget(TEXT("ReturnToMainPageButton"))));
	return Super::RebuildWidget();
}

void UMassBattleUnitGalleryWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ResolveWidgetBindings();
	 if (RefreshCatalogButton)
		{
			RefreshCatalogButton->RemoveFromParent();
			RefreshCatalogButton = nullptr;
		} BindStage();
	// The adaptive WBP deliberately hides the laboratory controls and is a focused
	// single-unit codex. If an older saved session was in laboratory mode, return it
	// to Gallery so the hidden controls can never strand the user in that mode.
	if (Stage && (!LaboratoryViewButton || LaboratoryViewButton->GetVisibility() == ESlateVisibility::Collapsed))
	{
		Stage->SetViewMode(EMassBattleGalleryViewMode::Gallery);
	}
	RebuildCatalogList();
	RebuildBehaviorList();
	RefreshDetails();
}

void UMassBattleUnitGalleryWidget::ResolveWidgetBindings()
{
	// A Widget Blueprint with these names owns the visual hierarchy. C++ only
	// supplies catalog/state data and dynamic list rows, so designers can freely
	// restyle or rearrange the UMG asset without recompiling this module.
	SearchBox = Cast<UEditableTextBox>(WidgetTree->FindWidget(TEXT("UnitSearch")));
	DirectoryFilter = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("UnitDirectoryFilter")));
	UnitScroll = Cast<UScrollBox>(WidgetTree->FindWidget(TEXT("UnitList")));
	if (UTextBlock* NamedSelectionText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("SelectionModeLabel"))))
	{
		SelectionModeText = NamedSelectionText;
	}
	if (UTextBlock* NamedTitleText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("SelectedUnitTitle"))))
	{
		UnitTitleText = NamedTitleText;
	}
	if (UTextBlock* NamedStatsText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("SelectedUnitStats"))))
	{
		UnitStatsText = NamedStatsText;
	}
	if (UTextBlock* NamedStatusText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("GalleryStatusText"))))
	{
		StatusText = NamedStatusText;
	}
	if (UVerticalBox* NamedBehaviorList = Cast<UVerticalBox>(WidgetTree->FindWidget(TEXT("BehaviorListPanel"))))
	{
		BehaviorList = NamedBehaviorList;
	}
	GalleryViewButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("GalleryViewMode")));
	LaboratoryViewButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("LaboratoryViewMode")));
	PrimaryModeButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("PrimaryMode")));
	SecondaryModeButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("SecondaryMode")));
	RefreshCatalogButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("CatalogRefreshButton")));
	ResetButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ResetStageButton")));
	SwapButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("SwapUnitsButton")));
	ReturnButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ReturnToMainPageButton")));

	if (SearchBox)
	{
		SearchBox->OnTextChanged.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::HandleSearchChanged);
		SearchBox->OnTextChanged.AddDynamic(this, &UMassBattleUnitGalleryWidget::HandleSearchChanged);
	}
	if (DirectoryFilter)
	{
		DirectoryFilter->OnSelectionChanged.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::HandleDirectoryChanged);
		DirectoryFilter->OnSelectionChanged.AddDynamic(this, &UMassBattleUnitGalleryWidget::HandleDirectoryChanged);
	}
	if (GalleryViewButton)
	{
		GalleryViewButton->OnClicked.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::SelectGalleryView);
		GalleryViewButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SelectGalleryView);
	}
	if (LaboratoryViewButton)
	{
		LaboratoryViewButton->OnClicked.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::SelectLaboratoryView);
		LaboratoryViewButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SelectLaboratoryView);
	}
	if (PrimaryModeButton)
	{
		PrimaryModeButton->OnClicked.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::SelectPrimaryMode);
		PrimaryModeButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SelectPrimaryMode);
	}
	if (SecondaryModeButton)
	{
		SecondaryModeButton->OnClicked.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::SelectSecondaryMode);
		SecondaryModeButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SelectSecondaryMode);
	}
	if (RefreshCatalogButton)
	{
		RefreshCatalogButton->OnClicked.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::RefreshProjectCatalog);
		RefreshCatalogButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::RefreshProjectCatalog);
	}
	if (ResetButton)
	{
		ResetButton->OnClicked.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::ResetStage);
		ResetButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::ResetStage);
	}
	if (SwapButton)
	{
		SwapButton->OnClicked.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::SwapUnits);
		SwapButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SwapUnits);
	}
	if (ReturnButton)
	{
		ReturnButton->OnClicked.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::ReturnToMainPage);
		ReturnButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::ReturnToMainPage);
	}
}

void UMassBattleUnitGalleryWidget::NativeDestruct()
{
	if (DirectoryFilter)
	{
		DirectoryFilter->OnSelectionChanged.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::HandleDirectoryChanged);
	}
	if (ReturnButton)
	{
		ReturnButton->OnClicked.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::ReturnToMainPage);
	}
	UnbindStage();
	Super::NativeDestruct();
}

void UMassBattleUnitGalleryWidget::EnsureReturnButton()
{
	ReturnButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ReturnToMainPageButton")));
	if (ReturnButton)
	{
		return;
	}

	UVerticalBox* LeftColumn = Cast<UVerticalBox>(WidgetTree->FindWidget(TEXT("LeftColumn")));
	if (!LeftColumn)
	{
		return;
	}

	ReturnButton = WidgetTree->ConstructWidget<UButton>(
		UButton::StaticClass(),
		TEXT("ReturnToMainPageButton"));
	UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(
		UTextBlock::StaticClass(),
		TEXT("ReturnToMainPageLabel"));
	if (!ReturnButton || !Label)
	{
		ReturnButton = nullptr;
		return;
	}

	ReturnButton->SetBackgroundColor(FLinearColor(0.12f, 0.18f, 0.20f, 1.0f));
	Label->SetText(NSLOCTEXT("MassBattleUnitGallery", "ReturnToMainPage", "返回主页面"));
	Label->SetJustification(ETextJustify::Center);
	Label->SetColorAndOpacity(FSlateColor(TextColor));
	ReturnButton->AddChild(Label);
	if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(Label->Slot))
	{
		ButtonSlot->SetPadding(FMargin(GalleryControlPadding));
	}
	LeftColumn->InsertChildAt(0, ReturnButton);
	if (UVerticalBoxSlot* ReturnSlot = Cast<UVerticalBoxSlot>(ReturnButton->Slot))
	{
		ReturnSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
		ReturnSlot->SetHorizontalAlignment(HAlign_Fill);
	}
}

void UMassBattleUnitGalleryWidget::BuildInterface()
{
	// The adaptive fallback occupies the real viewport. Horizontal/vertical
	// containers keep both panels flush with their respective screen edges while
	// the center remains the unobstructed 3D stage at every aspect ratio.
	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("AdaptiveRoot"));
	WidgetTree->RootWidget = Root;

	UHorizontalBox* MainLayout = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("MainLayout"));
	if (UOverlaySlot* MainSlot = Root->AddChildToOverlay(MainLayout))
	{
		MainSlot->SetHorizontalAlignment(HAlign_Fill);
		MainSlot->SetVerticalAlignment(VAlign_Fill);
	}

	USizeBox* LeftPanelSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("LeftPanelSize"));
	LeftPanelSize->SetWidthOverride(900.0f);
	if (UHorizontalBoxSlot* LeftSizeSlot = MainLayout->AddChildToHorizontalBox(LeftPanelSize))
	{
		LeftSizeSlot->SetSize(MakeSize(ESlateSizeRule::Automatic));
	}

	UBorder* LeftBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("LeftPanel"));
	LeftBorder->SetBrushColor(PanelColor);
	LeftBorder->SetPadding(FMargin(18.0f, 20.0f));
	LeftPanelSize->AddChild(LeftBorder);

	UVerticalBox* LeftColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LeftColumn"));
	LeftBorder->SetContent(LeftColumn);
	AddText(LeftColumn, NSLOCTEXT("MassBattleUnitGallery", "CatalogTitle", "图鉴系统"), 24, AccentColor);
	UTextBlock* CatalogSubtitle = AddText(LeftColumn, NSLOCTEXT("MassBattleUnitGallery", "CatalogSubtitle", "MassBattleFrame · 自动扫描全部 AgentConfig · 搜索并连续测试"), 12, MutedTextColor);
	CatalogSubtitle->SetVisibility(ESlateVisibility::Collapsed);

	UHorizontalBox* ViewModeRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ViewModeRow"));
	ViewModeRow->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* ViewModeSlot = LeftColumn->AddChildToVerticalBox(ViewModeRow))
	{
		ViewModeSlot->SetPadding(FMargin(0.0f, 14.0f, 0.0f, 2.0f));
	}
	GalleryViewButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("GalleryViewMode"));
	GalleryViewButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SelectGalleryView);
	GalleryViewButton->SetBackgroundColor(AccentColor);
	if (UHorizontalBoxSlot* GalleryModeSlot = ViewModeRow->AddChildToHorizontalBox(GalleryViewButton))
	{
		GalleryModeSlot->SetSize(MakeSize(ESlateSizeRule::Fill));
		GalleryModeSlot->SetPadding(FMargin(0.0f, 0.0f, 4.0f, 0.0f));
	}
	UTextBlock* GalleryViewLabel = WidgetTree->ConstructWidget<UTextBlock>();
	GalleryViewLabel->SetText(NSLOCTEXT("MassBattleUnitGallery", "GalleryViewButton", "图鉴系统"));
	GalleryViewLabel->SetJustification(ETextJustify::Center);
	SetTextSize(GalleryViewLabel, 13);
	GalleryViewButton->AddChild(GalleryViewLabel);

	LaboratoryViewButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("LaboratoryViewMode"));
	LaboratoryViewButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SelectLaboratoryView);
	LaboratoryViewButton->SetBackgroundColor(FLinearColor(0.14f, 0.17f, 0.19f, 1.0f));
	if (UHorizontalBoxSlot* LaboratoryModeSlot = ViewModeRow->AddChildToHorizontalBox(LaboratoryViewButton))
	{
		LaboratoryModeSlot->SetSize(MakeSize(ESlateSizeRule::Fill));
		LaboratoryModeSlot->SetPadding(FMargin(4.0f, 0.0f, 0.0f, 0.0f));
	}
	UTextBlock* LaboratoryViewLabel = WidgetTree->ConstructWidget<UTextBlock>();
	LaboratoryViewLabel->SetText(NSLOCTEXT("MassBattleUnitGallery", "LaboratoryViewButton", "双单位实验室"));
	LaboratoryViewLabel->SetJustification(ETextJustify::Center);
	SetTextSize(LaboratoryViewLabel, 13);
	LaboratoryViewButton->AddChild(LaboratoryViewLabel);

	UHorizontalBox* ModeRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("SelectionModeRow"));
	if (UVerticalBoxSlot* ModeRowSlot = LeftColumn->AddChildToVerticalBox(ModeRow))
	{
		ModeRowSlot->SetPadding(FMargin(0.0f, 14.0f, 0.0f, 8.0f));
	}

	PrimaryModeButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("PrimaryMode"));
	PrimaryModeButton->SetVisibility(ESlateVisibility::Collapsed);
	PrimaryModeButton->SetBackgroundColor(AccentColor);
	PrimaryModeButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SelectPrimaryMode);
	UHorizontalBoxSlot* PrimaryModeSlot = ModeRow->AddChildToHorizontalBox(PrimaryModeButton);
	PrimaryModeSlot->SetSize(MakeSize(ESlateSizeRule::Fill));
	PrimaryModeSlot->SetPadding(FMargin(0.0f, 0.0f, 4.0f, 0.0f));
	UTextBlock* PrimaryLabel = WidgetTree->ConstructWidget<UTextBlock>();
	PrimaryLabel->SetText(NSLOCTEXT("MassBattleUnitGallery", "PrimaryModeLabel", "主单位"));
	PrimaryLabel->SetJustification(ETextJustify::Center);
	SetTextSize(PrimaryLabel, 14);
	PrimaryModeButton->AddChild(PrimaryLabel);

	SecondaryModeButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("SecondaryMode"));
	SecondaryModeButton->SetVisibility(ESlateVisibility::Collapsed);
	SecondaryModeButton->SetBackgroundColor(FLinearColor(0.14f, 0.17f, 0.19f, 1.0f));
	SecondaryModeButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SelectSecondaryMode);
	UHorizontalBoxSlot* SecondaryModeSlot = ModeRow->AddChildToHorizontalBox(SecondaryModeButton);
	SecondaryModeSlot->SetSize(MakeSize(ESlateSizeRule::Fill));
	SecondaryModeSlot->SetPadding(FMargin(4.0f, 0.0f, 0.0f, 0.0f));
	UTextBlock* SecondaryLabel = WidgetTree->ConstructWidget<UTextBlock>();
	SecondaryLabel->SetText(NSLOCTEXT("MassBattleUnitGallery", "SecondaryModeLabel", "沙袋 / 目标"));
	SecondaryLabel->SetJustification(ETextJustify::Center);
	SetTextSize(SecondaryLabel, 14);
	SecondaryModeButton->AddChild(SecondaryLabel);

	DirectoryFilter = WidgetTree->ConstructWidget<UComboBoxString>(UComboBoxString::StaticClass(), TEXT("UnitDirectoryFilter"));
	DirectoryFilter->SetContentPadding(FMargin(GalleryControlPadding));
	DirectoryFilter->SetMaxListHeight(620.0f);
	DirectoryFilter->OnSelectionChanged.AddDynamic(this, &UMassBattleUnitGalleryWidget::HandleDirectoryChanged);
	if (UHorizontalBoxSlot* DirectorySlot = ModeRow->AddChildToHorizontalBox(DirectoryFilter))
	{
		DirectorySlot->SetSize(MakeSize(ESlateSizeRule::Fill));
	}

	SearchBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("UnitSearch"));
	SearchBox->SetHintText(NSLOCTEXT("MassBattleUnitGallery", "SearchHint", "搜索单位或目录路径…"));
	FEditableTextBoxStyle SearchStyle = SearchBox->GetWidgetStyle();
	SearchStyle.SetFont(GetGalleryFont());
	SearchStyle.SetPadding(FMargin(GalleryControlPadding));
	SearchBox->SetWidgetStyle(SearchStyle);
	SearchBox->OnTextChanged.AddDynamic(this, &UMassBattleUnitGalleryWidget::HandleSearchChanged);
	if (UVerticalBoxSlot* SearchSlot = LeftColumn->AddChildToVerticalBox(SearchBox))
	{
		SearchSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 8.0f));
	}
	RefreshCatalogButton = AddActionButton(
		LeftColumn,
		NSLOCTEXT("MassBattleUnitGallery", "RefreshCatalog", "重新扫描项目单位"),
		TEXT("CatalogRefreshButton"));
	RefreshCatalogButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::RefreshProjectCatalog);

	SelectionModeText = AddText(LeftColumn, FText::GetEmpty(), 11, MutedTextColor, true);
	SelectionModeText->SetVisibility(ESlateVisibility::Collapsed);
	UnitScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("UnitList"));
	UnitScroll->SetAnimateWheelScrolling(true);
	UnitScroll->SetScrollBarVisibility(ESlateVisibility::Visible);
	ConfigureGalleryScrollBox(UnitScroll);
	if (UVerticalBoxSlot* UnitScrollSlot = LeftColumn->AddChildToVerticalBox(UnitScroll))
	{
		UnitScrollSlot->SetSize(MakeSize(ESlateSizeRule::Fill));
		UnitScrollSlot->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 0.0f));
	}

	USpacer* ViewportSpacer = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass(), TEXT("ViewportSpacer"));
	UHorizontalBoxSlot* ViewportSlot = MainLayout->AddChildToHorizontalBox(ViewportSpacer);
	ViewportSlot->SetSize(MakeSize(ESlateSizeRule::Fill));

	USizeBox* RightPanelSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RightPanelSize"));
	RightPanelSize->SetWidthOverride(1050.0f);
	if (UHorizontalBoxSlot* RightSizeSlot = MainLayout->AddChildToHorizontalBox(RightPanelSize))
	{
		RightSizeSlot->SetSize(MakeSize(ESlateSizeRule::Automatic));
	}

	UBorder* RightBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("RightPanel"));
	RightBorder->SetBrushColor(PanelColor);
	RightBorder->SetPadding(FMargin(18.0f, 20.0f));
	RightPanelSize->AddChild(RightBorder);

	UScrollBox* RightScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("RightScroll"));
	RightScroll->SetAnimateWheelScrolling(true);
	ConfigureGalleryScrollBox(RightScroll);
	RightBorder->SetContent(RightScroll);
	UVerticalBox* RightColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RightColumn"));
	RightScroll->AddChild(RightColumn);
	AddText(RightColumn, NSLOCTEXT("MassBattleUnitGallery", "LabTitle", "图鉴行为"), 18, AccentColor, true);
	UnitTitleText = AddText(RightColumn, FText::GetEmpty(), 16, TextColor, true);
	UnitStatsText = AddText(RightColumn, FText::GetEmpty(), 12, MutedTextColor, true);

	AddText(RightColumn, NSLOCTEXT("MassBattleUnitGallery", "BehaviorHeader", "单位状态"), 14, AccentColor, true);
	AddText(RightColumn,
		NSLOCTEXT("MassBattleUnitGallery", "BehaviorHelp", "全部状态持续循环。普通状态下两个实例同队；仅攻击或受击状态临时进入测试关系。沙袋始终隐藏且被动，不会索敌或反击。攻击状态直接运行单位绑定的 Niagara、弹丸、伤害与声音。"),
		11, MutedTextColor, true);
	BehaviorList = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("BehaviorList"));
	if (UVerticalBoxSlot* BehaviorListSlot = RightColumn->AddChildToVerticalBox(BehaviorList))
	{
		BehaviorListSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 6.0f));
	}

	SwapButton = AddActionButton(RightColumn, NSLOCTEXT("MassBattleUnitGallery", "SwapButton", "交换实验室单位"), TEXT("SwapUnitsButton"));
	SwapButton->SetVisibility(ESlateVisibility::Collapsed);
	SwapButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::SwapUnits);
	ResetButton = AddActionButton(RightColumn, NSLOCTEXT("MassBattleUnitGallery", "ResetButton", "重置展示单位与隐形沙袋"), TEXT("ResetStageButton"));
	ResetButton->OnClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::ResetStage);

	AddText(RightColumn,
		NSLOCTEXT("MassBattleUnitGallery", "CameraHelp", "镜头：移动鼠标直接环绕居中单位；滚轮缩放；方向键微调；Home 复位。"),
		11, MutedTextColor, true);
	AddText(RightColumn,
		NSLOCTEXT("MassBattleUnitGallery", "SessionHelp", "连续测试：自动恢复该玩家上次选择的单位、状态、播放方式与镜头视角。"),
		11, AccentColor, true);

	UHorizontalBox* StatusRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("StatusRow"));
	StatusRow->SetVisibility(ESlateVisibility::Collapsed);
	if (UOverlaySlot* StatusRowSlot = Root->AddChildToOverlay(StatusRow))
	{
		StatusRowSlot->SetHorizontalAlignment(HAlign_Fill);
		StatusRowSlot->SetVerticalAlignment(VAlign_Bottom);
	}

	USpacer* LeftStatusSpacer = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass(), TEXT("LeftStatusSpacer"));
	LeftStatusSpacer->SetSize(FVector2D(900.0f, 1.0f));
	StatusRow->AddChildToHorizontalBox(LeftStatusSpacer)->SetSize(MakeSize(ESlateSizeRule::Automatic));

	UBorder* StatusBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("StatusPanel"));
	StatusBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.04f, 0.88f));
	StatusBorder->SetPadding(FMargin(18.0f, 10.0f));
	if (UHorizontalBoxSlot* StatusSlot = StatusRow->AddChildToHorizontalBox(StatusBorder))
	{
		StatusSlot->SetSize(MakeSize(ESlateSizeRule::Fill));
		StatusSlot->SetPadding(FMargin(20.0f, 0.0f, 20.0f, 20.0f));
	}
	StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("GalleryStatusText"));
	StatusText->SetJustification(ETextJustify::Center);
	StatusText->SetAutoWrapText(true);
	StatusText->SetColorAndOpacity(FSlateColor(TextColor));
	SetTextSize(StatusText, 12);
	StatusBorder->SetContent(StatusText);

	USpacer* RightStatusSpacer = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass(), TEXT("RightStatusSpacer"));
	RightStatusSpacer->SetSize(FVector2D(1050.0f, 1.0f));
	StatusRow->AddChildToHorizontalBox(RightStatusSpacer)->SetSize(MakeSize(ESlateSizeRule::Automatic));

	SetBrowserMode(EMassBattleGalleryBrowserMode::PrimaryUnit);
}

UTextBlock* UMassBattleUnitGalleryWidget::AddText(
	UVerticalBox* Parent,
	const FText& Text,
	const int32 FontSize,
	const FLinearColor& Color,
	const bool bWrap)
{
	UTextBlock* TextBlock = WidgetTree->ConstructWidget<UTextBlock>();
	TextBlock->SetText(Text);
	TextBlock->SetColorAndOpacity(FSlateColor(Color));
	TextBlock->SetAutoWrapText(bWrap);
	SetTextSize(TextBlock, FontSize);
	if (UWorld* World = TextBlock->GetWorld())
	{
		UClass* TextScaleSubsystemClass = FindObject<UClass>(
			nullptr,
			TEXT("/Script/Winyunq.WinyunqTextScaleSubsystem"));
		UObject* TextScaleSubsystem = TextScaleSubsystemClass
			? World->GetSubsystemBase(TextScaleSubsystemClass)
			: nullptr;
		UFunction* RegisterTextFunction = TextScaleSubsystem
			? TextScaleSubsystem->FindFunction(FName(TEXT("RegisterReadableTextBlock")))
			: nullptr;
		FObjectPropertyBase* TextBlockParameter = RegisterTextFunction
			? FindFProperty<FObjectPropertyBase>(RegisterTextFunction, TEXT("TextBlock"))
			: nullptr;
		if (TextScaleSubsystem && RegisterTextFunction && TextBlockParameter)
		{
			FStructOnScope FunctionParameters(RegisterTextFunction);
			TextBlockParameter->SetObjectPropertyValue_InContainer(
				FunctionParameters.GetStructMemory(),
				TextBlock);
			TextScaleSubsystem->ProcessEvent(
				RegisterTextFunction,
				FunctionParameters.GetStructMemory());
		}
	}
	if (UVerticalBoxSlot* TextVerticalSlot = Parent->AddChildToVerticalBox(TextBlock))
	{
		TextVerticalSlot->SetPadding(FMargin(0.0f, 3.0f));
	}
	return TextBlock;
}

UButton* UMassBattleUnitGalleryWidget::AddActionButton(UVerticalBox* Parent, const FText& Label, const FName WidgetName)
{
	UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), WidgetName);
	Button->SetBackgroundColor(FLinearColor(0.11f, 0.16f, 0.19f, 1.0f));
	UTextBlock* ButtonText = WidgetTree->ConstructWidget<UTextBlock>();
	ButtonText->SetText(Label);
	ButtonText->SetJustification(ETextJustify::Center);
	ButtonText->SetAutoWrapText(true);
	ButtonText->SetColorAndOpacity(FSlateColor(TextColor));
	SetTextSize(ButtonText, 14);
	Button->AddChild(ButtonText);
	if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(ButtonText->Slot))
	{
		ButtonSlot->SetPadding(FMargin(GalleryControlPadding));
	}
	if (UVerticalBoxSlot* ActionVerticalSlot = Parent->AddChildToVerticalBox(Button))
	{
		ActionVerticalSlot->SetPadding(FMargin(0.0f, GalleryRowSpacing));
	}
	return Button;
}

UMassBattleGalleryBehaviorButton* UMassBattleUnitGalleryWidget::AddBehaviorButton(
	UVerticalBox* Parent,
	const FText& Label,
	const int32 EncodedCommand,
	const bool bSelected)
{
	UMassBattleGalleryBehaviorButton* Button = WidgetTree->ConstructWidget<UMassBattleGalleryBehaviorButton>();
	Button->InitializeForCommand(EncodedCommand);
	Button->OnBehaviorCommandClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::HandleBehaviorCommand);
	Button->SetBackgroundColor(bSelected ? AccentColor : FLinearColor(0.075f, 0.115f, 0.14f, 1.0f));
	UTextBlock* ButtonText = WidgetTree->ConstructWidget<UTextBlock>();
	ButtonText->SetText(Label);
	ButtonText->SetJustification(ETextJustify::Center);
	ButtonText->SetColorAndOpacity(FSlateColor(TextColor));
	SetTextSize(ButtonText, 12);
	if (UWorld* World = ButtonText->GetWorld())
	{
		UClass* TextScaleSubsystemClass = FindObject<UClass>(
			nullptr,
			TEXT("/Script/Winyunq.WinyunqTextScaleSubsystem"));
		UObject* TextScaleSubsystem = TextScaleSubsystemClass
			? World->GetSubsystemBase(TextScaleSubsystemClass)
			: nullptr;
		UFunction* RegisterTextFunction = TextScaleSubsystem
			? TextScaleSubsystem->FindFunction(FName(TEXT("RegisterReadableTextBlock")))
			: nullptr;
		FObjectPropertyBase* TextBlockParameter = RegisterTextFunction
			? FindFProperty<FObjectPropertyBase>(RegisterTextFunction, TEXT("TextBlock"))
			: nullptr;
		if (TextScaleSubsystem && RegisterTextFunction && TextBlockParameter)
		{
			FStructOnScope FunctionParameters(RegisterTextFunction);
			TextBlockParameter->SetObjectPropertyValue_InContainer(
				FunctionParameters.GetStructMemory(),
				ButtonText);
			TextScaleSubsystem->ProcessEvent(
				RegisterTextFunction,
				FunctionParameters.GetStructMemory());
		}
	}
	Button->AddChild(ButtonText);
	if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(ButtonText->Slot))
	{
		ButtonSlot->SetPadding(FMargin(GalleryControlPadding));
	}
	if (UVerticalBoxSlot* BehaviorButtonSlot = Parent->AddChildToVerticalBox(Button))
	{
		BehaviorButtonSlot->SetPadding(FMargin(0.0f, GalleryRowSpacing));
	}
	return Button;
}

void UMassBattleUnitGalleryWidget::RefreshDirectoryFilterOptions(
	const TArray<FMassBattleGalleryUnitEntry>& Catalog)
{
	if (!DirectoryFilter)
	{
		return;
	}

	TSet<FString> UniqueDirectories;
	for (const FMassBattleGalleryUnitEntry& Entry : Catalog)
	{
		if (!Entry.GroupPath.IsEmpty())
		{
			const FString LeafName = DirectoryLeafName(Entry.GroupPath);
			if (!LeafName.IsEmpty())
			{
				UniqueDirectories.Add(LeafName);
			}
		}
	}
	TArray<FString> Directories = UniqueDirectories.Array();
	Directories.Sort([](const FString& A, const FString& B)
	{
		return A.Compare(B, ESearchCase::IgnoreCase) < 0;
	});

	bool bSelectionStillExists = DirectoryFilterString.IsEmpty();
	bRefreshingDirectoryOptions = true;
	DirectoryFilter->ClearOptions();
	DirectoryFilter->AddOption(AllDirectoriesOption());
	for (const FString& Directory : Directories)
	{
		DirectoryFilter->AddOption(Directory);
		bSelectionStillExists |= Directory.Equals(DirectoryFilterString, ESearchCase::IgnoreCase);
	}
	if (!bSelectionStillExists)
	{
		DirectoryFilterString.Reset();
	}
	DirectoryFilter->RefreshOptions();
	DirectoryFilter->SetSelectedOption(
		DirectoryFilterString.IsEmpty() ? AllDirectoriesOption() : DirectoryFilterString);
	bRefreshingDirectoryOptions = false;
}

void UMassBattleUnitGalleryWidget::RebuildCatalogList()
{
	if (!UnitScroll || !GetGameInstance())
	{
		return;
	}

	UMassBattleUnitGallerySubsystem* CatalogSubsystem = GetGameInstance()->GetSubsystem<UMassBattleUnitGallerySubsystem>();
	if (!CatalogSubsystem)
	{
		return;
	}
	CatalogSubsystem->RefreshCatalog( );
	    const UStringTable* UnitTexts = LoadObject<UStringTable>(nullptr,
	        TEXT("/Game/UI/HeadUpDisplay/UnitGallery/ST_UnitDescriptions.ST_UnitDescriptions") );
	UnitScroll->ClearChildren();
	if (!bDirectoryButtonsInitialized)
		{
			UScrollBox* FactionDirectory = Cast<UScrollBox>(
				WidgetTree->FindWidget(TEXT("FactionDirectoryItems")));
			if (FactionDirectory)
			{
				FactionDirectory->SetOrientation(Orient_Horizontal);
				FactionDirectory->ClearChildren();
				const TArray<TPair<FName, FText>>& FactionOptions = GetFactionDirectoryOptions();
				AddDirectoryButton(FactionDirectory, -1000, FactionOptions[0].Value, SelectedFactionId == FactionOptions[0].Key);
				AddDirectoryButton(FactionDirectory, -1001, FactionOptions[1].Value, SelectedFactionId == FactionOptions[1].Key);
				AddDirectoryButton(FactionDirectory, -1002, FactionOptions[2].Value, SelectedFactionId == FactionOptions[2].Key);
				AddDirectoryButton(FactionDirectory, -1003, FactionOptions[3].Value, SelectedFactionId == FactionOptions[3].Key);
				AddDirectoryButton(FactionDirectory, -1004, FactionOptions[4].Value, SelectedFactionId == FactionOptions[4].Key);
				AddDirectoryButton(FactionDirectory, -1005, FactionOptions[5].Value, SelectedFactionId == FactionOptions[5].Key);
				AddDirectoryButton(FactionDirectory, -1006, FactionOptions[6].Value, SelectedFactionId == FactionOptions[6].Key);
				AddDirectoryButton(FactionDirectory, -1007, FactionOptions[7].Value, SelectedFactionId == FactionOptions[7].Key);
				AddDirectoryButton(FactionDirectory, -1008, FactionOptions[8].Value, SelectedFactionId == FactionOptions[8].Key);
				AddDirectoryButton(FactionDirectory, -1009, FactionOptions[9].Value, SelectedFactionId == FactionOptions[9].Key);
			}
			RebuildTechnologyDirectory();
			bDirectoryButtonsInitialized = true;
		}
	UScrollBox* SameFamilyList = Cast<UScrollBox>(
		WidgetTree->FindWidget(TEXT("SameFamilyList")));
	if (SameFamilyList)
	{
		SameFamilyList->ClearChildren();
	}
	UScrollBox* SkinVariantList = Cast<UScrollBox>(WidgetTree->FindWidget(TEXT("SkinVariantList")));
	if (SkinVariantList)
	{
		SkinVariantList->ClearChildren();
	}
	UTextBlock* SkinVariantHeader = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("SkinVariantHeader")));
	int32 SameFamilyCount = 0;
	int32 SkinVariantCount = 0;
	int32 VisibleCount = 0;

	const TArray<FMassBattleGalleryUnitEntry>& Catalog = CatalogSubsystem->GetCatalog();
	RefreshDirectoryFilterOptions(Catalog);
	const bool bGalleryView = Stage && Stage->GetViewMode() == EMassBattleGalleryViewMode::Gallery;
	const bool bSelectingPrimary = bGalleryView || BrowserMode == EMassBattleGalleryBrowserMode::PrimaryUnit;
	const UMassBattleAgentConfigDataAsset* SelectedUnit = Stage
		? (bSelectingPrimary ? Stage->GetPrimaryUnit() : Stage->GetSecondaryUnit())
		: nullptr;
	const int32 SelectedCatalogIndex = SelectedUnit
		? CatalogSubsystem->FindUnitIndexByPath(SelectedUnit->GetPathName())
		: INDEX_NONE;
	const FMassBattleGalleryUnitEntry* SelectedEntry = Catalog.IsValidIndex(SelectedCatalogIndex)
		? &Catalog[SelectedCatalogIndex]
		: nullptr;
	FString SelectedFamilyValue = SelectedEntry ? SelectedEntry->FamilyId.ToString() : FString();
	FString SelectedFamilyName;
	FString SelectedModelName;
	if (!SelectedFamilyValue.Split(TEXT("|"), &SelectedFamilyName, &SelectedModelName))
	{
		SelectedFamilyName = SelectedFamilyValue;
		SelectedModelName = SelectedEntry ? SelectedEntry->DisplayName.ToString() : FString();
	}
	const FName SelectedFamilyId = SelectedFamilyName.IsEmpty() ? NAME_None : FName(*SelectedFamilyName);
	const FString TechnologyLineFilterPrefix = TEXT("GalleryTechnologyLine=");
	const bool bBrowsingTechnologyLine = DirectoryFilterString.StartsWith(TechnologyLineFilterPrefix);
	const FString BrowsedTechnologyLine = bBrowsingTechnologyLine
		? DirectoryFilterString.Mid(TechnologyLineFilterPrefix.Len())
		: FString();
	TSet<FString> AddedTechnologyLineNames;
	UScrollBox* TechnologyLineDirectory = Cast<UScrollBox>(
		WidgetTree->FindWidget(TEXT("TechnologyLineDirectoryItems")));
	if (TechnologyLineDirectory)
	{
		TechnologyLineDirectory->SetOrientation(Orient_Horizontal);
		TechnologyLineDirectory->ClearChildren();
		AddDirectoryButton(
			TechnologyLineDirectory,
			-999999,
			NSLOCTEXT("MassBattleUnitGallery", "TechnologyLineAll", "全部"),
			!bBrowsingTechnologyLine);
	}
	TSet<FString> AddedFamilyNames;
	TSet<FString> AddedSameFamilyModelIds;
	TSet<FString> AddedVariantPaths;
	for (int32 Index = 0; Index < Catalog.Num(); ++Index)
	{
		const FMassBattleGalleryUnitEntry& Entry = Catalog[Index];
		FString FamilyPath = Entry.FamilyId.ToString();
		FString EntryFamilyName;
		FString EntryModelName;
		if (!FamilyPath.Split(TEXT("|"), &EntryFamilyName, &EntryModelName))
		{
			EntryFamilyName = FamilyPath;
			EntryModelName = Entry.DisplayName.ToString();
		}
		if (SameFamilyList && !SelectedFamilyId.IsNone()
			&& EntryFamilyName == SelectedFamilyName
			&& EntryModelName != SelectedModelName
			&& (!SelectedUnit || !SelectedUnit->GetPathName().Equals(Entry.ObjectPath, ESearchCase::IgnoreCase)))
		{
			const FString SameFamilyModelId = Entry.FactionId.ToString() + TEXT("|") + EntryModelName;
			if (!AddedSameFamilyModelIds.Contains(SameFamilyModelId))
			{
				AddedSameFamilyModelIds.Add(SameFamilyModelId);
				FString FactionName = Entry.FactionName.ToString();
				FactionName.RemoveFromEnd(TEXT("单位"));
				const FText FamilyLabel = FText::Format(
					NSLOCTEXT("MassBattleUnitGallery", "SameFamilyOption", "{0} · {1}"),
					FText::FromString(FactionName),
					Entry.DisplayName);
				AddDirectoryButton(SameFamilyList, Index, FamilyLabel, false);
				++SameFamilyCount;
			}
		}
		if (!SelectedFactionId.IsNone() && Entry.FactionId != SelectedFactionId
			&& !(Entry.FactionId == FName(TEXT("通用单位"))
				&& !Entry.ObjectPath.Contains(TEXT("/Skins/"), ESearchCase::IgnoreCase)))
		{
			continue;
		}
		if (!SelectedTechnologyId.IsNone() && Entry.TechnologyId != SelectedTechnologyId)
		{
			continue;
		}
		if ( !bBrowsingTechnologyLine && !DirectoryFilterString.IsEmpty() && !DirectoryLeafName(Entry.GroupPath).Equals(DirectoryFilterString, ESearchCase::IgnoreCase))
		{
			continue;
		}
		// MassBattleFrame has authored attack range, not a separate vision concept.
		// Passive/static configs remain searchable under the neutral UNIT capability.
		const FString Capability = Entry.bCanAttack ? TEXT("ATK") : (Entry.bCanMove ? TEXT("MOVE") : TEXT("UNIT"));
		const FString Searchable = FString::Printf(
			TEXT("%s %s %s %s %s Range %.0f Move %.0f"),
			*EntryFamilyName, *EntryModelName, *Entry.DisplayName.ToString(), *Entry.ObjectPath, *Capability, Entry.AttackRange, Entry.MoveSpeed);
		if (!SearchString.IsEmpty() && !Searchable.Contains(SearchString, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (SkinVariantList && SelectedEntry
			&& EntryFamilyName == SelectedFamilyName
			&& EntryModelName == SelectedModelName
			&& Entry.FactionId == SelectedEntry->FactionId
			&& !Entry.ObjectPath.Equals(SelectedEntry->ObjectPath, ESearchCase::IgnoreCase)
			&& !AddedVariantPaths.Contains(Entry.ObjectPath))
		{
			AddedVariantPaths.Add(Entry.ObjectPath);
			const FText VariantLabel = Entry.DisplayName;
			AddDirectoryButton(SkinVariantList, Index, VariantLabel, false);
			++SkinVariantCount;
		}
		
			const  FString CategoryKey = TEXT("Category.") + EntryFamilyName;
			            const bool bHasLocalizedCategory = UnitTexts
			                && UnitTexts->GetStringTable()->FindEntry(FTextKey(CategoryKey)).IsValid();
			            const FText CategoryLabel = bHasLocalizedCategory
			                ? FText::FromStringTable(UnitTexts->GetStringTableId(), CategoryKey)
			                : FText::FromString(EntryFamilyName);
			            const FText TechnologyLineLabel = Entry.TechnologyName.IsEmpty()
				? CategoryLabel
				: Entry.TechnologyName;
			const FString TechnologyLineName = TechnologyLineLabel.ToString();
			if (!AddedTechnologyLineNames.Contains(TechnologyLineName))
			{
				AddedTechnologyLineNames.Add(TechnologyLineName);
				AddDirectoryButton(
					TechnologyLineDirectory,
					-1000000 - Index,
					TechnologyLineLabel,
					bBrowsingTechnologyLine && TechnologyLineName == BrowsedTechnologyLine);
			}
			if (bBrowsingTechnologyLine && TechnologyLineName != BrowsedTechnologyLine)
			{
				continue;
			}
			const bool bHasGenericCategory = !EntryFamilyName.IsEmpty()
						&& !EntryFamilyName.StartsWith(TEXT("RTS.UnitClass."));
					const FString UnitGroupId = bHasGenericCategory
						? EntryFamilyName
						: Entry.FactionId.ToString() + TEXT("|") + EntryModelName;
					if (AddedFamilyNames.Contains(UnitGroupId))
					{
						continue;
					}
					AddedFamilyNames.Add(UnitGroupId);
					FString ModelLabel = bHasGenericCategory
						? CategoryLabel.ToString()
						: Entry.DisplayName.ToString();
					if (!bHasGenericCategory && SelectedFactionId.IsNone())
					{
						FString FactionName = Entry.FactionName.ToString();
						FactionName.RemoveFromEnd(TEXT("单位"));
						ModelLabel = FString::Printf(TEXT("%s · %s"), *FactionName, *ModelLabel);
					}
					const FText RowLabel = FText::FromString(ModelLabel);
		UMassBattleGalleryUnitButton* Button = WidgetTree->ConstructWidget<UMassBattleGalleryUnitButton>();
		Button->InitializeForCatalogIndex(Index);
		Button->OnUnitButtonClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::HandleUnitChosen);
		Button->SetToolTipText(RowLabel);
		const bool bSelected = SelectedEntry
			&& EntryFamilyName == SelectedFamilyName
			&& (bHasGenericCategory
				|| (EntryModelName == SelectedModelName
					&& Entry.FactionId == SelectedEntry->FactionId));
		Button->SetBackgroundColor(bSelected ? FLinearColor(0.78f, 0.68f, 0.43f, 1.0f) : FLinearColor::White);

		UTextBlock* RowText = WidgetTree->ConstructWidget<UTextBlock>();
		// Keep the catalog visually quiet: authored unit name when available,
		// otherwise the exact AgentConfig asset filename. Technical fields remain
		// searchable without being repeated in every row.
		RowText->SetText(RowLabel);
		RowText->SetColorAndOpacity(FSlateColor(TextColor));
		RowText->SetAutoWrapText(true);
		SetTextSize(RowText, 13);
		if (UWorld* World = RowText->GetWorld())
		{
			UClass* TextScaleSubsystemClass = FindObject<UClass>(
				nullptr,
				TEXT("/Script/Winyunq.WinyunqTextScaleSubsystem"));
			UObject* TextScaleSubsystem = TextScaleSubsystemClass
				? World->GetSubsystemBase(TextScaleSubsystemClass)
				: nullptr;
			UFunction* RegisterTextFunction = TextScaleSubsystem
				? TextScaleSubsystem->FindFunction(FName(TEXT("RegisterReadableTextBlock")))
				: nullptr;
			FObjectPropertyBase* TextBlockParameter = RegisterTextFunction
				? FindFProperty<FObjectPropertyBase>(RegisterTextFunction, TEXT("TextBlock"))
				: nullptr;
			if (TextScaleSubsystem && RegisterTextFunction && TextBlockParameter)
			{
				FStructOnScope FunctionParameters(RegisterTextFunction);
				TextBlockParameter->SetObjectPropertyValue_InContainer(
					FunctionParameters.GetStructMemory(),
					RowText);
				TextScaleSubsystem->ProcessEvent(
					RegisterTextFunction,
					FunctionParameters.GetStructMemory());
			}
		}
		Button->AddChild(RowText);
		if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(RowText->Slot))
		{
			ButtonSlot->SetPadding(FMargin(GalleryControlPadding));
		 ButtonSlot->SetHorizontalAlignment(HAlign_Fill); }
		if (UScrollBoxSlot* ScrollSlot = Cast<UScrollBoxSlot>(UnitScroll->AddChild(Button)))
		{
			ScrollSlot->SetPadding(FMargin(0.0f, GalleryRowSpacing));
		}
		++VisibleCount;
	}

	if (SameFamilyList)
	{
		SameFamilyList->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (UButton* SameFamilyButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("SameFamilyButton"))))
	{
		SameFamilyButton->SetVisibility(
			SameFamilyCount > 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (SkinVariantList)
	{
		SkinVariantList->SetVisibility(
			SkinVariantCount > 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (SkinVariantHeader)
	{
		SkinVariantHeader->SetText(FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "SkinVariantHeaderCount", "外观变体 · {0}"),
			FText::AsNumber(SkinVariantCount)));
		SkinVariantHeader->SetVisibility(
			SkinVariantCount > 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
		if (UTextBlock* FamilyHeader = Cast<UTextBlock>(
			WidgetTree->FindWidget(TEXT("SameFamilyButtonLabel"))))
		{
			FamilyHeader->SetText(FText::Format(
							NSLOCTEXT("MassBattleUnitGallery", "SameFamilyCount", "同类 · {0}"),
							FText::AsNumber(SameFamilyCount)));
		}
		if (SelectionModeText)
		{
			SelectionModeText->SetText(FText::Format(
				NSLOCTEXT("MassBattleUnitGallery", "GalleryUnitCount", "当前显示 {0} 个单位"),
				FText::AsNumber(VisibleCount)));
		}
}

void UMassBattleUnitGalleryWidget::RebuildBehaviorList()
{
	if (!BehaviorList)
	{
		return;
	}
	BehaviorList->ClearChildren();
	const UMassBattleAgentConfigDataAsset* Unit = Stage ? Stage->GetPrimaryUnit() : nullptr;
	static constexpr EMassBattleGalleryBehavior Behaviors[] = {
		EMassBattleGalleryBehavior::Idle,
		EMassBattleGalleryBehavior::Move,
		EMassBattleGalleryBehavior::Fall,
		EMassBattleGalleryBehavior::Appear,
		EMassBattleGalleryBehavior::Attack,
		EMassBattleGalleryBehavior::Hit,
		EMassBattleGalleryBehavior::Death
	};

	for (const EMassBattleGalleryBehavior Behavior : Behaviors)
	{
		const FAnimData* Data = GetBehaviorData(Unit, Behavior);
		TArray<int32> ValidSlots;
		if (Data)
		{
			for (int32 SlotIndex = 0; SlotIndex < 5; ++SlotIndex)
			{
				if (AnimationHelpers::GetDataFromIndex(*Data, SlotIndex).X >= 0.0f)
				{
					ValidSlots.Add(SlotIndex);
				}
			}
		}

		if (Behavior == EMassBattleGalleryBehavior::Hit
			|| (Behavior == EMassBattleGalleryBehavior::Attack && ValidSlots.IsEmpty()))
		{
			AddBehaviorButton(BehaviorList,
				Behavior == EMassBattleGalleryBehavior::Hit
					? NSLOCTEXT("MassBattleUnitGallery", "ApplyHit", "受击一次")
					: NSLOCTEXT("MassBattleUnitGallery", "IssueAttack", "攻击目标"),
				static_cast<int32>(Behavior) * 100 + 1,
				Stage && Stage->IsBehaviorPreviewActive() && Stage->GetCurrentBehavior() == Behavior);
			continue;
		}
		if (ValidSlots.IsEmpty())
		{
			AddText(BehaviorList,
				NSLOCTEXT("MassBattleUnitGallery", "BehaviorMissing", "未配置"),
				10, MutedTextColor);
			continue;
		}

		UExpandableArea* BehaviorArea = WidgetTree->ConstructWidget<UExpandableArea>(
			UExpandableArea::StaticClass(),
			*FString::Printf(TEXT("BehaviorArea_%d"), static_cast<int32>(Behavior)));
		BehaviorArea->SetIsExpanded(false);
		UVerticalBox* Header = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(),
			*FString::Printf(TEXT("BehaviorHeader_%d"), static_cast<int32>(Behavior)));
		AddText(Header, FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "BehaviorGroupFormat", "{0} · {1} 个动画变体"),
			GetMassBattleGalleryBehaviorText(Behavior),
			FText::AsNumber(ValidSlots.Num())),
			12, TextColor, true);
		const int32 RandomCommand = static_cast<int32>(Behavior) * 100
			+ static_cast<int32>(EMassBattleGalleryPlaybackMode::Random) * 10;
		AddBehaviorButton(Header,
			NSLOCTEXT("MassBattleUnitGallery", "BehaviorRandomDefault", "随机播放"),
			RandomCommand,
			Stage && Stage->IsBehaviorPreviewActive() && Stage->GetCurrentBehavior() == Behavior
				&& Stage->GetCurrentPlaybackMode() == EMassBattleGalleryPlaybackMode::Random);
		BehaviorArea->SetContentForSlot(TEXT("Header"), Header);

		UVerticalBox* Details = WidgetTree->ConstructWidget<UVerticalBox>(
			UVerticalBox::StaticClass(),
			*FString::Printf(TEXT("BehaviorDetails_%d"), static_cast<int32>(Behavior)));
		AddText(Details,
			NSLOCTEXT("MassBattleUnitGallery", "SpecifiedAnimation", "指定动画"),
			10, MutedTextColor);
		for (int32 VariantIndex = 0; VariantIndex < ValidSlots.Num(); ++VariantIndex)
		{
			const int32 SlotIndex = ValidSlots[VariantIndex];
			const int32 EncodedCommand = static_cast<int32>(Behavior) * 100
				+ static_cast<int32>(EMassBattleGalleryPlaybackMode::RepeatOne) * 10
				+ SlotIndex + 1;
			const bool bSelected = Stage
				&& Stage->IsBehaviorPreviewActive()
				&& Stage->GetCurrentBehavior() == Behavior
				&& Stage->GetCurrentPlaybackMode() == EMassBattleGalleryPlaybackMode::RepeatOne
				&& Stage->GetCurrentBehaviorSlot() == SlotIndex;
			AddBehaviorButton(Details, FText::Format(
				NSLOCTEXT("MassBattleUnitGallery", "BehaviorVariantFormat", "{0} {1} · 播放结束后循环"),
				GetMassBattleGalleryBehaviorText(Behavior),
				FText::AsNumber(VariantIndex + 1)),
				EncodedCommand,
				bSelected);
		}

		const int32 SequentialCommand = static_cast<int32>(Behavior) * 100
			+ static_cast<int32>(EMassBattleGalleryPlaybackMode::Sequential) * 10;
		AddBehaviorButton(Details,
			FText::Format(NSLOCTEXT("MassBattleUnitGallery", "BehaviorSequentialFormat", "{0} · 顺序循环全部变体"), GetMassBattleGalleryBehaviorText(Behavior)),
			SequentialCommand,
			Stage && Stage->IsBehaviorPreviewActive() && Stage->GetCurrentBehavior() == Behavior
				&& Stage->GetCurrentPlaybackMode() == EMassBattleGalleryPlaybackMode::Sequential);
		BehaviorArea->SetContentForSlot(TEXT("Body"), Details);
		if (UVerticalBoxSlot* AreaSlot = BehaviorList->AddChildToVerticalBox(BehaviorArea))
		{
			AreaSlot->SetPadding(FMargin(0.0f, GalleryRowSpacing));
		}
	}
}

void UMassBattleUnitGalleryWidget::RefreshDetails()
{
	if (!UnitTitleText || !UnitStatsText)
	{
		return;
	}

	const UMassBattleAgentConfigDataAsset* Primary = Stage ? Stage->GetPrimaryUnit() : nullptr;
	const UMassBattleAgentConfigDataAsset* Secondary = Stage ? Stage->GetSecondaryUnit() : nullptr;
	const bool bGalleryView = Stage && Stage->GetViewMode() == EMassBattleGalleryViewMode::Gallery;
	FText PrimaryGalleryName = ReadableUnitName(Primary) ;
		const UStringTable* UnitTexts = LoadObject<UStringTable>(nullptr,
			TEXT("/Game/UI/HeadUpDisplay/UnitGallery/ST_UnitDescriptions.ST_UnitDescriptions"));
		FString PrimaryCategoryKey ;
	FText PrimaryCategoryName;
	FText PrimaryVariantName;
	bool bFactionNameOverride = false;
	if (bGalleryView && Primary && GetGameInstance())
	{
		if (UMassBattleUnitGallerySubsystem* CatalogSubsystem = GetGameInstance()->GetSubsystem<UMassBattleUnitGallerySubsystem>())
		{
			const int32 PrimaryCatalogIndex = CatalogSubsystem->FindUnitIndexByPath(Primary->GetPathName());
			const TArray<FMassBattleGalleryUnitEntry>& Catalog = CatalogSubsystem->GetCatalog();
			if (Catalog.IsValidIndex(PrimaryCatalogIndex))
			{
				const FMassBattleGalleryUnitEntry& Entry = Catalog[PrimaryCatalogIndex];
				const FString FamilyPath = Entry.FamilyId.ToString();
				FString FamilyName;
				FString ModelKey;
				const bool bHasModelKey = FamilyPath.Split(TEXT("|"), &FamilyName, &ModelKey);
				if (!bHasModelKey)
				{
					FamilyName = FamilyPath;
				}
				if (!FamilyName.IsEmpty() && !FamilyName.StartsWith(TEXT("RTS.UnitClass.")))
				{
					 PrimaryCategoryKey = FamilyName;
										const FString CategoryKey = TEXT("Category.") + FamilyName; PrimaryCategoryName =  UnitTexts && UnitTexts->GetStringTable()->FindEntry(FTextKey(CategoryKey)).IsValid()
											? FText::FromStringTable(UnitTexts->GetStringTableId(), CategoryKey)
											: FText::FromString(FamilyName);
					PrimaryVariantName = Entry.FactionId == FName(TEXT("通用单位"))
						? FText::GetEmpty()
						: Entry.DisplayName;
					 const FString NameKey = TEXT("Name.") + Primary->GetName();
										const bool bAuthoredModelName = UnitTexts && UnitTexts->GetStringTable()->FindEntry(FTextKey(NameKey)).IsValid(); bFactionNameOverride =  bAuthoredModelName || ( !SelectedFactionId.IsNone()
						&& SelectedFactionId != FName(TEXT("通用单位"))
						&& Entry.FactionId == SelectedFactionId
						&& !Entry.DisplayName.IsEmpty( ) );
					PrimaryGalleryName = bFactionNameOverride ? Entry.DisplayName : PrimaryCategoryName;
				}
			}
		}
	}
	UnitTitleText->SetText(bGalleryView
		? PrimaryGalleryName
		: FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "SelectedPair", "{0}\nVS\n{1}"),
			ReadableUnitName(Primary), ReadableUnitName(Secondary)));
	
	if (Primary)
	{
		FNumberFormattingOptions NumberFormat;
		NumberFormat.SetMaximumFractionalDigits(2);
		FText UnitStats = FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "PlayerUnitStats",
				"<Header>作战参数</>\n生命  <Variable>{0}</>\n"
				"攻击力  <Variable>{1}</>\n"
				"射程  <Variable>{2}</> 格\n"
				"攻击间隔  <Variable>{3}</> 秒\n"
				"移动速度  <Variable>{4}</> 格/秒"),
			FText::AsNumber(Primary->Health.Maximum, &NumberFormat),
			FText::AsNumber(Primary->Damage.Damage, &NumberFormat),
			FText::AsNumber(Primary->Attack.Range / 16.0f, &NumberFormat),
			FText::AsNumber(Primary->Attack.DurationPerRound + Primary->Attack.CoolDown, &NumberFormat),
			FText::AsNumber(Primary->Move.XY.MoveSpeed / 16.0f, &NumberFormat));
		if (UnitTexts)
		{
			const FString ArmorKey = TEXT("Armor.") + Primary->GetName();
			const FString ArmorLabelKey = TEXT("Stat.Armor");
			if (UnitTexts->GetStringTable()->FindEntry(FTextKey(ArmorKey)).IsValid()
				&& UnitTexts->GetStringTable()->FindEntry(FTextKey(ArmorLabelKey)).IsValid())
			{
				UnitStats = FText::Format(
					NSLOCTEXT("MassBattleUnitGallery", "UnitStatsWithArmor", "{0}\n{1}  <Variable>{2}</> mm"),
					UnitStats,
					FText::FromStringTable(UnitTexts->GetStringTableId(), ArmorLabelKey),
					FText::FromStringTable(UnitTexts->GetStringTableId(), ArmorKey));
			}
		}
		if (const UStringTable* Descriptions = LoadObject<UStringTable>(nullptr,
			TEXT("/Game/UI/HeadUpDisplay/UnitGallery/ST_UnitDescriptions.ST_UnitDescriptions")))
		{
			 FString DescriptionKey = TEXT("Description.") + Primary->GetName();
						if (!Descriptions->GetStringTable()->FindEntry(FTextKey(DescriptionKey)).IsValid())
						{
							DescriptionKey = PrimaryCategoryKey.IsEmpty()
				? PrimaryGalleryName.ToString() : PrimaryCategoryKey;
			 } if (Descriptions->GetStringTable()->FindEntry(FTextKey(DescriptionKey)).IsValid())
			{
				UnitStats = FText::Format(
					NSLOCTEXT("MassBattleUnitGallery", "UnitDescriptionAndStats", "{1}\n\n<Header>装备简介</>\n{0}"),
					FText::FromStringTable(Descriptions->GetStringTableId(), DescriptionKey), UnitStats);
			}
		}
		if (!PrimaryCategoryName.IsEmpty() && !PrimaryVariantName.IsEmpty())
		{
			const FText IdentityText = bFactionNameOverride
				? FText::Format(NSLOCTEXT("MassBattleUnitGallery", "GenericCategoryIdentity", "类别  <Variable>{0}</>"), PrimaryCategoryName)
				: FText::Format(NSLOCTEXT("MassBattleUnitGallery", "VariantIdentity", "具体型号  <Variable>{0}</>"), PrimaryVariantName);
			UnitStatsText->SetText(FText::Format(
				NSLOCTEXT("MassBattleUnitGallery", "UnitStatsWithIdentity", "{0}\n\n{1}"),
				IdentityText, UnitStats));
		}
		else
		{
			UnitStatsText->SetText(UnitStats);
		}
	}
	else
	{
		UnitStatsText->SetText(NSLOCTEXT("MassBattleUnitGallery", "NoStats", "从左侧选择单位。"));
	}
	
	if (URTSTooltipWidget* Details = Cast<URTSTooltipWidget>(GetWidgetFromName(TEXT("SelectedUnitDetails"))))
	{
		FRTSCommandState DetailState;
		if (Primary)
		{
			const FRTSMassUnitTypeProtocol* Protocol = RTSUnitTypeProtocol::FindByNetworkKeyOrSubType(
				RTSUnitTypeProtocol::GetSettings(), FName(*Primary->GetPathName()), Primary->SubType.Index);
			if (Protocol)
			{
				if (URTSCommandButton* ProductionCommand = Protocol->ProductionCommand.LoadSynchronous())
				{
					DetailState = ProductionCommand->GetCommandStateForContext(this, nullptr);
				}
			}
		}
		DetailState.Description = UnitStatsText->GetText();
		DetailState.StatusDescription = FText::GetEmpty();
		DetailState.RequirementDescription = FText::GetEmpty();
		Details->SetTooltipContent(NSLOCTEXT("MassBattleUnitGallery", "ProductionAndAttributes", "生产与属性"), DetailState, nullptr);
	}

	if (SwapButton)
	{
		SwapButton->SetIsEnabled(!bGalleryView);
	}
	if (GalleryViewButton)
	{
		GalleryViewButton->SetBackgroundColor(bGalleryView ? AccentColor : FLinearColor(0.14f, 0.17f, 0.19f, 1.0f));
	}
	if (LaboratoryViewButton)
	{
		LaboratoryViewButton->SetBackgroundColor(!bGalleryView ? AccentColor : FLinearColor(0.14f, 0.17f, 0.19f, 1.0f));
	}
	if (SecondaryModeButton)
	{
		SecondaryModeButton->SetIsEnabled(!bGalleryView);
	}
	if (bGalleryView && BrowserMode == EMassBattleGalleryBrowserMode::SecondaryUnit)
	{
		SetBrowserMode(EMassBattleGalleryBrowserMode::PrimaryUnit);
	}
	if (StatusText)
	{
		StatusText->SetText(FText::GetEmpty());
	}
}

void UMassBattleUnitGalleryWidget::BindStage()
{
	if (Stage)
	{
		Stage->OnStageChanged.AddUniqueDynamic(this, &UMassBattleUnitGalleryWidget::HandleStageChanged);
		Stage->OnStatusChanged.AddUniqueDynamic(this, &UMassBattleUnitGalleryWidget::HandleStatusChanged);
	}
}

void UMassBattleUnitGalleryWidget::UnbindStage()
{
	if (Stage)
	{
		Stage->OnStageChanged.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::HandleStageChanged);
		Stage->OnStatusChanged.RemoveDynamic(this, &UMassBattleUnitGalleryWidget::HandleStatusChanged);
	}
}

void UMassBattleUnitGalleryWidget::SetBrowserMode(const EMassBattleGalleryBrowserMode NewMode)
{
	BrowserMode = NewMode;
	if (PrimaryModeButton)
	{
		PrimaryModeButton->SetBackgroundColor(
			BrowserMode == EMassBattleGalleryBrowserMode::PrimaryUnit ? AccentColor : FLinearColor(0.14f, 0.17f, 0.19f, 1.0f));
	}
	if (SecondaryModeButton)
	{
		SecondaryModeButton->SetBackgroundColor(
			BrowserMode == EMassBattleGalleryBrowserMode::SecondaryUnit ? AccentColor : FLinearColor(0.14f, 0.17f, 0.19f, 1.0f));
	}
	RebuildCatalogList();
}

void UMassBattleUnitGalleryWidget::HandleUnitChosen(const int32 CatalogIndex)
{
	if (CatalogIndex < 0)
	{
		bDirectoryButtonsInitialized = false;
		if (DirectoryFilterString.StartsWith(TEXT("GalleryTechnologyLine=")))
		{
			DirectoryFilterString.Reset();
		}
	}
	if (CatalogIndex == -999999)
	{
		if (DirectoryFilterString.StartsWith(TEXT("GalleryTechnologyLine=")))
		{
			DirectoryFilterString.Reset();
		}
		RebuildCatalogList();
		return;
	}
	if (CatalogIndex <= -1000000)
	{
		if (!GetGameInstance())
		{
			return;
		}
		UMassBattleUnitGallerySubsystem* CatalogSubsystem = GetGameInstance()->GetSubsystem<UMassBattleUnitGallerySubsystem>();
		const int32 CatalogEntryIndex = -1000000 - CatalogIndex;
		if (!CatalogSubsystem || !CatalogSubsystem->GetCatalog().IsValidIndex(CatalogEntryIndex))
		{
			return;
		}
		const FMassBattleGalleryUnitEntry& Entry = CatalogSubsystem->GetCatalog()[CatalogEntryIndex];
		FString FamilyPath = Entry.FamilyId.ToString();
		FString FamilyName;
		FString ModelName;
		if (!FamilyPath.Split(TEXT("|"), &FamilyName, &ModelName))
		{
			FamilyName = FamilyPath;
		}
		const FText TechnologyLineLabel = Entry.TechnologyName.IsEmpty()
			? FText::FromString(FamilyName)
			: Entry.TechnologyName;
		const FString TechnologyLineName = TechnologyLineLabel.ToString();
		if (TechnologyLineName.IsEmpty())
		{
			return;
		}
		DirectoryFilterString = FString(TEXT("GalleryTechnologyLine=")) + TechnologyLineName;
		RebuildCatalogList();
		return;
	}
		if (CatalogIndex <= -2000 && CatalogIndex >= -2004)
		{
			switch (-2000 - CatalogIndex)
			{
			case 0: SelectedTechnologyId = FName(TEXT("RTS.Production.Barracks")); break;
			case 1: SelectedTechnologyId = FName(TEXT("RTS.Production.TankFactory")); break;
			case 2: SelectedTechnologyId = FName(TEXT("RTS.Production.VehicleFactory")); break;
			case 3: SelectedTechnologyId = FName(TEXT("RTS.Production.Airfield")); break;
			case 4: SelectedTechnologyId = FName(TEXT("RTS.Production.Shipyard")); break;
			default: return;
			}
			RebuildCatalogList();
			return;
		}
		if (CatalogIndex <= -1000)
		{
			const int32 FactionIndex = -1000 - CatalogIndex;
			const TArray<TPair<FName, FText>>& FactionOptions = GetFactionDirectoryOptions();
			if (!FactionOptions.IsValidIndex(FactionIndex))
			{
				return;
			}
			SelectedFactionId = FactionOptions[FactionIndex].Key;
			RebuildCatalogList();
			return;
		}
	if (CatalogIndex < 0)
	{
		if (CatalogIndex == INDEX_NONE)
		{
			SelectedTechnologyId = NAME_None;
		}
		else
		{
			const int32 CategoryIndex = -CatalogIndex - 2;
			const TArray<TPair<FName, FText>> Categories = GetTechnologyCategoryOptions();
			if (!Categories.IsValidIndex(CategoryIndex))
			{
				return;
			}
			SelectedTechnologyId = Categories[CategoryIndex].Key;
		}
		RebuildCatalogList();
		return;
	}
	if (!Stage || !GetGameInstance())
	{
		return;
	}
	UMassBattleUnitGallerySubsystem* CatalogSubsystem = GetGameInstance()->GetSubsystem<UMassBattleUnitGallerySubsystem>();
	if (!CatalogSubsystem || !CatalogSubsystem->GetCatalog().IsValidIndex(CatalogIndex))
	{
		return;
	}
	UMassBattleAgentConfigDataAsset* Unit = CatalogSubsystem->GetCatalog()[CatalogIndex].Unit.LoadSynchronous();
	if (Stage->GetViewMode() == EMassBattleGalleryViewMode::Gallery
		|| BrowserMode == EMassBattleGalleryBrowserMode::PrimaryUnit)
	{
		Stage->SetPrimaryUnit(Unit);
	}
	else
	{
		Stage->SetSecondaryUnit(Unit);
	}
}

void UMassBattleUnitGalleryWidget::HandleSearchChanged(const FText& Text)
{
	SearchString = Text.ToString().TrimStartAndEnd();
	RebuildCatalogList();
}

void UMassBattleUnitGalleryWidget::HandleDirectoryChanged(
	const FString SelectedItem,
	const ESelectInfo::Type /*SelectionType*/)
{
	if (bRefreshingDirectoryOptions)
	{
		return;
	}
	DirectoryFilterString = SelectedItem.Equals(AllDirectoriesOption(), ESearchCase::CaseSensitive)
		? FString()
		: SelectedItem.TrimStartAndEnd();
	RebuildCatalogList();
}

void UMassBattleUnitGalleryWidget::HandleBehaviorCommand(const int32 EncodedCommand)
{
	if (!Stage || EncodedCommand < 0)
	{
		return;
	}
	const int32 BehaviorValue = FMath::Clamp(
		EncodedCommand / 100,
		static_cast<int32>(EMassBattleGalleryBehavior::Idle),
		static_cast<int32>(EMassBattleGalleryBehavior::Other));
	const int32 Remainder = EncodedCommand % 100;
	const int32 PlaybackValue = FMath::Clamp(
		Remainder / 10,
		static_cast<int32>(EMassBattleGalleryPlaybackMode::RepeatOne),
		static_cast<int32>(EMassBattleGalleryPlaybackMode::Random));
	const int32 SlotIndex = Remainder % 10 - 1;
	Stage->PlayBehavior(
		static_cast<EMassBattleGalleryBehavior>(BehaviorValue),
		SlotIndex,
		static_cast<EMassBattleGalleryPlaybackMode>(PlaybackValue));
}

void UMassBattleUnitGalleryWidget::HandleStageChanged()
{
	RebuildCatalogList();
	RebuildBehaviorList();
	RefreshDetails();
}

void UMassBattleUnitGalleryWidget::HandleStatusChanged(const FText& Status)
{
	if (StatusText)
	{
		StatusText->SetText(Status);
	}
}

void UMassBattleUnitGalleryWidget::SelectPrimaryMode() { SetBrowserMode(EMassBattleGalleryBrowserMode::PrimaryUnit); }
void UMassBattleUnitGalleryWidget::SelectSecondaryMode()
{
	if (!Stage || Stage->GetViewMode() == EMassBattleGalleryViewMode::Laboratory)
	{
		SetBrowserMode(EMassBattleGalleryBrowserMode::SecondaryUnit);
	}
}
void UMassBattleUnitGalleryWidget::SelectGalleryView()
{
	SetBrowserMode(EMassBattleGalleryBrowserMode::PrimaryUnit);
	if (Stage) Stage->SetViewMode(EMassBattleGalleryViewMode::Gallery);
}
void UMassBattleUnitGalleryWidget::SelectLaboratoryView()
{
	if (Stage) Stage->SetViewMode(EMassBattleGalleryViewMode::Laboratory);
}
void UMassBattleUnitGalleryWidget::RefreshProjectCatalog()
{
	if (GetGameInstance())
	{
		if (UMassBattleUnitGallerySubsystem* CatalogSubsystem = GetGameInstance()->GetSubsystem<UMassBattleUnitGallerySubsystem>())
		{
			CatalogSubsystem->RefreshCatalog(true);
		}
	}
	RebuildCatalogList();
	RebuildBehaviorList();
	RefreshDetails();
}
void UMassBattleUnitGalleryWidget::ResetStage() { if (Stage) Stage->RebuildStage(); }
void UMassBattleUnitGalleryWidget::SwapUnits() { if (Stage) Stage->SwapUnits(); }
void UMassBattleUnitGalleryWidget::ReturnToMainPage()
{
	UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/Map/Initialization")));
}

const TArray<TPair<FName, FText>>& UMassBattleUnitGalleryWidget::GetFactionDirectoryOptions() const
{
	static const TArray<TPair<FName, FText>> Options = {
		TPair<FName, FText>(NAME_None, NSLOCTEXT("MassBattleUnitGallery", "FactionDefault", "默认 · 全部")),
		TPair<FName, FText>(FName(TEXT("英国单位")), NSLOCTEXT("MassBattleUnitGallery", "FactionBritain", "英国")),
		TPair<FName, FText>(FName(TEXT("法国单位")), NSLOCTEXT("MassBattleUnitGallery", "FactionFrance", "法国")),
		TPair<FName, FText>(FName(TEXT("德国单位")), NSLOCTEXT("MassBattleUnitGallery", "FactionGermany", "德国")),
		TPair<FName, FText>(FName(TEXT("日本单位")), NSLOCTEXT("MassBattleUnitGallery", "FactionJapan", "日本")),
		TPair<FName, FText>(FName(TEXT("通用单位")), NSLOCTEXT("MassBattleUnitGallery", "FactionGeneral", "通用")),
		TPair<FName, FText>(FName(TEXT("美国单位")), NSLOCTEXT("MassBattleUnitGallery", "FactionUnitedStates", "美国")),
		TPair<FName, FText>(FName(TEXT("苏联单位")), NSLOCTEXT("MassBattleUnitGallery", "FactionSoviet", "苏联")),
		TPair<FName, FText>(FName(TEXT("中国单位")), NSLOCTEXT("MassBattleUnitGallery", "FactionChina", "中国")),
		TPair<FName, FText>(FName(TEXT("意大利单位")), NSLOCTEXT("MassBattleUnitGallery", "FactionItaly", "意大利"))
	};
	return Options;
}

TArray<TPair<FName, FText>> UMassBattleUnitGalleryWidget::GetTechnologyCategoryOptions() const
{
	TArray<TPair<FName, FText>> Categories;
	FModuleManager::Get().LoadModule(FName(TEXT("RTSTechnologySystem")));
	UClass* TechnologyComponentClass = FindObject<UClass>(
		nullptr,
		TEXT("/Script/RTSTechnologySystem.RTSTechnologyComponent"));
	APlayerState* PlayerState = GetOwningPlayerState();
	UActorComponent* TechnologyComponent = PlayerState && TechnologyComponentClass
		? PlayerState->GetComponentByClass(TechnologyComponentClass)
		: nullptr;
	UFunction* GetTreeFunction = TechnologyComponent
		? TechnologyComponent->FindFunction(FName(TEXT("GetTechnologyTree")))
		: nullptr;
	FObjectPropertyBase* ReturnProperty = GetTreeFunction
		? CastField<FObjectPropertyBase>(GetTreeFunction->GetReturnProperty())
		: nullptr;
	if (!TechnologyComponent || !GetTreeFunction || !ReturnProperty)
	{
		return Categories;
	}

	FStructOnScope FunctionParameters(GetTreeFunction);
	TechnologyComponent->ProcessEvent(GetTreeFunction, FunctionParameters.GetStructMemory());
	UObject* TechnologyTree = ReturnProperty->GetObjectPropertyValue_InContainer(
		FunctionParameters.GetStructMemory());
	FMapProperty* BranchNamesProperty = TechnologyTree
		? FindFProperty<FMapProperty>(TechnologyTree->GetClass(), TEXT("BranchDisplayNames"))
		: nullptr;
	FNameProperty* BranchIdProperty = BranchNamesProperty
		? CastField<FNameProperty>(BranchNamesProperty->KeyProp)
		: nullptr;
	FTextProperty* BranchNameProperty = BranchNamesProperty
		? CastField<FTextProperty>(BranchNamesProperty->ValueProp)
		: nullptr;
	if (!BranchNamesProperty || !BranchIdProperty || !BranchNameProperty)
	{
		return Categories;
	}

	FScriptMapHelper BranchNames(BranchNamesProperty,
		BranchNamesProperty->ContainerPtrToValuePtr<void>(TechnologyTree));
	for (int32 Index = 0; Index < BranchNames.GetMaxIndex(); ++Index)
	{
		if (!BranchNames.IsValidIndex(Index))
		{
			continue;
		}
		const FName BranchId = BranchIdProperty->GetPropertyValue(BranchNames.GetKeyPtr(Index));
		FText BranchName = BranchNameProperty->GetPropertyValue(BranchNames.GetValuePtr(Index));
		if (BranchName.IsEmpty())
		{
			BranchName = FText::FromName(BranchId);
		}
		Categories.Emplace(BranchId, BranchName);
	}
	Categories.Sort([](const TPair<FName, FText>& Left, const TPair<FName, FText>& Right)
	{
		const FString LeftName = Left.Value.ToString();
		const FString RightName = Right.Value.ToString();
		return LeftName == RightName
			? Left.Key.LexicalLess(Right.Key)
			: LeftName < RightName;
	});
	return Categories;
}

void UMassBattleUnitGalleryWidget::AddDirectoryButton(
	UScrollBox* Parent,
	const int32 CatalogIndex,
	const FText& Label,
	const bool bSelected)
{
	if (!Parent || !WidgetTree)
	{
		return;
	}
	UMassBattleGalleryUnitButton* Button = WidgetTree->ConstructWidget<UMassBattleGalleryUnitButton>();
	Button->InitializeForCatalogIndex(CatalogIndex);
	Button->OnUnitButtonClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::HandleUnitChosen);
	Button->SetToolTipText(Label);
	Button->SetBackgroundColor(bSelected ? FLinearColor(0.78f, 0.68f, 0.43f, 1.0f) : FLinearColor::White);
	UTextBlock* ButtonText = WidgetTree->ConstructWidget<UTextBlock>();
	ButtonText->SetText(Label);
	ButtonText->SetColorAndOpacity(FSlateColor(FLinearColor(0.80f, 0.78f, 0.68f, 1.0f)));
	ButtonText->SetAutoWrapText(Parent->GetOrientation() == Orient_Vertical);
	SetTextSize(ButtonText, 13);
	if (UWorld* World = ButtonText->GetWorld())
	{
		UClass* TextScaleSubsystemClass = FindObject<UClass>(
			nullptr,
			TEXT("/Script/Winyunq.WinyunqTextScaleSubsystem"));
		UObject* TextScaleSubsystem = TextScaleSubsystemClass
			? World->GetSubsystemBase(TextScaleSubsystemClass)
			: nullptr;
		UFunction* RegisterTextFunction = TextScaleSubsystem
			? TextScaleSubsystem->FindFunction(FName(TEXT("RegisterReadableTextBlock")))
			: nullptr;
		FObjectPropertyBase* TextBlockParameter = RegisterTextFunction
			? FindFProperty<FObjectPropertyBase>(RegisterTextFunction, TEXT("TextBlock"))
			: nullptr;
		if (TextScaleSubsystem && RegisterTextFunction && TextBlockParameter)
		{
			FStructOnScope FunctionParameters(RegisterTextFunction);
			TextBlockParameter->SetObjectPropertyValue_InContainer(
				FunctionParameters.GetStructMemory(),
				ButtonText);
			TextScaleSubsystem->ProcessEvent(
				RegisterTextFunction,
				FunctionParameters.GetStructMemory());
		}
	}
	Button->AddChild(ButtonText);
	if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(ButtonText->Slot))
	{
		ButtonSlot->SetPadding(FMargin(GalleryControlPadding));
	 ButtonSlot->SetHorizontalAlignment(HAlign_Center);
	 ButtonSlot->SetVerticalAlignment(VAlign_Center);
	 ButtonText->SetJustification(ETextJustify::Center); }
	if (UScrollBoxSlot* ScrollSlot = Cast<UScrollBoxSlot>(Parent->AddChild(Button)))
	{
		ScrollSlot->SetPadding(FMargin(GalleryRowSpacing, 0.0f, GalleryRowSpacing, 0.0f));
	}
}

void UMassBattleUnitGalleryWidget::RebuildTechnologyDirectory()
{
	UScrollBox* TechnologyDirectory = Cast<UScrollBox>(
			WidgetTree->FindWidget(TEXT("TechnologyDirectoryItems")));
		if (!TechnologyDirectory)
		{
			return;
		}
		TechnologyDirectory->SetOrientation(Orient_Horizontal);
		TechnologyDirectory->ClearChildren();
		AddDirectoryButton(
			TechnologyDirectory,
			INDEX_NONE,
			NSLOCTEXT("MassBattleUnitGallery", "ProductionAll", "全部"),
			SelectedTechnologyId.IsNone());
		AddDirectoryButton(
			TechnologyDirectory,
			-2000,
			NSLOCTEXT("MassBattleUnitGallery", "ProductionBarracks", "兵营"),
			SelectedTechnologyId == FName(TEXT("RTS.Production.Barracks")));
		AddDirectoryButton(
			TechnologyDirectory,
			-2001,
			NSLOCTEXT("MassBattleUnitGallery", "ProductionTanks", "坦克工厂"),
			SelectedTechnologyId == FName(TEXT("RTS.Production.TankFactory")));
		AddDirectoryButton(
			TechnologyDirectory,
			-2002,
			NSLOCTEXT("MassBattleUnitGallery", "ProductionVehicleFactory", "战车工厂"),
			SelectedTechnologyId == FName(TEXT("RTS.Production.VehicleFactory")));
		AddDirectoryButton(
			TechnologyDirectory,
			-2003,
			NSLOCTEXT("MassBattleUnitGallery", "ProductionAirfield", "机场"),
			SelectedTechnologyId == FName(TEXT("RTS.Production.Airfield")));
		AddDirectoryButton(
			TechnologyDirectory,
			-2004,
			NSLOCTEXT("MassBattleUnitGallery", "ProductionShipyard", "船坞"),
			SelectedTechnologyId == FName(TEXT("RTS.Production.Shipyard")));
}
