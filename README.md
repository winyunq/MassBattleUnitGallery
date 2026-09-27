# MassBattleFrame 单位图鉴

`MassBattleUnitGallery` 是 MassBattleFrame 的单位展示与行为测试前端，不包含第二套单位实现。

## 运行链路

1. 左侧目录只枚举 `UMassBattleAgentConfigDataAsset`。
2. 图鉴自己通过 MassBattleFrame 现有的 `SpawnAgentsByConfigRectangular` 接口创建两个固定实体：主展示单位和可选的隐形沙袋，数量始终为 1。
3. 图鉴保存这两个实体的确切句柄；切换单位时直接销毁旧句柄，再创建并保存新句柄，不搜索场景，也不猜测实体身份。
4. Gallery 把行为请求交给 MassBattleFrame：
   - 攻击：`UMassBattleBPTaskAgentsChaseAttack`
   - 受击：`UMassBattleFuncLib::ApplyPointDamageAndDebuff`，由正式单位的反应链产生动画、特效和声音
   - Idle、Move、Fall、Appear、Death、Other 等单动画预览：由 `MassBattleUnitGallery` 的私有 raw-AnimData 播放器驱动现有 `FAnimating`，不要求 MassBattleFrame 新增 API
5. 切换单位或重置时，Gallery 直接销毁并重建自己持有的两个实体。

Gallery 不复制 MassBattleFrame 的攻击、移动、投射物、伤害、特效或声音逻辑；它只调用既有刷兵接口并持有自身两个展示实体。非攻击动画使用运行时瞬态 `AgentConfig` 副本固定单层 VAT 预览，源资产及普通 MassBattleFrame 实体的 LOD 配置均不会被修改。

## 使用

打开关卡：`/MassBattleUnitGallery/Maps/L_MassBattleUnitGallery`

- “图鉴系统”模式把展示单位固定在产品展示台中央；专用隐形沙袋位于其正前方，距离严格等于主单位 `Attack.Range`。
- 沙袋是通过 MassBattleEditorMCP 正式创建的 `AgentConfig_GalleryInvisibleSandbag`，由图鉴直接通过 MassBattleFrame 原生刷兵接口进入实体、碰撞、伤害和 Niagara 链路。它锁定超高生命与全伤害免疫，禁用渲染、攻击、索敌、PBD 推挤和主动移动。主单位与沙袋在普通状态下始终同队；只有 Attack 测试期间才临时使用“攻击测试目标队伍”，沙袋永远不会获得攻击任务。
- 隐形沙袋从射程锚点开始沿确定性的 8 字轨迹运动，便于连续观察追踪弹、炮弹和攻击特效；轨迹可在项目设置中关闭或调节。
- `Attack.Range` 始终是 MassBattleFrame 单位资产中的原始战斗射程；图鉴不会用默认值覆盖、修正或回写它。1024 uu 只是在没有额外镜头配置时的默认观察距离。
- 默认 Adaptive 图鉴隐藏“双单位实验室”、主/副单位和交换单位入口，只保留单个居中展示单位。旧版 `WBP_MassBattleUnitGallery` 仍保留双单位实验室，供需要旧构图时手动切换。
- 目录会自动扫描项目及 MassBattle 插件中的全部 `AgentConfig`，并归并为“通用单位”或明确阵营目录（如“日本单位”“英国单位”）；不会把资产所在的每个制作文件夹当成目录。单位行优先显示资产中可用的 `Name`、`DisplayName` 或 `UnitName`，不存在这些字段时就显示 `.uasset` 的准确文件名。完整资源路径、`ATK`、`MOVE`、`UNIT`、射程和移速仍可用于文本检索；MassBattleFrame 没有“视野”图鉴字段。
- 右侧基础属性与 RTS HUD 保持同一语义：生命、基础伤害、普通伤害减免、射程、攻击间隔、移动速度和当前状态。
- 右侧枚举正常单位动画组：Idle、Move、Fall、Appear、Attack、Hit、Death。每组默认折叠，仅提供“随机播放”；展开后才显示指定的 `Anim0`–`Anim4` 与顺序循环操作。`Other` 仍是内部兼容行为，不作为常规单位动画菜单展示。
- 非攻击动画由 Gallery 把选中的 `(AnimIndex, PlayLength, StartFrame, EndFrame)` 写入瞬态展示实体的现有动画层，并复用 MassBattleFrame 原生的逐帧推进与 `Montage` 结束状态；图鉴只在 `FAnimating::AnimState` 离开 `Montage` 后重播或选择下一变体，不读取时长，也不使用计时器猜测结束。
- 攻击与动画预览会持续循环。Attack 向正式展示单位下达现有 `AgentsChaseAttack` 命令，不以普通 `Attack.bEnable` 或是否配置 VAT 攻击动画拒绝命令；单炮塔单位也沿既有追踪目标和开火链路运行。Hit 的“受击一次”向正式展示单位提交零伤害受击事件，由 MassBattleFrame 自动使用自身的 `Hit.SpawnFx`、声音和受击动画；再次点击会再次提交；命令作用于当前实体，不重刷单位，也不让沙袋反击。没有动画槽的静态单位仍提供攻击和受击操作。
- 鼠标移动直接改变环绕镜头的球坐标方位角/俯仰角（无需按右键）；滚轮缩放，方向键微调，Home 复位。展示单位和舞台始终固定，不再通过旋转或移动 Mass 实体制造等效视角，因此不会从台面掉落。
- 玩家上次选择的单位、行为、动画槽、播放模式以及镜头方位角/俯仰/缩放会写入 `GameUserSettings`，下次进入后自动恢复。
- 本项目首次进入时默认软引用 `AgentConfig_JapanInfantry_Type99`（Type 99 日本步兵）；已有玩家会继续恢复上次单位。其他项目没有该资产时会安全回退到自动扫描目录中的第一个可展示单位，插件不复制或捆绑项目单位。
- 沙袋生命值、队伍、距离比例和搜索目录位于项目设置的 `Plugins > MassBattle 单位图鉴`。

