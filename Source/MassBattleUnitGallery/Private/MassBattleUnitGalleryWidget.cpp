#include "MassBattleUnitGalleryWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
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
#include "UObject/UnrealType.h"

namespace
{
	const FLinearColor PanelColor(0.025f, 0.04f, 0.055f, 0.94f);
	const FLinearColor AccentColor(0.18f, 0.70f, 0.78f, 1.0f);
	const FLinearColor TextColor(0.90f, 0.94f, 0.96f, 1.0f);
	const FLinearColor MutedTextColor(0.55f, 0.64f, 0.69f, 1.0f);
	constexpr int32 GalleryFontSize = 64;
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

	void SetTextSize(UTextBlock* TextBlock, const int32 /*RequestedFontSize*/)
	{
		FSlateFontInfo Font = TextBlock->GetFont();
		Font.Size = GalleryFontSize;
		TextBlock->SetFont(Font);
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
			SetTextSize(TextBlock, GalleryFontSize);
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
				DirectoryFont->Size = GalleryFontSize;
			}
		}
	}
	if (UEditableTextBox* EditableText = Cast<UEditableTextBox>(WidgetTree->FindWidget(TEXT("UnitSearch"))))
	{
		FEditableTextBoxStyle SearchStyle = EditableText->GetWidgetStyle();
		FSlateFontInfo SearchFont = SearchStyle.TextStyle.Font;
		SearchFont.Size = GalleryFontSize;
		SearchStyle.SetFont(SearchFont);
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
	BindStage();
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
	FSlateFontInfo SearchFont = SearchStyle.TextStyle.Font;
	SearchFont.Size = GalleryFontSize;
	SearchStyle.SetFont(SearchFont);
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
	CatalogSubsystem->RefreshCatalog();
	UnitScroll->ClearChildren();
	int32 VisibleCount = 0;

	const TArray<FMassBattleGalleryUnitEntry>& Catalog = CatalogSubsystem->GetCatalog();
	RefreshDirectoryFilterOptions(Catalog);
	const bool bGalleryView = Stage && Stage->GetViewMode() == EMassBattleGalleryViewMode::Gallery;
	const bool bSelectingPrimary = bGalleryView || BrowserMode == EMassBattleGalleryBrowserMode::PrimaryUnit;
	const UMassBattleAgentConfigDataAsset* SelectedUnit = Stage
		? (bSelectingPrimary ? Stage->GetPrimaryUnit() : Stage->GetSecondaryUnit())
		: nullptr;
	for (int32 Index = 0; Index < Catalog.Num(); ++Index)
	{
		const FMassBattleGalleryUnitEntry& Entry = Catalog[Index];
		if (!DirectoryFilterString.IsEmpty()
			&& !DirectoryLeafName(Entry.GroupPath).Equals(DirectoryFilterString, ESearchCase::IgnoreCase))
		{
			continue;
		}
		// MassBattleFrame has authored attack range, not a separate vision concept.
		// Passive/static configs remain searchable under the neutral UNIT capability.
		const FString Capability = Entry.bCanAttack ? TEXT("ATK") : (Entry.bCanMove ? TEXT("MOVE") : TEXT("UNIT"));
		const FString Searchable = FString::Printf(
			TEXT("%s %s %s Range %.0f Move %.0f"),
			*Entry.DisplayName.ToString(), *Entry.ObjectPath, *Capability, Entry.AttackRange, Entry.MoveSpeed);
		if (!SearchString.IsEmpty() && !Searchable.Contains(SearchString, ESearchCase::IgnoreCase))
		{
			continue;
		}

		UMassBattleGalleryUnitButton* Button = WidgetTree->ConstructWidget<UMassBattleGalleryUnitButton>();
		Button->InitializeForCatalogIndex(Index);
		Button->OnUnitButtonClicked.AddDynamic(this, &UMassBattleUnitGalleryWidget::HandleUnitChosen);
		Button->SetToolTipText(FText::FromString(Entry.ObjectPath));
		const bool bSelected = SelectedUnit && SelectedUnit->GetPathName().Equals(Entry.ObjectPath, ESearchCase::IgnoreCase);
		Button->SetBackgroundColor(bSelected ? AccentColor : FLinearColor(0.08f, 0.11f, 0.13f, 0.92f));

		UTextBlock* RowText = WidgetTree->ConstructWidget<UTextBlock>();
		// Keep the catalog visually quiet: authored unit name when available,
		// otherwise the exact AgentConfig asset filename. Technical fields remain
		// searchable without being repeated in every row.
		RowText->SetText(Entry.DisplayName);
		RowText->SetColorAndOpacity(FSlateColor(TextColor));
		RowText->SetAutoWrapText(true);
		SetTextSize(RowText, 13);
		Button->AddChild(RowText);
		if (UButtonSlot* ButtonSlot = Cast<UButtonSlot>(RowText->Slot))
		{
			ButtonSlot->SetPadding(FMargin(GalleryControlPadding));
		}
		if (UScrollBoxSlot* ScrollSlot = Cast<UScrollBoxSlot>(UnitScroll->AddChild(Button)))
		{
			ScrollSlot->SetPadding(FMargin(0.0f, GalleryRowSpacing));
		}
		++VisibleCount;
	}

	if (SelectionModeText)
	{
		SelectionModeText->SetText(FText::Format(
			bGalleryView
				? NSLOCTEXT("MassBattleUnitGallery", "SelectingGalleryUnit", "图鉴模式：选择居中展示单位；前方使用专用隐形沙袋 · {0} 个 AgentConfig")
				: (bSelectingPrimary
				? NSLOCTEXT("MassBattleUnitGallery", "SelectingPrimary", "正在选择主单位 · 自动收录 {0} 个 AgentConfig")
				: NSLOCTEXT("MassBattleUnitGallery", "SelectingSecondary", "正在选择沙袋 / 目标单位 · 自动收录 {0} 个 AgentConfig")),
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
		EMassBattleGalleryBehavior::Death,
		EMassBattleGalleryBehavior::Other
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

		AddText(BehaviorList, FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "BehaviorGroupFormat", "{0} · {1} 个动画变体"),
			GetMassBattleGalleryBehaviorText(Behavior),
			FText::AsNumber(ValidSlots.Num())),
			12, ValidSlots.IsEmpty() ? MutedTextColor : TextColor, true);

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
			AddBehaviorButton(BehaviorList, FText::Format(
				NSLOCTEXT("MassBattleUnitGallery", "BehaviorVariantFormat", "{0} {1} · 播放结束后循环"),
				GetMassBattleGalleryBehaviorText(Behavior),
				FText::AsNumber(VariantIndex + 1)),
				EncodedCommand,
				bSelected);
		}

		const int32 SequentialCommand = static_cast<int32>(Behavior) * 100
			+ static_cast<int32>(EMassBattleGalleryPlaybackMode::Sequential) * 10;
		const int32 RandomCommand = static_cast<int32>(Behavior) * 100
			+ static_cast<int32>(EMassBattleGalleryPlaybackMode::Random) * 10;
		AddBehaviorButton(BehaviorList,
			FText::Format(NSLOCTEXT("MassBattleUnitGallery", "BehaviorSequentialFormat", "{0} · 顺序循环全部变体"), GetMassBattleGalleryBehaviorText(Behavior)),
			SequentialCommand,
			Stage && Stage->IsBehaviorPreviewActive() && Stage->GetCurrentBehavior() == Behavior
				&& Stage->GetCurrentPlaybackMode() == EMassBattleGalleryPlaybackMode::Sequential);
		AddBehaviorButton(BehaviorList,
			FText::Format(NSLOCTEXT("MassBattleUnitGallery", "BehaviorRandomFormat", "{0} · 随机循环全部变体"), GetMassBattleGalleryBehaviorText(Behavior)),
			RandomCommand,
			Stage && Stage->IsBehaviorPreviewActive() && Stage->GetCurrentBehavior() == Behavior
				&& Stage->GetCurrentPlaybackMode() == EMassBattleGalleryPlaybackMode::Random);
	}
}

