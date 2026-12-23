# MassBattleFrame 单位图鉴

`MassBattleUnitGallery` 是 MassBattleFrame 的单位展示与行为测试前端，不包含第二套单位实现。

## 在浏览器查看架构

在工程根目录双击 `Open_UnitGallery_Architecture.cmd`。程序读取本插件的源码，生成并打开中文开发者首页。点击首页的接口名称可查看参数和调用关系。生成过程只写入本地 `Saved/Documentation/Website`。

首次使用需要 Python 3 和 [WinyunqCodeSytle 的 UnrealEngine5 分支](https://github.com/winyunq/WinyunqCodeSytle/tree/UnrealEngine5)。在该工具目录执行 `Install-Windows.cmd`。工具可放在工程旁或 `%USERPROFILE%/Tools` 下，也可设置 `WINYUNQ_CODESTYLE_ROOT` 指向其仓库。已有构建也可将工具和配套的 Doxygen 放到 PATH。

独立使用本插件时运行 `python OpenGalleryArchitecture.py`。传入 `--no-open` 可只生成网页。直接在 MCP 调用 Configure 时，将项目根目录设为 `Plugins/MassBattleUnitGallery`，使用 `action=generate_website`、`audience=developer`、`publish=false`。

## 运行链路

1. 左侧目录只枚举 `UMassBattleAgentConfigDataAsset`。
2. 图鉴通过 MassBattleFrame 的 `SpawnAgentsByConfigRectangular` 创建并持有展示单位和专用沙袋。每帧只创建最后选择的一对实体。切换前先取消旧实体待执行的模型绑定，解绑并归还已无其他绑定的模型，再提交旧实体的删除请求。沙袋资产缺失时显示配置错误。
3. 展示单位在原地播放动作，靶子固定在正前方并与单位同高。攻击时向 Mass 指定现有的沙袋实体。追击任务仅用于双单位实验室。
4. 图鉴使用瞬态配置副本，MassBattleFrame 负责动画推进、攻击、特效和声音。单位源资产与对局实体保持原配置。

## 使用

打开关卡 `/MassBattleUnitGallery/Maps/L_MassBattleUnitGallery`。

- 靶距取当前单位的 `Attack.Range`，飞行单位也使用相同高度的目标。没有正射程时使用 `MinimumUnitDistance` 安排展示间距。
- 镜头始终绕选中的展示单位旋转，靶子不参与取景。常规默认镜头距离为射程的 1.8 倍，短射程大模型会额外留出空间。切换动作保持取景，换单位和重新进入时按射程重新取景。鼠标移动和方向键环绕，滚轮缩放，Home 复位。
- 左侧单位行按下鼠标即选中。复用蓝图里的 10 个阵营按钮和 6 个生产分类按钮。单位、科技线、同类与外观按钮按目录容量分配，筛选只更新内容和可见性。切换单位只更新新旧选中行及相关面板，切换动作只刷新动作面板。重新扫描目录时仅在容量不足时补建按钮。
- 项目设置中的 `GallerySandbagUnit` 指定沙袋资产，`bHideGallerySandbag` 控制是否隐藏沙袋。攻击时只有主单位获得目标。双单位实验室保留独立的目标选择和间距设置。
- 目录会自动扫描项目及 MassBattle 插件中的全部 `AgentConfig`，并归并为“通用单位”或明确阵营目录（如“日本单位”“英国单位”）；不会把资产所在的每个制作文件夹当成目录。单位行优先显示资产中可用的 `Name`、`DisplayName` 或 `UnitName`，不存在这些字段时就显示 `.uasset` 的准确文件名。完整资源路径、`ATK`、`MOVE`、`UNIT`、射程和移速仍可用于文本检索；MassBattleFrame 没有“视野”图鉴字段。
- 右侧基础属性与 RTS HUD 保持同一语义：生命、基础伤害、普通伤害减免、射程、攻击间隔、移动速度和当前状态。
- 点动作名称随机循环，点编号固定循环对应变体。每类最多 8 段动画。编号按钮只在首次打开时创建，换单位后按有效动画数组显示或折叠。受击、移动、出现、坠落、死亡、待机和附加动作由 Mass 原生蒙太奇播放。攻击动作在每轮由 Mass 选择，固定预览只在图鉴副本中保留选定的动画。
- 图鉴保存上次选择的单位、动作、动画编号、播放模式和镜头角度。进入图鉴默认使用项目配置的主单位，已保存的选择优先。

新版界面是可在 UMG Designer 中继续维护的真实 `WBP_MassBattleUnitGallery_Adaptive`，父类只负责 MassBattleFrame 数据和交互绑定。根节点和设计面均铺满视口，水平/垂直容器以 Auto/Fill 分配空间，因此左目录固定贴左、右行为面板固定贴右，中央区域随分辨率伸缩，不再依赖 1600×900 固定设计尺寸。静态文字、搜索框、目录下拉框以及运行时生成的单位/行为条目统一使用同一字体和 26 号基线字号；底部居中状态条默认折叠，避免遮挡单位展示。原 `WBP_MassBattleUnitGallery` 仍保留，便于比较或继续使用旧风格。

界面当前只显示中文，不再把中英文同时拼在一条文字里。C++ 文本与两个 UMG 资产的静态文本均保留稳定的 `FText/NSLOCTEXT` 命名空间和键；插件已声明独立 Localization Target，可为其他文化生成 `.locres` 翻译包。

图鉴仅负责关卡展示、通过现有 MassBattleFrame 刷兵接口创建自身展示实体并下达命令。选择 Attack 后，正式单位自己的 `Attack.SpawnFx`、`Attack.SpawnProjectile` 或内嵌 `MBSTMobileFireShared.ProjectileConfig` 进入 MassBattleFrame 原有链路。修改 MobileFire Profile 的资产引用不会自动刷新单位已内嵌的配置；视觉绑定必须同时核对实际刷兵使用的内嵌引用。图鉴不另行播放、调度或实现批处理特效。

## 命令行验证

`-MassBattleGalleryAttack -MassBattleGalleryDiagnostics` 会让图鉴关卡进入 Attack 状态，并输出展示实体与攻击状态。

诊断模式下检查 `Range preview` 的 `Range` 和 `Distance` 是否一致，并核对 `WorldXYError` 为零。在编辑器自动化测试中运行 `MassBattle.UnitGallery.RangePreview` 和 `MassBattle.UnitGallery.Playback` 可检查取景、靶距和变体选择。

动画预览可使用：

`-MassBattleGalleryCentered -MassBattleGalleryBehavior=Death -MassBattleGalleryBehaviorSlot=0 -MassBattleGalleryPlayback=Sequential`

Automated screenshots can hide the gallery UMG with
`-MassBattleGalleryHideUI`. To compare a generated VAT unit against its
pre-VAT assembled source under the same stage lighting and camera, use
`-MassBattleGalleryReferenceSkeletalMesh=<object path>` together with optional
`-MassBattleGalleryReferenceAnimation=<object path>` and
`-MassBattleGalleryReferenceTime=<seconds>`. Reference animation playback is
paused at the requested time unless `-MassBattleGalleryReferencePlay` is set.

播放模式支持 `Repeat`、`Sequential`、`Random`；这些参数只用于自动验证，不改变正常交互流程。

自动截图需要无遮挡检查模型、材质与脚底接地时，可附加 `-MassBattleGalleryHideUI`。该参数只是不把 UMG 添加到视口；图鉴舞台、Mass 实体和行为循环仍照常运行。
