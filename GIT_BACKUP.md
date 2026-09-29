# 本地源码备份清单

目的：保留图鉴原有数据和状态入口的维护源码，以及本次视频自动化所需的只读展示对象引用。

2026-09-29 本地化维护：同类数量使用原生 NSLOCTEXT/Format，科技线继续优先使用既有 TechnologyName。共用字符串表及 Game 原生译文归主工程备份；本次不改变图鉴事件或刷新机制。

| 仓库相对路径 | 用途 | 必须备份的原因 |
|---|---|---|
| `.gitignore` | 明确源码备份范围 | 关闭未列明的新文件自动跟踪 |
| `GIT_BACKUP.md` | 备份清单 | 记录本次源码及外部依赖 |
| `Source/MassBattleUnitGallery/Private/MassBattleUnitGallerySubsystem.cpp` | 既有目录和型号文本入口 | 从共用字符串表读取各皮肤的本地化名称 |
| `Source/MassBattleUnitGallery/Public/MassBattleUnitGallerySubsystem.h` | 目录公共声明 | 与已有实现配对，重建模块所需 |
| `Source/MassBattleUnitGallery/Private/MassBattleUnitGalleryWidget.cpp` | 既有目录及详情展示逻辑 | 本地化目录分类、具体型号及各皮肤的说明 |
| `Source/MassBattleUnitGallery/Public/MassBattleUnitGalleryWorldSubsystem.h` | 图鉴实例引用 | 将已有 Stage、Pawn、Widget 引用开放为只读，供视频脚本直接复用 |
| `Source/MassBattleUnitGallery/Private/MassBattleUnitGalleryStage.cpp` | 图鉴镜头旋转中心 | 图鉴模式通过原镜头取景入口固定绕圆盘上表面中心旋转，复用 GetDisplaySurfaceOrigin，避免中心高度随单位改变 |

其余既有模块源文件、插件描述及既有界面程序资产仍由原索引保留。本次仅提交表中明确维护的文件，不包含其他任务变更。

排除：录像、图片、报告、日志、缓存、Binaries、Intermediate、Saved、临时渲染序列和下载资产。图鉴使用主工程的坦克美术资产、统一字体和本地化资源；这些依赖保存于 D:/UE5Project/Winyunq，不能只凭本插件源码提交完整重建游戏。提交仅用于本地版本恢复，不代表独立磁盘备份；不发布父仓库插件引用。
