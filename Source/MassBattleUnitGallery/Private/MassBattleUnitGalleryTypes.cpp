#include "MassBattleUnitGalleryTypes.h"

#include "DataAssets/MassBattleAgentConfigDataAsset.h"
#include "UObject/UnrealType.h"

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
				return *Value;
			}
		}
		if (const FStrProperty* StringProperty = FindFProperty<FStrProperty>(Unit->GetClass(), PropertyName))
		{
			const FString* Value = StringProperty->ContainerPtrToValuePtr<FString>(Unit);
			if (Value && !Value->TrimStartAndEnd().IsEmpty())
			{
				return FText::FromString(*Value);
			}
		}
		if (const FNameProperty* NameProperty = FindFProperty<FNameProperty>(Unit->GetClass(), PropertyName))
		{
			const FName* Value = NameProperty->ContainerPtrToValuePtr<FName>(Unit);
			if (Value && !Value->IsNone())
			{
				return FText::FromName(*Value);
			}
		}
	}

	return FText::FromString(Unit->GetName());
}