void UMassBattleUnitGalleryWidget::RefreshDetails()
{
	if (!UnitTitleText || !UnitStatsText || !StatusText)
	{
		return;
	}

	const UMassBattleAgentConfigDataAsset* Primary = Stage ? Stage->GetPrimaryUnit() : nullptr;
	const UMassBattleAgentConfigDataAsset* Secondary = Stage ? Stage->GetSecondaryUnit() : nullptr;
	const bool bGalleryView = Stage && Stage->GetViewMode() == EMassBattleGalleryViewMode::Gallery;
	UnitTitleText->SetText(bGalleryView
		? ReadableUnitName(Primary)
		: FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "SelectedPair", "{0}\nVS\n{1}"),
			ReadableUnitName(Primary), ReadableUnitName(Secondary)));

	if (Primary)
	{
		const FText CurrentStateText = Stage && Stage->IsBehaviorPreviewActive()
			? FText::Format(
				NSLOCTEXT("MassBattleUnitGallery", "CurrentBehaviorFormat", "{0} {1} · {2}"),
				GetMassBattleGalleryBehaviorText(Stage->GetCurrentBehavior()),
				FText::AsNumber(Stage->GetCurrentBehaviorSlot() + 1),
				GetMassBattleGalleryPlaybackModeText(Stage->GetCurrentPlaybackMode()))
			: GetMassBattleGalleryActionText(Stage ? Stage->GetCurrentAction() : EMassBattleGalleryAction::Idle);
		UnitStatsText->SetText(FText::Format(
			NSLOCTEXT("MassBattleUnitGallery", "UnitStatsFormat",
				"射程  {0} uu\n"
				"单位距离  {1} uu\n"
				"伤害  {2}\n"
				"生命  {3}\n"
				"移动速度  {4} uu/s\n"
				"投射物  {5} · 特效  {6} · 音效  {7}\n"
				"当前状态  {8}"),
			FText::AsNumber(FMath::RoundToInt(Primary->Attack.Range)),
			FText::AsNumber(FMath::RoundToInt(Stage ? Stage->GetCurrentUnitDistance() : 0.0f)),
			FText::AsNumber(Primary->Damage.Damage),
			FText::AsNumber(Primary->Health.Maximum),
			FText::AsNumber(FMath::RoundToInt(Primary->Move.XY.MoveSpeed)),
			FText::AsNumber(Primary->Attack.SpawnProjectile.Num()),
			FText::AsNumber(Primary->Attack.SpawnFx.Num()),
			FText::AsNumber(Primary->Attack.PlaySound.Num()),
			CurrentStateText));
	}
	else
	{
		UnitStatsText->SetText(NSLOCTEXT("MassBattleUnitGallery", "NoStats", "从左侧选择单位。"));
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
	StatusText->SetText(Stage ? Stage->GetStatusText() : NSLOCTEXT("MassBattleUnitGallery", "WaitingForStage", "正在等待 MassBattleFrame 图鉴控制器…"));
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
	if (!Stage || !GetGameInstance())
	{
		return;
	}
	UMassBattleUnitGallerySubsystem* CatalogSubsystem = GetGameInstance()->GetSubsystem<UMassBattleUnitGallerySubsystem>();
	if (!CatalogSubsystem)
	{
		return;
	}

	if (!CatalogSubsystem->GetCatalog().IsValidIndex(CatalogIndex))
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
