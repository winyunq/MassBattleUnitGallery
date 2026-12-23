// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"

/**
 * @mainpage 单位图鉴
 * @brief @ProductDocument
 *
 * @section gallery_input 选择单位
 *
 * @ref UMassBattleUnitGallerySubsystem::RefreshCatalog "目录" 建立资源路径和同类索引。
 * @ref UMassBattleUnitGalleryWidget::PrepareCatalogButtons "界面" 仅在容量增加时创建按钮。
 * @ref UMassBattleUnitGalleryWidget::ApplyCatalogFilters "搜索和筛选" 只更新现有行。
 * @ref UMassBattleUnitGalleryWidget::HandleUnitChosen "点击单位" 立即高亮，
 * @ref AMassBattleUnitGalleryStage::QueueCatalogUnit "记录选择" 保留最后选择的资源路径。
 *
 * @section gallery_frame 逻辑帧
 *
 * @ref AMassBattleUnitGalleryStage::HandleMassBattleTick "Mass 逻辑帧开始" 时，
 * @ref AMassBattleUnitGalleryStage::ApplyQueuedSelection "提交选择"。换单位时，
 * @ref AMassBattleUnitGalleryStage::DestroyCurrentMassUnits "旧模型的回收" 由 Mass 执行。
 * @ref AMassBattleUnitGalleryStage::RebuildPreviewEntities "新展示单位和沙袋" 建立后，
 * @ref AMassBattleUnitGalleryPawn::FrameStage "玩家镜头" 围绕展示单位按射程取景。
 *
 * @section gallery_playback 动画
 *
 * @ref AMassBattleUnitGalleryStage::PlayBehavior "选择动作" 时，大类随机循环，编号固定循环。
 * @ref AMassBattleUnitGalleryStage::TryPlayOnCurrentPair "切换普通动作" 保留当前实体。
 * @ref UMassBattleUnitGalleryWidget::RefreshBehaviorButtons "编号按钮" 按有效动画下标显示。
 */
class FMassBattleUnitGalleryModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