关卡只保留一个无装饰的纯白圆盘：天空、地面、雾、Atmosphere 与全局方向光均已删除，圆盘之外为纯黑。照明由中性白色指定 Cubemap 的 Sky Light 提供全局漫反射、单位上方的纯白 Spot Light 定义舞台主光，再由低强度纯白 Rect Light 保留正面细节；不存在蓝色材质或蓝色补光。

新版界面是可在 UMG Designer 中继续维护的真实 `WBP_MassBattleUnitGallery_Adaptive`，父类只负责 MassBattleFrame 数据和交互绑定。根节点和设计面均铺满视口，水平/垂直容器以 Auto/Fill 分配空间，因此左目录固定贴左、右行为面板固定贴右，中央区域随分辨率伸缩，不再依赖 1600×900 固定设计尺寸。静态文字、搜索框、目录下拉框以及运行时生成的单位/行为条目统一使用同一字体和 26 号基线字号；底部居中状态条默认折叠，避免遮挡单位展示。原 `WBP_MassBattleUnitGallery` 仍保留，便于比较或继续使用旧风格。

界面当前只显示中文，不再把中英文同时拼在一条文字里。C++ 文本与两个 UMG 资产的静态文本均保留稳定的 `FText/NSLOCTEXT` 命名空间和键；插件已声明独立 Localization Target，可为其他文化生成 `.locres` 翻译包。

图鉴仅负责关卡展示、通过现有 MassBattleFrame 刷兵接口创建自身展示实体并下达命令。选择 Attack 后，正式单位自己的 `Attack.SpawnFx`、`Attack.SpawnProjectile` 或内嵌 `MBSTMobileFireShared.ProjectileConfig` 进入 MassBattleFrame 原有链路。修改 MobileFire Profile 的资产引用不会自动刷新单位已内嵌的配置；视觉绑定必须同时核对实际刷兵使用的内嵌引用。图鉴不另行播放、调度或实现批处理特效。

## 命令行验证

`-MassBattleGalleryAttack -MassBattleGalleryDiagnostics` 会让图鉴关卡进入 Attack 状态，并输出展示实体与攻击状态。

诊断模式还会周期输出 `Fixed-stage invariant`：`StageYaw`、`DeckYaw` 应为 0，单位完成初始碰撞高度对齐后的 `StableDrift` 应持续为 0。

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
