#include "MassBattleUnitGalleryWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"

void UMassBattleGalleryDirectoryAction::Select()
{
	if (UMassBattleUnitGalleryWidget* Gallery = GetTypedOuter<UMassBattleUnitGalleryWidget>())
	{
		Gallery->HandleUnitChosen(Command);
	}
}

void UMassBattleGalleryUnitButton::ShowEntry(const int32 InCatalogIndex, const FText& Label, const bool bSelected)
{
	// A different faction can supply the same family row. Only its payload changes.
	CatalogIndex = InCatalogIndex;
	if (UTextBlock* Text = Cast<UTextBlock>(GetContent()))
	{
		if (!Text->GetText().EqualTo(Label))
		{
			Text->SetText(Label);
			SetToolTipText(Label);
		}
	}
	SetBackgroundColor(bSelected ? FLinearColor(0.78f, 0.68f, 0.43f, 1.0f) : FLinearColor::White);
	SetVisibility(ESlateVisibility::Visible);
}

void UMassBattleUnitGalleryWidget::BindDirectoryButton(
	UScrollBox* Parent, const int32 SlotIndex, const int32 Command, const FText& Label, const bool bSelected)
{
	if (!Parent)
	{
		return;
	}
	// The adaptive project widget already contains the faction and production buttons.
	// Only the native fallback needs a new row for a missing slot.
	UButton* Button = Cast<UButton>(Parent->GetChildAt(SlotIndex));
	if (!Button)
	{
		AddDirectoryButton(Parent, Command, Label, bSelected);
		return;
	}
	if (UMassBattleGalleryUnitButton* Dynamic = Cast<UMassBattleGalleryUnitButton>(Button))
	{
		Dynamic->ShowEntry(Command, Label, bSelected);
		return;
	}
	if (!bDirectoryButtonsInitialized)
	{
		UMassBattleGalleryDirectoryAction* Action = NewObject<UMassBattleGalleryDirectoryAction>(this);
		Action->Command = Command;
		DirectoryActions.Add(Action);
		Button->OnClicked.AddUniqueDynamic(Action, &UMassBattleGalleryDirectoryAction::Select);
		if (UTextBlock* Text = Cast<UTextBlock>(Button->GetContent()))
		{
			Text->SetText(Label);
			Text->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
	}
	Button->SetBackgroundColor(bSelected ? FLinearColor(0.78f, 0.68f, 0.43f, 1.0f) : FLinearColor::White);
}

void UMassBattleUnitGalleryWidget::PrepareCatalogButtons(
	const TArray<FMassBattleGalleryUnitEntry>& Catalog, const int32 LargestFamilySize)
{
	const auto ReserveRows = [this](UScrollBox* Parent, auto& Buttons, const int32 Count)
	{
		if (!Parent)
		{
			return;
		}
		Buttons.Reserve(Count);
		while (Buttons.Num() < Count)
		{
			Buttons.Add(AddDirectoryButton(Parent, INDEX_NONE, FText::GetEmpty(), false));
		}
	};
	int32 UnitCount = 0;
	int32 LineCount = 1;
	for (const FMassBattleGalleryUnitEntry& Entry : Catalog)
	{
		UnitCount = FMath::Max(UnitCount, Entry.RowSlot + 1);
		LineCount = FMath::Max(LineCount, Entry.LineSlot + 1);
	}
	UScrollBox* Lines = Cast<UScrollBox>(WidgetTree->FindWidget(TEXT("TechnologyLineDirectoryItems")));
	if (Lines)
	{
		Lines->SetOrientation(Orient_Horizontal);
	}
	ReserveRows(UnitScroll, UnitButtons, UnitCount);
	ReserveRows(Lines, LineButtons, LineCount);
	// The currently selected model never appears in its own alternatives.
	const int32 Alternatives = FMath::Max(0, LargestFamilySize - 1);
	FamilyRows = Cast<UScrollBox>(WidgetTree->FindWidget(TEXT("SameFamilyList")));
	VariantRows = Cast<UScrollBox>(WidgetTree->FindWidget(TEXT("SkinVariantList")));
	FamilyToggle = Cast<UButton>(WidgetTree->FindWidget(TEXT("SameFamilyButton")));
	FamilyLabel = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("SameFamilyButtonLabel")));
	VariantLabel = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("SkinVariantHeader")));
	ReserveRows(FamilyRows.Get(), FamilyButtons, Alternatives);
	ReserveRows(VariantRows.Get(), VariantButtons, Alternatives);
	RefreshDirectoryFilterOptions(Catalog);
}
