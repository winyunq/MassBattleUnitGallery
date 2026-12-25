#include "MassBattleUnitGalleryTypes.h"

#include "DataAssets/MassBattleAgentConfigDataAsset.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "RTSInputPanelSettings.h"
#include "UObject/UnrealType.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"

namespace
{
	

	FString MakeEnglishUnitName(FString Value)
	{
		int32 Separator = INDEX_NONE;
		if (Value.FindLastChar(TEXT('.'), Separator))
		{
			Value = Value.Mid(Separator + 1);
		}
		Value.ReplaceInline(TEXT("_AgentConfig"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("AgentConfig_"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("_Handpainted"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("Gen_"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("Common_"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("ChinaWW2"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("JapanWW2"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("GermanyWW2"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("BritainWW2"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("SovietWW2"), TEXT(""), ESearchCase::IgnoreCase);
		Value.ReplaceInline(TEXT("_"), TEXT(" "));

		FString Result;
		for (int32 Index = 0; Index < Value.Len(); ++Index)
		{
			const TCHAR Character = Value[Index];
			const TCHAR Previous = Index > 0 ? Value[Index - 1] : TEXT(' ');
			if (FChar::IsUpper(Character) && FChar::IsLower(Previous))
			{
				Result.AppendChar(TEXT(' '));
			}
			Result.AppendChar(Character);
		}
		Result.TrimStartAndEndInline();
		while (Result.ReplaceInline(TEXT("  "), TEXT(" ")) > 0)
		{
		}
		return Result;
	}

	const FRTSMassUnitTypeProtocol* FindUnitProtocol(const UMassBattleAgentConfigDataAsset* Unit)
	{
		if (!Unit)
		{
			return nullptr;
		}
		return RTSUnitTypeProtocol::FindByNetworkKeyOrSubType(
			RTSUnitTypeProtocol::GetSettings(),
			FName(*Unit->GetPathName()),
			Unit->SubType.Index);
	}
}

FText GetMassBattleGalleryActionText(const EMassBattleGalleryAction Action)
{
	switch (Action)
	{
	case EMassBattleGalleryAction::Idle:
		return NSLOCTEXT("MassBattleUnitGallery", "ActionIdle", "待机");
	case EMassBattleGalleryAction::MoveLoop:
		return NSLOCTEXT("MassBattleUnitGallery", "ActionMoveLoop", "移动");
	case EMassBattleGalleryAction::CombatAttack:
		return NSLOCTEXT("MassBattleUnitGallery", "ActionCombatAttack", "攻击");
	case EMassBattleGalleryAction::Other0:
		return NSLOCTEXT("MassBattleUnitGallery", "ActionOther0", "附加动作 1");
	case EMassBattleGalleryAction::Other1:
		return NSLOCTEXT("MassBattleUnitGallery", "ActionOther1", "附加动作 2");
	case EMassBattleGalleryAction::Other2:
		return NSLOCTEXT("MassBattleUnitGallery", "ActionOther2", "附加动作 3");
	case EMassBattleGalleryAction::Other3:
		return NSLOCTEXT("MassBattleUnitGallery", "ActionOther3", "附加动作 4");
	case EMassBattleGalleryAction::Other4:
		return NSLOCTEXT("MassBattleUnitGallery", "ActionOther4", "附加动作 5");
	default:
		return FText::GetEmpty();
	}
}

FText GetMassBattleGalleryViewModeText(const EMassBattleGalleryViewMode ViewMode)
{
	switch (ViewMode)
	{
	case EMassBattleGalleryViewMode::Gallery:
		return NSLOCTEXT("MassBattleUnitGallery", "ViewGallery", "图鉴系统");
	case EMassBattleGalleryViewMode::Laboratory:
		return NSLOCTEXT("MassBattleUnitGallery", "ViewLaboratory", "双单位实验室");
	default:
		return FText::GetEmpty();
	}
}

FText GetMassBattleGalleryBehaviorText(const EMassBattleGalleryBehavior Behavior)
{
	switch (Behavior)
	{
	case EMassBattleGalleryBehavior::Idle:
		return NSLOCTEXT("MassBattleUnitGallery", "BehaviorIdle", "待机");
	case EMassBattleGalleryBehavior::Move:
		return NSLOCTEXT("MassBattleUnitGallery", "BehaviorMove", "移动");
	case EMassBattleGalleryBehavior::Fall:
		return NSLOCTEXT("MassBattleUnitGallery", "BehaviorFall", "坠落");
	case EMassBattleGalleryBehavior::Appear:
		return NSLOCTEXT("MassBattleUnitGallery", "BehaviorAppear", "出现");
	case EMassBattleGalleryBehavior::Attack:
		return NSLOCTEXT("MassBattleUnitGallery", "BehaviorAttack", "攻击");
	case EMassBattleGalleryBehavior::Hit:
		return NSLOCTEXT("MassBattleUnitGallery", "BehaviorHit", "受击");
	case EMassBattleGalleryBehavior::Death:
		return NSLOCTEXT("MassBattleUnitGallery", "BehaviorDeath", "死亡");
	case EMassBattleGalleryBehavior::Other:
		return NSLOCTEXT("MassBattleUnitGallery", "BehaviorOther", "附加");
	default:
		return FText::GetEmpty();
	}
}

FText GetMassBattleGalleryPlaybackModeText(const EMassBattleGalleryPlaybackMode PlaybackMode)
{
	switch (PlaybackMode)
	{
	case EMassBattleGalleryPlaybackMode::RepeatOne:
		return NSLOCTEXT("MassBattleUnitGallery", "PlaybackRepeatOne", "重复单个");
	case EMassBattleGalleryPlaybackMode::Sequential:
		return NSLOCTEXT("MassBattleUnitGallery", "PlaybackSequential", "顺序循环");
	case EMassBattleGalleryPlaybackMode::Random:
		return NSLOCTEXT("MassBattleUnitGallery", "PlaybackRandom", "随机循环");
	default:
		return FText::GetEmpty();
	}
}

FText GetMassBattleGalleryUnitDisplayName(const UMassBattleAgentConfigDataAsset* Unit)
{
	if (!Unit)
	{
		return FText::GetEmpty();
	}
	const UStringTable* UnitTexts = LoadObject<UStringTable>(nullptr,
		TEXT("/Game/UI/HeadUpDisplay/UnitGallery/ST_UnitDescriptions.ST_UnitDescriptions"));
	const auto LocalizeName = [UnitTexts](const FString& SourceName)
	{
		const FString NameKey = TEXT("Category.") + SourceName;
		if (UnitTexts && UnitTexts->GetStringTable()->FindEntry(FTextKey(NameKey)).IsValid())
		{
			return FText::FromStringTable(UnitTexts->GetStringTableId(), NameKey);
		}
		return FText::AsLocalizable_Advanced(TEXT("ST_UnitDescriptions"), NameKey, *SourceName);
	};
	const FRTSMassUnitTypeProtocol* Protocol = FindUnitProtocol(Unit);
	if (Protocol && !Protocol->DisplayName.TrimStartAndEnd().IsEmpty())
	{
		return LocalizeName(Protocol->DisplayName);
	}
	static const FName AuthoredNameProperties[] = {
		TEXT("Name"),
		TEXT("DisplayName"),
		TEXT("UnitName")
	};
	for (const FName PropertyName : AuthoredNameProperties)
	{
		if (const FTextProperty* TextProperty = FindFProperty<FTextProperty>(Unit->GetClass(), PropertyName))
		{
			const FText* Value = TextProperty->ContainerPtrToValuePtr<FText>(Unit);
			if (Value && !Value->ToString().TrimStartAndEnd().IsEmpty())
			{
				return LocalizeName(Value->BuildSourceString());
			}
		}
		if (const FStrProperty* StringProperty = FindFProperty<FStrProperty>(Unit->GetClass(), PropertyName))
		{
			const FString* Value = StringProperty->ContainerPtrToValuePtr<FString>(Unit);
			if (Value && !Value->TrimStartAndEnd().IsEmpty())
			{
				return LocalizeName(*Value);
			}
		}
		if (const FNameProperty* NameProperty = FindFProperty<FNameProperty>(Unit->GetClass(), PropertyName))
		{
			const FName* Value = NameProperty->ContainerPtrToValuePtr<FName>(Unit);
			if (Value && !Value->IsNone())
			{
				return LocalizeName(Value->ToString());
			}
		}
	}
	FString FallbackName = Unit->GetName();
	if (FallbackName.Equals(TEXT("Unit"), ESearchCase::IgnoreCase))
	{
		const FString FolderName = FPaths::GetCleanFilename(FPackageName::GetLongPackagePath(Unit->GetOutermost()->GetName()));
		if (!FolderName.IsEmpty())
		{
			FallbackName = FolderName;
		}
	}
	return LocalizeName(MakeEnglishUnitName(FallbackName));
}
