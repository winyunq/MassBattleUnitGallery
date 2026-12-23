#include "MassBattleUnitGalleryStage.h"

#include "DataAssets/MassBattleAgentConfigDataAsset.h"
#include "MassBattleUnitGalleryPawn.h"
#include "MassBattleUnitGallerySettings.h"
#include "MassBattleUnitGallerySubsystem.h"

void AMassBattleUnitGalleryStage::SetGalleryPawn(AMassBattleUnitGalleryPawn* InPawn)
{
	GalleryPawn = InPawn;
	UpdateCameraFraming();
}

void AMassBattleUnitGalleryStage::QueueCatalogUnit(
	const TSoftObjectPtr<UMassBattleAgentConfigDataAsset>& Unit, const bool bSecondary)
{
	// A soft reference survives a catalog rebuild, unlike a row number.
	if (bSecondary && ViewMode == EMassBattleGalleryViewMode::Laboratory)
	{
		QueuedSecondary = Unit;
	}
	else
	{
		QueuedPrimary = Unit;
	}
}

int32 AMassBattleUnitGalleryStage::GetSelectedCatalogIndex(const bool bSecondary) const
{
	if (!CatalogSubsystem)
	{
		return INDEX_NONE;
	}
	const auto& Pending = bSecondary ? QueuedSecondary : QueuedPrimary;
	const UMassBattleAgentConfigDataAsset* Active = bSecondary ? SecondaryUnit.Get() : PrimaryUnit.Get();
	if (!Pending.IsNull())
	{
		return CatalogSubsystem->FindUnitIndexByPath(Pending.ToSoftObjectPath().ToString());
	}
	return Active ? CatalogSubsystem->FindUnitIndexByPath(Active->GetPathName()) : INDEX_NONE;
}

void AMassBattleUnitGalleryStage::ApplyQueuedSelection()
{
	if (QueuedPrimary.IsNull() && QueuedSecondary.IsNull())
	{
		return;
	}

	auto RequestedPrimary = QueuedPrimary;
	auto RequestedSecondary = QueuedSecondary;
	QueuedPrimary.Reset();
	QueuedSecondary.Reset();
	bool bFailed = false;
	if (!RequestedPrimary.IsNull())
	{
		if (UMassBattleAgentConfigDataAsset* Unit = RequestedPrimary.LoadSynchronous())
		{
			// A → B → A before this tick must leave the original pair untouched.
			if (Unit != PrimaryUnit.Get() || !IsEntityAlive(PrimaryEntity) || !IsEntityAlive(SecondaryEntity))
			{
				SetPrimaryUnit(Unit);
			}
		}
		else
		{
			bFailed = true;
		}
	}
	if (!RequestedSecondary.IsNull() && ViewMode == EMassBattleGalleryViewMode::Laboratory)
	{
		if (UMassBattleAgentConfigDataAsset* Unit = RequestedSecondary.LoadSynchronous())
		{
			if (Unit != SecondaryUnit.Get() || !IsEntityAlive(SecondaryEntity))
			{
				SetSecondaryUnit(Unit);
			}
		}
		else
		{
			bFailed = true;
		}
	}
	if (bFailed)
	{
		SetStatus(NSLOCTEXT("MassBattleUnitGallery", "LoadUnitFailed", "无法加载所选单位。"));
		OnStageChanged.Broadcast();
	}
}

void AMassBattleUnitGalleryStage::HandleMassBattleTick(const float DeltaTime, const int32 /*TickNumber*/)
{
	if (bWaitingForCatalog && CatalogSubsystem)
	{
		InitializeSelection();
		if (bWaitingForCatalog)
		{
			return;
		}
	}

	ApplyQueuedSelection();

	// A change of unit or view takes precedence over a playback-only request.
	const EPreviewChange Change = PendingChange;
	PendingChange = EPreviewChange::None;
	if (Change == EPreviewChange::Pair)
	{
		RebuildPreviewEntities(LastSelectedAction);
		return;
	}
	if (Change == EPreviewChange::Playback)
	{
		if (!TryPlayOnCurrentPair())
		{
			RebuildPreviewEntities(LastSelectedAction);
		}
		return;
	}

	if (bBehaviorPreviewActive
		&& CurrentBehavior == EMassBattleGalleryBehavior::Attack
		&& CurrentAction == EMassBattleGalleryAction::CombatAttack)
	{
		if (SecondaryEntity.IsSet() && !IsEntityAlive(SecondaryEntity))
		{
			// Only the laboratory uses a repeat delay when the target expires.
			if (ViewMode == EMassBattleGalleryViewMode::Gallery)
			{
				RequestPreviewRebuild(EMassBattleGalleryAction::CombatAttack);
				return;
			}
			if (RepeatCountdown < 0.0f)
			{
				RepeatCountdown = GetDefault<UMassBattleUnitGallerySettings>()->RepeatDelay;
				SetStatus(NSLOCTEXT("MassBattleUnitGallery", "RepeatWaiting", "沙袋单位已结束，准备重建攻击测试。"));
			}
			else
			{
				RepeatCountdown -= DeltaTime;
				if (RepeatCountdown <= 0.0f)
				{
					RequestPreviewRebuild(EMassBattleGalleryAction::CombatAttack);
				}
			}
		}
		else
		{
			RepeatCountdown = -1.0f;
		}
	}

	if (bPendingBehaviorStart || bAwaitingBehaviorCompletion)
	{
		AdvanceBehaviorPreview();
	}

	StatusAccumulator += DeltaTime;
	if (StatusAccumulator >= 0.25f)
	{
		StatusAccumulator = 0.0f;
		UpdateRuntimeStatus();
	}
}
