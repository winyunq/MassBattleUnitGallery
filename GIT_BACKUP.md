# 本地源码备份清单

## 图鉴控件与架构网页

- `Source/MassBattleUnitGallery/Private/MassBattleUnitGalleryButtons.cpp` 和 Widget、Subsystem、Types 的声明与实现负责目录索引、按钮预留和复用。
- `Source/MassBattleUnitGallery/Architecture.dox`、`GalleryArchitecture.svg`、`Docs/McpDocumentation.json` 及 Pawn、Stage 等接口注释用于生成架构首页和接口文档。
- `OpenGalleryArchitecture.py` 是生成入口，使用方法见 README.md。生成结果位于 Saved，不提交缓存、工具或生成的网页。

## 早期备份记录

2026-09-29 本地化维护：同类数量使用原生 NSLOCTEXT/Format，科技线继续优先使用既有 TechnologyName。共用字符串表及 Game 原生译文归主工程备份；本次不改变图鉴事件或刷新机制。

2026-09-30 图鉴默认项修正：`RefreshCatalog` 在同类排序中先放非 `/Skins/` 本体，并将既有中国反坦克、机枪碉堡归回原通用类别；`RebuildCatalogList` 的国家筛选保留通用本体。只维护下表中的两个 CPP，沿用已有按钮、选择及预览入口，验证脚本和报告保存在主工程 `Saved/GalleryRepair_20260930`，不纳入源码备份。

| 仓库相对路径 | 用途 | 必须备份的原因 |
|---|---|---|
| `.gitignore` | 明确源码备份范围 | 关闭未列明的新文件自动跟踪 |
| `GIT_BACKUP.md` | 备份清单 | 记录本次源码及外部依赖 |
| `Source/MassBattleUnitGallery/Private/MassBattleUnitGallerySubsystem.cpp` | 既有目录分类、本体排序和型号文本入口 | 保留默认本体优先及旧碉堡归类，并从共用字符串表读取皮肤名称 |
| `Source/MassBattleUnitGallery/Public/MassBattleUnitGallerySubsystem.h` | 目录公共声明 | 与已有实现配对，重建模块所需 |
| `Source/MassBattleUnitGallery/Private/MassBattleUnitGalleryWidget.cpp` | 既有国家筛选、目录及详情展示逻辑 | 国家筛选保留通用本体，继续复用既有型号、皮肤文本和按钮入口 |
| `Source/MassBattleUnitGallery/Public/MassBattleUnitGalleryWorldSubsystem.h` | 图鉴实例引用 | 将已有 Stage、Pawn、Widget 引用开放为只读，供视频脚本直接复用 |
| `Source/MassBattleUnitGallery/Private/MassBattleUnitGalleryStage.cpp` | 图鉴镜头旋转中心 | 图鉴模式通过原镜头取景入口固定绕圆盘上表面中心旋转，复用 GetDisplaySurfaceOrigin，避免中心高度随单位改变 |

其余既有模块源文件、插件描述及既有界面程序资产仍由原索引保留。本次仅提交表中明确维护的文件，不包含其他任务变更。

排除：录像、图片、报告、日志、缓存、Binaries、Intermediate、Saved、临时渲染序列和下载资产。图鉴使用主工程的坦克美术资产、统一字体和本地化资源；这些依赖保存于 D:/UE5Project/Winyunq，不能只凭本插件源码提交完整重建游戏。提交仅用于本地版本恢复，不代表独立磁盘备份；不发布父仓库插件引用。
