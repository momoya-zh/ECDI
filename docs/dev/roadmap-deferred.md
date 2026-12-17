# ECDI 延期事项排期总表（roadmap-deferred）

> 状态：v2.127（2026-12-16）｜Phase 53 动画系统表达力升级与平台 Shell 能力已收口 · 排期总表
> 作用：汇总全项目延期 / 记账 / 待做 / 已收口决策及重启条件；详细三件套与验收读数见各 Phase 文档与 [docs/dev/README.md](README.md)。

## 1. Phase 7 平台抽象 + 测试体系（v1.0 转库前硬性前置；2026-08-15 裁决拆 7.1/7.2）

### 1.1 Phase 7.1 平台抽象

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 1 | Window 平台抽离（PlatformWindow + Backend 注入） | MEMORY.md 正式决策 | 主任务；Platform×Backend 二维独立 |
| 2 | 输入层抽象（TextInputInterface/TextInputContext） | README 技术债 | UpdateTextInputCaret 半抽象 → 契约层 + Win32IME adapter（与 Renderer→Backend 同构） |
| 3 | Imm/caret 平台代码下沉 | 5.6 文档 | NotifyIMEComposition 的 Imm → PlatformWindow::SetIMECompositionPosition；WindowMessageHandler → Win32PlatformWindow |
| 4 | 编辑操作可见性（TextBox 临时 public → 两层结构） | README 技术债 | 公开高层 API（InsertText/Clear/SetCaret）+ protected 底层原语 |
| 5 | Invalidate 两层结构（Internal + API 解耦） | README 技术债 | 批量编辑解耦 |
| 6 | 多窗口焦点语义评估（应用级 vs 窗口级，R3） | 架构回顾 | 全局快捷键/IME 全局态需要时 |
| 7 | 系统 caret 多窗口场景 | 5.6 记账 | 懒创建 + 单窗口单 caret 评估 |
| 8 | DPI 感知评估 | README 技术债 | 框架当前无 DPI 缩放，IME 坐标逻辑像素 |

### 1.2 Phase 7.2 测试体系

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 28 | 测试体系（单元测试框架 + 历史欠账补测） | 5.5.2 详细设计 P8（评审 要求②"不彻底放弃断言"） | 补 Selection 单元测试（选中 cd + 输入"中" → ab中e 等外部行为断言）；Phase 10 转库前测试保障 |

## 2. Phase 7.5 事件回调（裁决：插 7-8 之间）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 9 | std::function 回调注册（Button::SetOnClick / CheckBox::SetOnCheckedChanged 等） | 用户 2026-08-15 | 继承 override 基座 + 回调便利层并存；Phase 7 解耦后做（稳定接口） |

## 3. Phase 8 渲染增强（能力层）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 10 | 文本裁切裁剪区域（PushClip/clipRect 替代字符串截断） | TextBox TODO | O(n²) 截断 → 裁剪区域 |
| 11 | 焦点框虚线框 | 5.4 文档 | 现 DrawRect 两命令实线 |
| 12 | 渲染浮点化/亚像素 | 5.3/5.4 决策 | DrawTextContent int 参数等 |
| 13 | 6.2 CheckBox/Radio（勾/圆） | 用户 2026-08-15 | 消费 DrawLine/DrawRoundedRect；设计已定稿存档 |

## 4. Phase 8.5 文本系统 2.0（裁决：插 8-9 之间）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 14 | IME 组合串内嵌（B 方案） | 5.6 文档 | 6 问题论证（组合串/Selection/Backspace/Delete/取消/候选切换） |
| 15 | 剪贴板子系统（Ctrl+A/C/V/X + Copy-Cut-Paste） | 5.5.2 推迟 | 评审 用户预期一致性（Ctrl+A 是剪贴板时代入口） |
| 16 | TextBox 多行/滚动 | 5.5 记账 | EnsureCaretVisible/自动滚动 |
| 17 | TextBox 双击/三击/选词/选行（m_dragSelecting） | 5.5.2 记账 | |
| 18 | 光标闪烁 | TextBox 记账 | m_showCaret 闪烁状态另立 |
| 19 | AutoSize / GetPreferredSize | 架构债务 | v0.1 不做（YAGNI），文本系统 2.0 评估 |
| 20 | Undo-Redo | 文本系统 2.0 | |
| 26 | SetFont()（TextWidget m_font 一行接入） | 5.1-5.3 预留 | 用户 2026-08-15 定入 8.5 |

## 5. Phase 9 主题系统（决策层）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 27 | 主题系统（样式硬编码 → ApplyTheme/SetStyle） | 路线图 | 消费 Phase 8 能力 |

## 6. Phase 9.5 收尾补充（裁决：插 9-10 之间；原触发式项，v1.0 前择机完成）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 21 | 局部更新/裁剪系统（Clip/Dirty Region/Partial Redraw） | Phase 4 决策 28 | 管线 Clip 已随 R1 落地（2026-08-28 重做）；Dirty Region 仍记账 |
| 22 | LinearLayout 抽象 | 6.1 契约 | ✅ 评估关闭（2026-08-28）：确认不抽——抽象后代码不减反增、第三用例未出现；第三布局立项时重启 |
| 23 | WM_MOVE 场景（移动中候选窗错位） | 5.6 记账 | ✅ 评估关闭（2026-08-28）：确认不做——模型 B 已消除主要错位（组合串自绘随窗）、场景极罕见（打字与拖窗互斥）、EXITSIZEMOVE 归位足够 |
| 24 | Hover / DoubleClick / MouseEnter / Leave | 5.4 架构债务 | ✅ R4 已实现（2026-08-27，commit 7d97d6c/0a11c2d）；DoubleClick 记账 |
| 25 | Shortcut System / 键盘入口统一 / InputManager | 架构回顾 R2 + 触发条件 | ✅ 评估关闭（2026-08-28）：三子项全部不做——键盘入口不对称=设计决策（Tab 导航只需 KeyDown）；无全局快捷键消费场景；InputManager 收益未证。重启：框架级快捷键消费场景出现 |

## 7. Phase 8.6 渲染抗锯齿（新立——2026-09-11）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 29 | 抗锯齿升级（圆角/圆弧覆盖度） | `phase9.5-alpha-primitive-detailed-design.md` §4「明确不做（YAGNI）」 | ✅ **已实现（2026-09-11）**——三件套齐备（`docs/dev/phase8.6-render-antialiasing-{requirements,preliminary-design,detailed-design}.md`，详设 v1.4），`ecdi_tests` **174/174 通过**（158 既有零回归 + 15 AA 新增 + 1 ModelProbe 回归）；**正式修订 9.5「约束 2（圆角无抗锯齿）」**——改为「alpha 合成与几何抗锯齿正交」；两层拆分（覆盖度生成 ⇄ 形状装配）+ 掩码按 radius 缓存 + `PatchSurface` 复用；公共 API 与全部控件零改动（消费方 Button/CheckBox/Panel/ProgressBar/Radio/TextBox/焦点框自动获益）。斜线（`DrawLine` AA）**另起**——`DrawLine` 连 alpha 路径都没有 |

## 7.5 Phase 15 滚动容器（新立——2026-09-17）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 30 | **`HitTest` 父边界约束的通用化**（K4：子节点越界仍可命中，波及 hover/按下/移动/滚轮/拖入 5 条路径） | Phase 15 需求稿 §1.2 K4/K5 | Phase 15 以 **`ClipsChildren()` 门控**（需裁剪的容器声明式开启）局部收口，**不**通改全部容器命中语义（零回归风险无法在无消费者场景验证）。**已发现的真实实例（2026-09-18）**：`CaptionBar` 窗口宽 < 138px 时 `minButton.x < 0` 越界仍可命中（`CaptionBar.cpp:97`，全库无 `WM_GETMINMAXINFO`）——该缺陷**已经存在**，Phase 15 不处理。重启：第二个非滚动消费者（ListBox / 裁剪面板）出现时，把默认值从 false 翻成 true |
| 31 | **焦点滚入视口**（`PageUp/PageDown/Home/End` + Tab 聚焦时自动滚动） | Phase 15 需求稿 §4 | 与滚轮**驱动源不同**（焦点驱动 vs extent 驱动），未纳入 R1–R5。重启：ScrollView 内出现可聚焦控件集合时 |
| 32 | **平滑 / 惯性 / 弹性滚动** | Phase 15 需求稿 §4 | `平滑滚动` ✅ **已实现**（`24fb1ff`，2026-11-26：`ScrollView` 平滑滚动与控件交互态动画已落地）；惯性/弹性滚动暂保留记账 |
| 33 | **虚拟化（按需生成子控件）** | Phase 15 需求稿 §4 | 需内容模型抽象（数据源 → 可视行），YAGNI；大列表性能真实成为瓶颈时再评 |
| 34 | **TextBox 横向滚动条** | Phase 9.5 R1 详设 L102（v1.0 记账） | Phase 15 的 R2 只做**容器级**滚动条；TextBox 滚动是 **caret 驱动**（与 extent 驱动不同源）——若要给 TextBox 加条，须让 TextBox 内部视图接入 `ScrollBar`，是独立议题（Phase 15 §4 已显式划出） |
| 35 | **嵌套滚动停递**（内层滚到边界才向父级冒泡） | Phase 15 需求稿 D7（v1.1 降级） | 嵌套消费者**实测 = 0**（全库 `ScrollView` / `ScrollBar` 零实现）⇒ YAGNI。三种机制各有代价——① 改虚函数签名触及 5 个实现者（`Widget` / `TextBox` / `ModelListPanel` / `EventRouter` / `Application`）② Event 带 consumed **污染 Event 原则** ③ Application 认识容器（耦合）；代价表见 Phase 15 需求稿 D7。重启：出现第二个真实嵌套消费者 |
| 36 | **横向滚轮**（`WM_MOUSEHWHEEL`） | Phase 15 需求稿 K15/K16 · D8 | 平台层**未翻译** `WM_MOUSEHWHEEL`（`WindowMessageHandler.cpp:162` 只有 `WM_MOUSEWHEEL`）+ `MouseEvent` **无修饰键** ⇒ 横向只能靠滚动条拖动 + 显式 API。做须先扩平台翻译 + Event 维度（轴 / 修饰键） |
| 37 | **负向内容**（子控件坐标 < 0 的包围盒） | Phase 15 需求稿 D6 | extent 定义钳 0（`max(0, max(x + width))`）——布局系统（`VerticalLayout`）从 0 起算，负坐标不是正常布局产物 |

## 7.6 布局内边距（Layout padding）（已收口 —— Phase 17）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 38 | **容器级内边距**（`LinearLayout` padding） | 用户 2026-09-19 观察（ModelProbe 四边贴死客户区） | ✅ **已实现 —— Phase 17**（2026-09-21 收口：`VerticalLayout` / `HorizontalLayout` 支持整型硬缩进 `padding`，226 用例全绿）。因 root 为裸 `Widget` 无背景，ModelProbe 将留白设在 page 一级，并派生 **#39**。 |

## 7.7 根/窗口背景能力（已收口 —— Phase 18）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 39 | **根 / 窗口的背景色可配置** | Phase 17 A6 实测（2026-09-21） | ✅ **已实现 —— Phase 18**（2026-09-22 收口：`Window::SetBackgroundColor` → `RenderingBackend::BeginFrame(Color)`，API +2，231 用例全绿）。目视确认 root 级留白仍会连带内缩 `CaptionBar`，该留白形态派生 **#40**。 |

## 7.8 同一父布局下的留白归属（已搁置 —— Phase 18.1）

| # | 延期项 | 来源 | 备注 |
|---|---|---|---|
| 40 | **留白只作用于内容、不作用于 chrome** | Phase 18 A6 目视实测（2026-09-22） | ⏸️ **已搁置（路线 C 已在应用侧用透明 `Panel` 承接，框架零改动）**。`WM_NCHITTEST` 按顶部全宽带判拖动，`CaptionBar` 贴边全宽属平台契约；独立 `Widget::SetInset`（路线 A）引入近义词且不解决自动豁免，故降级记账。**重启条件**（命中则优先 **B 布局豁免** 或 **E Window 管 chrome**）：**R-1** 出现第二个同类窗口；**R-2** 需在同一父布局下给不同子控件设不同内缩；**R-3** 需测试守卫防止透明/归零约束静默退化；**R-4** 要求在 root 直接配 `padding` 即自动豁免 chrome。 |

## 7.9 框架缺陷修复队列（审计与判据见 [framework-defect-audit.md](framework-defect-audit.md)）

> 本节仅做全项目队列登记（与前序延期项同表管理）；具体证据链、分界判据与历史演变见 [framework-defect-audit.md](framework-defect-audit.md) 与各自 Phase 文档。
> 表按当前真实处置状态三分：**✅ 已完成（已收口）** / **🔲 待做（未闭环 / 已立项排期）** / **⬜ 记账（形态与架构边界 —— 不在待做队列）**。

### ✅ 已完成（已收口）

| # | 项 | 类型 | 完成于 | 结论 |
|---|---|---|---|---|
| **41** | **鼠标事件维度补全**（`IsButtonDown` + `KeyModifier`） | 契约缺失（D-1） | **Phase 19**（2026-09-23） | 已实现并全链收口（`wParam` 按键位屏蔽 + 修饰键透传；236 用例，API +2）。 |
| **8** | **Per-Monitor V2 DPI 感知与 Render 缩放** | 真缺陷（D-2） | **Phase 20 / 20.1**（2026-09-24） | 对外 API 保持 DIP，平台与 `Renderer` 入口双边界换算为物理像素（252 用例）。 |
| **D-3** | **系统图标 `HICON` / 路径 → `Image`** | 缺失能力（G-2） | **Phase 21**（2026-09-27） | `DecodeSystemIcon` + `ImageFromHIcon`，内核外壳分离无头可测（261 用例，API +1）。 |
| **D-7** | **`Create` 的 DIP 尺寸契约**（pre-show DIP geometry） | 契约错误 | **Phase 22**（2026-09-29） | 提取 `ApplyStartupSize` seam，解决非 96 DPI 下 `Create`→`Show` 尺寸漂移（264 用例）。 |
| **D-4** | **工作线程 → UI 线程投递** | 缺失能力（G-3） | **Phase 23**（2026-09-29） | `Application::PostToUi` 经 `PostThreadMessageW` 与锁外 `swap` 安全排水（275 用例）。 |
| **43** | **`DrawLine` 线段抗锯齿**（D-6） | 缺失能力 | **Phase 24**（2026-10-01） | `Render/LineCoverage` $S=8$ 圆帽掩码共享 `RasterizeMask`，保留可控接缝余差（297 用例）。 |
| **42** | **列表 / 网格容器**（`ListLayout` / `GridLayout` + `C-VIS`，D-5） | 缺失能力（G-7） | **Phase 25**（2026-10-02） | 纯布局排列 + 不可见子停泊自身负区 `(−w, −h)`（头 92→94，307 用例）。 |
| **49** | **绘制命令构建层视口剔除** | 性能架构优化 | **Phase 27**（2026-10-04） | `PaintContext` 构建侧镜像裁剪栈 `m_cullStack` + `self` 单表达式，命令数 −98.9%（330 用例，API +2）。 |
| **50** | **长文本测量与绘制优化**（FT advance memo / 指纹短路 / GDI 前截断） | 性能架构优化 | **Phase 28**（2026-10-06） | GL 测量与 GDI 帧尖峰显著收敛（335 用例，API +0）。 |
| **52** | **文本多行能力（`Label` / `TextWidget` word-wrap）** | 能力缺口（`REQ`） | **Phase 29**（2026-10-07） | opt-in `SetWordWrap`（默认关）共享 `TextLayout` + `FitText` 三链原语（349 用例，API +4）。 |
| **51** | **文本 / 交互快修小轮**（`caretColor` / Button 对齐 / H/V `C-VIS`） | 能力缺口 / 回归 | **Phase 30**（2026-10-07） | 3 改 + `CollapsiblePanel` 可见性同步 1 钉（头 94→95，356 用例）。 |
| **55** | **窗口雾面衬底（Frosted Backdrop）** | 新能力需求 | **Phase 32**（2026-10-14） | `WindowBackdrop.h` + 32bpp DIB + 三层 alpha 修补 + 0.8 半透明白降级（头 95→96，445 用例）。 |
| **57** | **`~Application` 析构序致 MinGW 堆损坏（`0xC0000374`）** | 严重 UB 缺陷 | **2026-10-12**（Phase 32 期间） | 加 `m_shuttingDown` + 显式清空容器 + `OnWindowDestroyed` 早退，MinGW 全套转绿。 |
| **58** | **Phase 32 雾面衬底真机合成呈纯白** | 视觉整合缺陷 | **Phase 32**（2026-10-14） | 收紧 `DwmExtendFrameIntoClientArea` 为 `{0,0,1,0}`（左/右/底为 0）且 `nColor` RGB 携带 tint。 |
| **59** | **统一失效机制定线（非拥有指针失效 / 延迟销毁 + M9 `SetVisible`）** | 机制级定线 | **审计批（2026-10-12/13）** | 确立摘树注销 + 建立校验路线并完成 M9 `SetVisible` 同值守卫与 `Invalidate()` 闭环。 |
| **60** | **`C3` 输入捕获从未调用 Win32 `::SetCapture`** | Critical 缺陷 | **审计批（2026-10-12）** | 接入系统 `SetCapture`/`ReleaseCapture` 并补齐真实系统状态断言。 |
| **61** | **`C2` 动画完成帧 `onFinished` UAF** | Critical 缺陷 | **审计批（2026-10-12）** | 判据统一为 `cancelled \|\| !alive` + 完成帧销毁宿主护栏用例。 |
| **62** | **GL/GDI 后端契约断言定线（`H2/H3/H4/M13/M16/M17/L10/L14`）** | 机制级定线 | **审计批（2026-10-13）** | 为 GL 补齐越界/空资源守卫、DPI 同步与裁剪/圆角边界一致性；GL 目视检查并入 #68。 |
| **63** | **`FRAMEWORK_ASSERT` Release 纪律推广（`H1` 等 5 处）** | 机制级定线 | **审计批（2026-10-13）** | 契约断言收口至 Release/Debug 一致防线与正向对照测试（430→435）。 |
| **64** | **审计独立小修群（`H1/H5/H8/H9`）** | High 缺陷 | **审计批（2026-10-12）** | 修复 `GridLayout` 除零、对齐分配配对 delete、负坐标前景截断 `maxSpan` 与 `QuoteArg` 反斜杠。 |
| **65** | **`H7` 键盘 / 焦点通道不查可见 / 禁用** | High 缺陷 | **审计批（2026-10-12）** | `CollectFocusables` 与键入派发对齐鼠标命中过滤语义。 |
| **66** | **`H10` Button 文字色主题通路失效** | High 缺陷 | **审计批（2026-10-12）** | 用户拍板修订主题覆盖契约，使 `ButtonStyleOverride` 前景色正常生效。 |
| **67** | **`M7` `CollapsiblePanel` Up/Left 位置无界漂移** | Medium 缺陷 | **审计批（2026-10-12）** | 改锚定计算为纯函数，补齐真窗口与反向回归用例（396/396）。 |
| **69** | **`Font::family` 双链语义矛盾（英文族名解析）** | 缺陷（L1） | **2026-10-17**（独立小修） | 补 `Win32FontSource::ResolveFile` 路径②注册表族名反查（注：中文本地化 `nameID-1` 族名折叠进 **#94 / Phase 46**）。 |
| **70** | **`Font` 表达力不足（字重 / TTC `faceIndex` / 复合族名第二项）** | 缺失能力（`REQ-10`） | **Phase 36**（2026-10-24） | `Font::weight` + `ResolveFileCandidates` + `nameID-1`/`OS/2` 选面规则（497 用例；合成粗体留 `C36-4` 转 `#94`）。 |
| **71** | **`Color.a` GDI `DrawText` / `DrawFocusRect` 半透明丢失** | 缺陷（`REQ-11`） | **2026-10-25**（独立小修） | 补齐 GDI alpha 合成通路，使双链对等。 |
| **72** | **平台面快修 3 项**（GL 失败防风暴 / 鼠标光标 / `WM_MOUSELEAVE`） | 缺陷/能力 | **2026-10-25**（独立小修） | 补齐 `WM_SETCURSOR` / `TrackMouseEvent` 与 GL 失败时防 `WM_PAINT` 饿死定时器（另顺带兑现 `#73`/`#74` 两处注释修正）。 |
| **46** | **后端几何取整口径统一**（`QuantizeEdge` floor） | 不一致缺陷 | **Phase 34**（2026-10-19） | `ToPixelRect`/`ToPixelBox` 对齐 GL `SnapVertex`；裁剪与绘制同源（474 用例）。 |
| **76** | **单行 `TextBox` 垂直对齐**（`VerticalAlignment::Top/Center`） | 缺失能力（`REQ-14`） | **Phase 37**（2026-10-26） | 新增 `Core/VerticalAlignment.h` 与同源 X/Y 起点计算（头 99→100，513 用例）。 |
| **77** | **`TextBox` 编辑器内软折行** | 缺失能力（`REQ-15`） | **Phase 38**（2026-10-29） | `LineRange`/`LineDrawRange` 双口径分立 + 10 维失效键 + 内边界 clip（531 用例）。 |
| **78** | **UTF-8 码点索引在热路径退化为 $O(N^2)$** | 性能缺陷 | **Phase 39**（2026-10-29） | `DecodeCodepointAt` 单趟重写非折行支（538 用例）。 |
| **83** | **折行支每行一次整串预备（$O(L \cdot N)$）** | 性能缺陷 | **Phase 40**（2026-10-29） | `TextWidget` 懒建偏移表 + 5 参 `FitText` 重载（546 用例）。 |
| **79** | **帧级布局 / 重绘失效结算管线** | 架构缺失 | **Phase 41**（2026-10-30） | 双通道失效标志 + `SettleLayoutIfDirty` 帧首结算（556 用例，API +1）。 |
| **81** | **Window 级浮层根 Overlay Root 与 Light Dismiss** | 缺失能力 | **Phase 42**（2026-10-30） | `m_overlayRoot` 三层 `Panel`、ESC/焦点闭环与帧末延迟析构（头 100→101，572 用例）。 |
| **84** | **滚动条双轴厚度单轴读取（含 `M5`/`M6`）** | 缺陷 | **Phase 43**（2026-11-01） | 拆分私有 `VerticalBarThickness()` / `HorizontalBarThickness()`（584 用例）。 |
| **85** | **跨越最小化态后整窗白化（DWM 玻璃透射）** | 缺陷 | **2026-11-03**（快修 `7ded08c`） | 触发器定位为「跨越最小化态」：`Borderless` 下离开最小化时 `WM_SIZE` 补 `SWP_FRAMECHANGED` 重算非客户区，`MARGINS{0,0,1,0}` 保持不变（`verify85.ps1` 验证 67.0%→67.0% PASS）。 |
| **86** | **IME「无组合直插」（中文全角标点丢字）** | 阻断缺陷（`REQ-17`） | **2026-11-04**（快修 `7ded08c`） | 新增 `WM_IME_CHAR` 翻译（消费不落 `DefWindowProc`）、收窄 `CommitComposition` 无组合+空结果守卫、`WM_CHAR ∨ WM_IME_CHAR` 吞字拦截（585→587；超时断连边界见 `dev/README.md` 债务表）。 |
| **87** | **`CursorShape` 光标形态值域扩展** | 能力缺口（`REQ-19-A`） | **2026-11-05**（快修 `1142738`） | 枚举末尾追加 `SizeWE`..`Cross` 7 态 + `CursorHandleFor` 映射与真窗口测试（587→588）。 |
| **88** | **富文本 styled spans（段内内联样式）** | 能力缺口（`REQ-20`） | **Phase 44**（2026-11-08） | `Widget/TextSpan.h`、`SetStyledText`、`BuildRunsForRange` 与只读 `TextBox` 接入（头 101→102，599 用例）。 |
| **89** | **styled spans 表达力扩展（斜体 + 混字号）** | 能力缺口（`REQ-20`） | **Phase 45**（2026-11-09） | `Font.italic`、`SpanStyle.italic/size`、`TextMeasurer::Ascent` 最大行框共享基线（608 用例）。 |
| **91** | **GDI 混合字体 `RunSlice` 基线对齐（`REQ-23`）** | 排版缺陷 | **2026-11-15**（`gdi-mixed-font-baseline-and-overhang-design.md`） | `LineBoxGuardActive` 扩展至改变字体参数的非纯前景色 span；GDI 按 `GetTextMetricsW` 基线偏移对齐（注：`I44-7` 旧不变量相应作废）。 |
| **92** | **GDI `tmHeight > LineHeight` 裁切下伸部（`REQ-24`）** | 垂直裁切缺陷 | **2026-11-15**（同上） | 测量/绘制侧补齐斜体与下伸部包容空间并放宽 clip 兜底，消除 `Noto Sans SC @ 15` 底部裁切。 |
| **93** | **`Widget::AutoSize` 浮点高度向零截断（`REQ-22`）** | 亚像素裁切风险 | **2026-11-15**（同上） | 向上取整高度保护非整数 DIP 包络不被静默裁掉 1px。 |
| **94** | **GL/FreeType 字体能力对齐（合成粗体 / 合成斜体 + 中文字体族名解析）** | 跨后端对齐（收编 `#69` / `L45-1` / `C36-4`） | **Phase 46**（2026-11-15） | `GLGlyphAtlas` 饱和观测 + `FontEngine` 双层面池与 `ApplySynthesis`（`w>=551`、`B->O`）+ 单趟惰性 `FT_Get_Sfnt_Name`（`n1-only`、上限 1024）+ `CB-1/2`；10 内部/测试文件，Batch 0→1→2，`615->622`，MinGW/Clang 验证。 |
| **95** | **GL 后端渲染缓存与自动化渲染验证（`GLGlyphAtlas` 扩容淘汰 + `DrawImage` 纹理缓存 + WGL 离屏像素夹具）** | 渲染基础设施（关闭 `#75` ③，关联 `#68` / `#62`） | **Phase 47**（2026-11-16） | `GLGlyphAtlas` 多页（`kDefaultMaxPages=8`）与双路径淘汰 + `GLRenderer` `BindTexture` 脱耦防错与 `DrawImage` 128-bit LRU（`128` 项 / `32 MiB`，单图 `> 2 MiB` 旁路）+ `CaptureBackbufferRGBA` / `HiddenGLWindow`；6 文件 Batch 0→1→2，`622→631`，MinGW/Clang 验证。 |
| **96** | **GL 后端能力与观感对齐收尾（跨屏 DPI / `Descent` · HKCU 字体与多字体回退 · 雾面衬底 · 超大线/弧直传 · `floor` 量化统一 · 内嵌点阵解码）** | 跨后端对齐（关闭 `#75` ①） | **2026-11-26** | `FontEngine` 补 `Dpi()`/`Descent()`/`ResolveGlyph()` 回退链与 `FT_PIXEL_MODE_MONO` 1bpp 点阵解码；`FreeTypeTextMeasurer` 实时同步窗口 DPI 并覆写 `Descent()`；`Win32FontSource` 支持 `HKCU` 用户字体与系统回退表；`GLRenderer` 接入 `SetBackdropSurface`（含 `PFD_SUPPORT_COMPOSITION` / `glBlendFuncSeparate`）、`DrawCoverageGridDirect`（突破 1024 图集上限）、`PushClip`/`DrawFocusRect`/`DrawRoundedRect` 统一 `QuantizeEdge`、`LineSlot` 补原点键与长文本裁剪剔除；四构建链 `651/651` 全绿并通过 `ModelProbe --gl` 实机目视对照。 |
| **80** | **动画驱动连续几何变化与布局管线无接缝**（`CollapsiblePanel` 基准抹零防护 + 父布局 0 帧滞后重排 + 中途 Toggle 基准保护） | 体验缺陷（依赖 #79） | **2026-11-26** | `Widget` 增受保护只读查询 `IsInLayoutArrange()` / `HasParentLayout()`；`CollapsiblePanel` 区分布局期跨轴 `SetSize` 与外部基准定义、防 `fillCrossAxis` 抹零 `m_expandedRect`、父挂 Layout 时交由父布局定位于帧首 `SettleLayoutIfDirty` 0 帧滞后重排，并加 `m_animating` 防中途 Toggle 污染展开基准（651→653）。 |
| **90** | **`SpanStyle::background` 与混排选区按 run 对齐**（`REQ-21`） | 能力缺口 | **Phase 48**（2026-11-19） | `SpanStyle::background` 行内底色块 + 按 run 推进选区高亮（`7f1f49a`，631→638，四构建链 Debug 全绿）。 |
| **48** | **`DrawPolyline` 折线原语（`Path::StrokePath` 精确并集）** | 形态记账（Phase 24 划出） | **Phase 52**（2026-12-11） | 由 `Core/Path.h` + `PathCoverage` `uint64_t` 位掩码精确并集收口，消除多段折线交汇接缝残差。 |

### 🔲 待做（未闭环 / 已立项排期 —— 按顺位）

| # | 项 | 类型 | 顺位 / 状态 | 备注 |
|---|---|---|---|---|
| **82** | **`Home`/`End` 改「视觉行首 / 行尾」+ `Ctrl+Home`/`Ctrl+End` 承担全文首尾** | 缺失能力（Phase 38 `D38-H ⓐ` 挂账） | **④**（低顺位） | `KeyDownEvent::IsCtrlDown()` 与 `OnKeyDown` Ctrl 分支已就绪；`Shift+Home/End` 需同步重定义。**重启条件** = 首个需要行级键盘导航的真实消费者出现。 |

### ⬜ 记账（形态 / 架构边界 —— **不在待做队列**）

> 原 `#49–#52`、`#55`、`#57–#67` 已全部完成并迁入上表；以下保留真正未实现或有意划出的架构边界与低优分组清单。

| # | 项 | 类型 | 顺位 | 备注 |
|---|---|---|---|---|
| **44** | **后端可替换性边界**（`M-4` 已于 Phase 26 收口；剩余 **`M-1`** TextMeasurer 纯抽象化、**`M-2`** FontHandle / 纹理资源管理升级） | 架构边界记账 | — | 其余已就绪面与历史验证口径见 Phase 26 文档。**重启条件 `R-1..R-5`**：第二个非 Win32 后端 / Direct2D 启动、硬件纹理图集跨窗口共享、或独立渲染进程架构需求出现。 |
| **45** | **3D 渲染扩展边界**——3D 不进入 ECDI Core Rendering Pipeline | 架构边界记账 | 最低 | 保持与 2D UI 管线解耦，真实 3D 场景一律走旁路独立表面（SwapChain / NativeViewport Host）接入。 |
| **47** | **逐文件自定义图标** | 形态记账（Phase 21 有意划出） | — | `SHGFI_USEFILEATTRIBUTES` 按属性/扩展名解析，刻意不读 `.exe`/快捷方式内嵌或 per-folder 自定义图标。**重启条件**：出现依赖真实逐文件缩略图/内嵌图标的文件管理器类消费者。 |
| **53** | **渲染表现力扩展群**（非对称圆角 · 阴影/发光 · 逐边边框 · 字距/小型大写） | 能力缺口记账 | 按外部需求重估 | 原群内「富文本 styled spans」已于 2026-11-07 拆出另立 **#88**（Phase 44/45 关闭）；其余小原语随真实外部消费需求逐项触发评估。 |
| **54** | **文本动画原语**（打字点 / 脉冲指示等逐帧文本动画） | 能力缺口记账 | 不立项 | 应用侧以 `SetText` + Timer 可充分替代。**重启条件**：出现高频跨控件通用需求或应用侧实现成本实证过高。 |
| **56** | **半透明图像与雾面材质的按源 alpha 合成** | 能力缺口记账（Phase 32 已知限制） | 不阻塞 | 当前 `DrawImage` 雾面分支将半透明像素先同清屏色合成后整体按 A=255 写回。**重启条件**：雾面窗内出现真实半透明图像/插画消费者时，沿 K② 预乘规则补做按源 alpha over。 |
| **68** | **代码审计余量项**（`M2/M19/M24/L3/L5/L12/L13` 共 **7 项**未修 + GL 目视项） | 审计逐条记账（见 `framework-implementation-audit.md`） | 按需随手 / 等消费者 | 批十/十一与前序阶段已收口 `M1/M5/M6/M7/M9/M10/M12/M13/M14/M16/M18/M20/M21/M22/M23` 及 `L1/L2/L4/L6/L7/L9/L11/L14`；`L8` 刻意保留原契约；GL 侧 `M13/M16/L14` 与 `#62` 接线人工目视项可随 Phase 47 自动化像素验证逐步转机测。 |
| **73** | **Win32 消息面缺口群（15 项打包）** | 能力缺口记账 | 不立项 | 含 `WM_ACTIVATE`、中/右键双击、键盘 repeat/扩展键、滚轮精细刻度/横向滚轮等（`KeyCode.h:8` 多媒体键注释已于 2026-10-25 订正）。**重启条件**：逐项按真实消费者需求拆出立项。 |
| **74** | **API / 控件面缺口群（打包）** | 能力缺口记账 | 不立项 | 含 z-order 运行期调整、显示器枚举/工作区 API、模态/最大化事件与多窗口生命周期外延（`PlatformWindow.h` 注释已于 2026-10-25 改指 `SetBounds`）。**重启条件**：逐项按真实消费者需求拆出立项。 |
| **75** | **渲染 / GDI 资源残留群（打包）** | 渲染残留记账 | 按家族归属 | ① ~~GL `PushClip` `lround` vs GDI `floor` 分叉~~（✅ **#96 已关闭**）；② `DrawLine` 独立路径边界；③ ~~`GLGlyphAtlas` 满图集圆弧丢失~~（✅ **Phase 47 / #95 已关闭**）；④ 半透明雾面限制同 `#56`。 |

## 8. 修订记录

- v2.127（2026-12-16）**Phase 53（动画系统表达力升级与平台 Shell 能力，关闭 `REQ-26` + `REQ-19-B`）实施并收口（用例 `688 → 702`，公共头 `105` 不变，文档 `236 → 237`）**：① `PlatformWindow` / `Window` / `Win32PlatformWindow` 新增 `RevealInFileManager` 与 `OpenExternal`（含参数校验与 `ShellExecuteFn` 测试缝）；② `AnimationManager` 新增 `SetDurationScale` / `SetReducedMotion`（0 倍率或无动效模式同步直达终值、零 timer）；③ `Easing` 新增 `CubicBezier` 与 `EasingCurve`（含 Fluent 2 预设），`Animation` 新增 `delay` 与解析解 `SpringAnimation`（同 token 替换自动继承速度）；④ `PaintContext` 新增 `PushOpacity`/`PopOpacity` 栈，`Widget` 新增 `SetOpacity`/`SetTranslation`；⑤ `CollapsiblePanel` 覆写 `ClipsChildren()` 并开放时长/曲线/弹簧/逐帧回调/裁剪揭示/内容淡入淡出与 `SyncExpandedSizeFromContent`。
- v2.126（2026-12-11）**Phase 52（自由曲线与贝塞尔矢量路径）实施并收口（用例 `678 → 688`，公共头 `104 → 105`，文档 `235 → 236`，关闭 `#48`）**：① 新增 `ECDI/Core/Path.h`（`MoveTo`/`LineTo`/`QuadTo`/`CubicTo`/`Close` + `FillRule::NonZero/EvenOdd`）；② 贯通 `PaintContext::StrokePath/FillPath` → `RenderCommand` → `Renderer` DPI 缩放 → `RenderingBackend` / `RecordingBackend`；③ 实现纯 CPU `PathCoverage`（自适应 De Casteljau 细分、`uint64_t` 精确并集描边消除接缝、超采样扫描线填充），接入 `GDIBackend` 与 `GLRenderer` 并通过 `PathTests`（10 用例含 GDI/GL 双端像素对比）。
- v2.125（2026-12-11）**Phase 51（API 易用性与移植前减债）实施并收口（用例 `670 → 678`，公共头 `102 → 104`，文档 `234 → 235`）**：① `Widget::EmplaceChild<T>` / `Widget::SetLayout<L>`、`Window::Show()` 自动结算脏布局与聚合公共头 `ECDI/ECDI.h`；② `cmake/ECDIGuiApp.cmake`（`ecdi_configure_gui_app`）支持用户侧直接以标准 `int main()` 启动 GUI 应用（`MinimalApp` 已迁移，零 `<Windows.h>` / `wWinMain`）；③ `Application` 引入原子 `RunState` 状态机与 `IsRunning()` 修复 `Run()` 前 `Exit()` 语义；④ 引入 `TextInputTarget` 与 `Widget::AsTextInputTarget()`，移除 `Window.cpp` 对 `TextBox.h` 与 `dynamic_cast<TextBox*>` 的耦合；⑤ 将 `audit/` 纳入 `.gitignore`。
- v2.124（2026-12-11）**Phase 48（#90）、平滑滚动（#32 部分）、Phase 49 与 Phase 50（REQ-25）台账收口与四链终验确认（用例 670，公共头 102，文档 234）**：① 将 `#90`（Phase 48，`7f1f49a`，631→638）由「🔲 待做」迁入「✅ 已完成」；② 更新 `#32` 记账为平滑滚动已实现（`24fb1ff`，638→646），保留惯性/弹性滚动；③ 同步 Phase 49（`df92202`，653→664）与 Phase 50（`b526b61`，664→670，`REQ-25`）四构建链 Debug 全绿状态；④ 完成 `doc_lint` L01/L02 卫生修复与根目录临时产物清理。
- v2.123（2026-11-26）**#80（动画驱动连续几何变化与布局管线无接缝）实施并由「🔲 待做」迁入「✅ 已完成」（用例 `651 → 653`，公共头 `102` 不变）**：`Widget` 增 `protected` 只读查询 `IsInLayoutArrange()` / `HasParentLayout()`；`CollapsiblePanel` 修复 `VerticalLayout`/`HorizontalLayout` `fillCrossAxis` 抹零展开基准与中途 Toggle 污染基准缺陷，父挂 Layout 时由 `Widget::SetSize` 置脏根布局并在帧首 `SettleLayoutIfDirty` 实现 0 帧滞后同步重排（新增 `FillCrossAxisDoesNotWipeBasis` 与 `AnimationDrivesParentLayoutZeroLag` 2 条测试）。
- v2.122（2026-11-26）**#96（GL 后端与 GDI 后端对齐收尾）实施并收口（用例 `646 → 651`，公共头 `102` 不变，关闭 `#75` ①）**：① `FontEngine` + `FreeTypeTextMeasurer` 补 `Dpi()`/`Descent()` 与跨屏实时 DPI 同步；② `Win32FontSource` 支持 `HKCU` 用户级字体与绝对路径解析，并经 `FontSource::FallbackFontFiles` + `FontEngine::ResolveGlyph` 落地 CJK/符号多字体回退链；③ `GLRenderer` 接入 `SetBackdropSurface`（`PFD_SUPPORT_COMPOSITION` + `glBlendFuncSeparate`）、`DrawCoverageGridDirect`（超大线/弧突破 1024 上限）、`PushClip`/`DrawFocusRect`/`DrawRoundedRect` 统一 `QuantizeEdge`（`floor`）、`LineSlot` 补 `originX/originY` 与 `DrawText` 裁剪剔除；④ `FontEngine` 补齐 `FT_PIXEL_MODE_MONO` 1bpp 内嵌点阵解码对齐 GDI 小字号宋体清晰度；⑤ `ModelProbe` 增 `--acrylic` 目视开关，四构建链 `651/651` 通过且实机对照确认。
- v2.121（2026-11-16）**Phase 47（#95 GL 后端渲染缓存与自动化渲染验证）Batch 0/1/2 全部实施并由「🔄 待做」迁入「✅ 已完成」（用例 `622 → 631`，公共头 `102` 不变，关闭 `#75` ③）**：6 文件落地（`GLGlyphAtlas` 多页与双路径淘汰、`GLRenderer` `BindTexture` 脱耦防错与 `DrawImage` 128-bit LRU/`2 MiB` 旁路、`CaptureBackbufferRGBA`、`HiddenGLWindow`），MinGW 与 Clang 零警告构建且 631 用例实测验证（0 WGL 守卫触发，除 4 项沙盒隔离 `ChildProcess`/`DesktopLayer` 外全数通过）。
- v2.120（2026-11-16）**Phase 47（#95）详设 `v1.0 → v1.1` 吸收复审 `3×P1+5×P2` 并放行实施**：补 `<compare>`、`DrawImage` 命中改走 `BindTexture`、`Upload` 0 句柄 `Warning`+早退、`EvictImageCacheFor` LRU 规约与 `UsedPixels()` 语义，启动 Batch 0→1→2 实施。
- v2.119（2026-11-16）**Phase 47（#95）初设 `v1.2 → v1.3` 通过放行，并落盘详细设计 `v1.0`（`docs/dev/phase47-gl-cache-and-verification-detailed-design.md`）**：① 初设补钉 `IsSlotAlive` `slot.texture == p.texture` 句柄一致校验与 `GetOrCreate` 命中 `TouchSlot`、`Initialize`/`AllocatePaged` 共用 `EnsurePageTexture`；② 详设给出 6 文件逐成员/逐方法规约（含 `Upload` 切纹理前保守置 `m_boundTexture=0` 防脱耦）与 Batch 0→1→2（`622 → 631`），`docs/` 追踪 `220 → 226`。
- v2.118（2026-11-16）**Phase 47（#95）初步设计 `v1.1 → v1.2`（吸收复审 `2×P0+3×P1+5×P2` 并恢复 §1.3 接口清单）**：① `Texture()` 明确定位于 `Page 0` 与 `BeginFrame` 绑定；② 补 `EnsurePageTexture` 失败路径与 `residentKeys` `O(页内槽)` 清理；③ 补回 `GLRenderer` 三槽 `IsSlotAlive`+`TouchSlot` 重建；④ `DrawImage` 进入即 `m_boundTexture=0` 保守失效；⑤ 修正 `docs/` 追踪 `220→225` 口径及 `IsSlotAlive` 无头 `m_ready` 守卫、`m_pendingBoundaryEvict` 清零。
- v2.117（2026-11-16）**Phase 47（#95）初步设计 `v1.0 → v1.1`（吸收一轮审稿 `2×P0 + 4×P1 + 5×P2` + 补充探针）**：① `P0-1` 帧边界 LRU 改调 `glDeleteTextures` 真实释页，仅帧内极端重置禁删句柄；② `P0-2`/`P1-1~4` 补全 `BindTexture` 唯一同步、去 `const`、`PageState`/`Allocate` 单页分工、`!m_ready` 护栏及 `CaptureBackbufferRGBA` 失败契约；③ `P2-1~5` 补 3 字号并发与 `512²` 实测并收紧图像旁路至 `2 MiB`、给齐像素容差模板、拆 `TestWindowHelpers.h`（6 文件）并统一 `docs/` 追踪 `220 → 225`。
- v2.116（2026-11-16）**Phase 47（#95）`O47-1`～`O47-3` 实机探针归档 + 初步设计 `v1.0` 落盘待评审（`docs/dev/phase47-gl-cache-and-verification-preliminary-design.md`）**：① `O47-1` 实证未 Show `WS_POPUP` 在 `SwapBuffers` 前可零抢焦读回全彩（`SwapBuffers` 后必归零，`DIB 1.1` ±1/255 舍入差）；② `O47-2` 实测 `2500 CJK×4 @20px` 占 5 页，据此锁定 `kDefaultMaxPages = 8`（16 MiB 上限，`Page 0` 保护）；③ `O47-3` 实测 `DrawImage` 128-bit 哈希提速 `2.0～5.8×`，定标 `128` 项 / `32 MiB` LRU 与 16 MiB 单图旁路，5 文件 / `+9` 用例（`622 → 631`），文档 `224 → 225`。
- v2.115（2026-11-16）**Phase 47（#95）需求稿 `v1.0 → v1.1`（吸收一轮审稿意见并完成用户 `D47-1`～`D47-4 = ⓐ` 拍板）**：① 补钉 `D47-1 ⓐ` 淘汰时机与帧内一致性（常规仅帧边界 `BeginFrame` 淘汰，极端单帧超全池不删 `GLuint`、`glFlush` 后就地重置并递增 `epoch`）；② `D47-2 ⓐ` 明示 **`stride` 不入键**；③ 删去兼容分支歧义，硬性承诺保留单页 `Allocate` 原契约；④ 以保护 `Page 0` 为 `O47-2` 默认前提、增 `T47-2` 固定 DPI 护栏，测试增量微调为 `+7～12`；⑤ 记录用户全数拍板 `ⓐ`，待 `v1.1` 复审后启动 `O47-1`～`O47-3`。
- v2.114（2026-11-15）**启动 Phase 47（#95 GL 后端渲染缓存与自动化像素验证）：落盘需求稿 v1.0（`docs/dev/phase47-gl-cache-and-verification-requirements.md`）**。① 建立 `K47-1~9` 源码事实矩阵，梳理 5 类图集消费者 UV 耦合及 `Image` 值拷贝防误命中约束；② 立项四道决策闸门 `D47-1~4` 与三项实测探针 `O47-1~3`（含 Windows WGL `glReadPixels` 稳定性与防抢焦载体探测），设计文档数升至 `224`。
- v2.113（2026-11-15）**Phase 46（#94 GL/FreeType 字体能力对齐）Batch 0/1/2 全部实施并由「🔄 待做」迁入「✅ 已完成」（用例 615→622，公共头 102 不变）**。① 落地 10 内部/测试文件：`GLGlyphAtlas` 饱和观测、`FontEngine` 双层面池与 `ApplySynthesis`（`w>=551`、`B->O`）、单趟惰性 `FT_Get_Sfnt_Name`（`n1-only`、上限 1024）、`Win32FontSource::EnumerateInstalledFiles` 与 `CB-1`/`CB-2`；② MinGW 与 Clang 双链零警告构建且 622 用例运行验证（`0` 守卫触发，除 4 项沙盒受限 `ChildProcess`/`DesktopLayer` 外全部通过，公共指标同步至 `622`）。
- v2.104（2026-11-15）**后端对齐立项排期：新立 #94（Phase 46 · GL 字体能力对齐：合成粗体 / 合成斜体 + 中文字体族名解析，需求稿 v1.0 落盘）与 #95（Phase 47 · `GLGlyphAtlas` 扩容淘汰 + `DrawImage` 纹理缓存 + GL 自动化渲染验证，排期挂号）**。
- v2.103（2026-11-15）**#91 闸门 1ⓐ 的真实代价实测 + `I44-7` 契约破坏登记 + 三处瑕疵修正**（外部评审（Miao）对 v2.102 落地的验收入口）。① ★★ **裁决 = ⓑ 承认契约破坏，不采用「先改测试再改实现」的默认路径**。
- v2.102（2026-11-15）**#91（`REQ-23`）、#92（`REQ-24`）、#93（`REQ-22`）随三闸门拍板（`1ⓐ + 2ⓑ + 3ⓐ`）完成实现与测试验证，并由「🔲 待做」迁入「✅ 已完成」**。① **源码落地**：`LineBoxGuardActive()` 扩维至任意改变解析 `Font` 的非空 span（纯 `foreground` 除外）
- v2.101（2026-11-15）**新立 #91（`REQ-23` GDI 混合字体 `RunSlice` 未按基线对齐）、#92（`REQ-24` GDI `tmHeight > LineHeight` 致 `AutoSize` + `PushClip` 裁切下伸部）、#93（`REQ-22` `Widget::AutoSize` 浮点向零截断）并落盘方案细化稿 `docs/dev/gdi-mixed-font-baseline-and-overhang-design.md`（v1.0，待三闸门拍板）**。
- v2.100（2026-11-09）**新立 #90（`SpanStyle` 缺 `background` —— 行内 code 画不出底色块）：登记不立项、待拍板**。① **来源** = harness 能力需求账本 `REQ-21`（`D:\Project\ECDI_fake_harness\docs\ecdi-capability-requests.md:916-931`，本仓已读原文并逐项对码核验）。
- v2.99（2026-11-08）**#89 初设稿 v1.1 → v1.2：评审补增 P1 吸收（P0-3 修法引入的激活判据不一致——v1.1 §3.1 把判据说反了）**。① **缺陷**：`EffectiveLineBoxFont` 判据 = `HasActiveSpans()`（`TextWidget.h:199-201`，无 echo/composing 条件），而 TextBox 绘制侧三站点（`TextBox.cpp:495` / `:526` / `:1536`）
- v2.98（2026-11-08）**#89 初设稿 v1.0 → v1.1：初设评审吸收（结论 = 不放行进详设；P0×3 / P1×5 / P2×6 全部逐条回码亲核后处置）；闸门改判 = 2 可签（附条件满足）/ 4 随本版可签 / 5 修后可签 ⓐ**。
- v2.97（2026-11-08）**#89 初设稿 v1.0 落盘待评审（`docs/dev/phase45-styled-spans-expressiveness-preliminary-design.md`）；三闸门推荐裁决页待签字；用例锚显式改锚 608**。
- v2.96（2026-11-08）**#89 需求稿 v1.3 → v1.4：勘察轮落盘（O45-1..4 读数 + O45-5 建议；探针与原始输出 = .workbuddy/spike/p45/，汇总 = o45-findings.md）**。
- v2.95（2026-11-08）**#89 需求稿 v1.2 → v1.3：闸门 1 / 3 签字落记录（本 Phase 签字纪律首次执行——「日期 + 结论 + 圈选项」三要素齐全）**。① **闸门 1 ✅（用户，2026-11-08）**：斜体重启追认「确认」，无圈选项。
- v2.94（2026-11-08）**#89 需求稿 v1.1 → v1.2：评审二轮结论 = 放行进初设（P0×0 / P1×2 / P2×4 修毕，评审明示不必再开评审轮）；评审并自撤上轮两处误判**。① **P1-1**：T45-3 与 C45-3 判据矛盾（C45-3 已带浮点守卫、T45-3 裸 Σ ⇒ 同高相 float32 必失败）——T45-3 拆两相（同高相 = `lineHeight × n` 逐位相等 / 异高相 = 逐行 max + 按声明序 Σ）。
- v2.93（2026-11-08）**#89 需求稿 v1.0 → v1.1：外部评审吸收（结论 = 不放行进初设；P0×4 / P1×6 / P2×5 全部逐条回源码亲核后处置）；闸门 1·3 可签 / 2·4·5 缓**。① **P0-1 引用订正**：L44-2 / L44-8 延后账本行实在 `phase44-styled-spans-preliminary-design.md:370` / `:376`（需求稿 §7 `:283` 另有 L44-2 行）
- v2.92（2026-11-08）**新立 #89（富文本 styled spans 表达力扩展——斜体 + 混字号）并当日立项 Phase 45：需求稿 v1.0 落盘待评审（本批仅文档，零源码 / 零用例改动）**。① **来源** = Phase 44 延后账本 **L44-2 / L44-8** 重启（`phase44-styled-spans-detailed-design.md:370` / `:376`）
- v2.91（2026-11-08）**Phase 44（#88 富文本 styled spans）实施收口全链通过（用例 588 → 599，公共头 101 → 102）**。① **两批落地**：批 1 提交 `a78ce3b`（`TextSpan.h` + `TextWidget` 基础状态机与 `BuildRunsForRange` 切片 + T44-1..9/11，588 → 598）；批 2 `TextBox` 行表版本维 + 只读渲染与选区/复制通道 + T44-10（598 → 599）。
- v2.90（2026-11-07）**#88 详细设计稿 v1.0 完成落盘待评审；四处载体设计文档规模锚点升至 216**。① **上游闭合**：初设稿 v1.4 评审 PASS，四道闸门与 O44-1..4 勘察全部落实。
- v2.89（2026-11-07）**#88 初步设计稿 v1.3 复审吸收（2×P1 / 5×P2 全收）订正为 v1.4（v1.3 复审意见已修，修后进详设）**。① **P1-A（docs 计数去重）**：`docs=215` 已包含本初设稿（需求稿 v1.3 时为 214），纠正初设稿 §6.1/§6.2 与总账 #88 行把本稿再加一次写成「215→216」的重复计数（改为本稿 214→215 已兑现，后续详设稿立项时再 215→216），消除落地 L13 变红隐患。
- v2.88（2026-11-07）**#88 初步设计稿 v1.2 复审吸收（1×P1 / 5×P2 全收）订正为 v1.3（v1.2 复审意见已修，待复审）**。① **新 P1（`HasActiveSpans()` 身份量从变更计数器订正为真实串内容身份，#85 方法论）**：v1.2 用 `TextRevision()`（`m_textRevision`，`TextWidget.h:146`）判活，但它是变更调用计数器而非串身份，全仓 13 处 `MarkTextChanged()`（含两个 `SetText` 重载）
- v2.87（2026-11-07）**#88 初步设计稿 v1.1 复审吸收（3×P1 / P2 全收）订正为 v1.2 待复审**。① **P1-1（候选 ④ 取舍闭合与概念厘清）**：纠正 7px 为 GL 链内不同 run 之间的行内基线偏置（intra-chain inter-run baseline offset）
- v2.86（2026-11-07）**#88 初步设计稿 v1.0 审核吸收（2×P0 / 5×P1 / P2 全收）订正为 v1.1 待复审；四道闸门与 O44-1..4 勘察全部亲核落地**。① **四道闸门裁定落盘**：闸门 1 = 确认 ⓐ 原子入口 `SetStyledText`（事实排除 ⓑ 流式资格），结构排除 size；闸门 2 = 暂缓斜体记账 L44-8（规避 GDI 合成斜切 vs GL 跨链分歧与 8 类站点扩散）；闸门 3 = 锁同字号；闸门 4 = 拆两问：4-① 收只读 TextBox 显示接入（消费者主路径 K17）
- v2.85（2026-11-07）**#88 需求稿 v1.2 复审结论 = 技术裁决面已稳、余为记账/口径问题，仍不进初设（新抓 1×P1 + 3×P2）；v1.3 已修，状态维持「待事实勘察 / 闸门待重裁」**。① **复审核实面**：上轮 5/5 落实判定全 ✅（P0 修得比要求更彻底——C44-7 把 release 语义改「丢 spans」并明写不得套 D40-L-3 重建口径；T44-4 读出相到位）
- v2.84（2026-11-07）**#88 需求稿 v1.1 复审结论 = 仍不进初设（新抓 1×P0 + 1×P1 + 3×P2）；v1.2 已修这 5 项，状态「待事实勘察 / 闸门待重裁」不变**。① **复审核实面**：v1.0 评审 13/13 落点判定全 ✅（P0-3 标 ⚠️ 因 ⓑ 引新矛盾）
- v2.83（2026-11-07）**#88 需求稿 v1.0 外部评审结论 = 不进初设；修订 v1.1 已落盘（评审全量吸收），状态改「待事实勘察 / 闸门待重裁」（条 74：状态由评审结论决定）**。① **评审规模** = P0×3 + P1×7 + P2×3 共 13 项，全部吸收进 v1.1（§8 修订记录逐项对账）；评审全程只读，K1–K14 行号全命中、方案 A/D9、红线 1、§5.1 无新增 layout-dirty 源、模板同构 Phase 43 等保留项确认。
- v2.82（2026-11-07）**#88 立项 Phase 44 · 需求稿 v1.0 落盘待评审**。① **文档** = `docs/dev/phase44-styled-spans-requirements.md` v1.0（三件套首件）：事实矩阵 K1–K14 全部对 HEAD `c137400` 亲核 · 方案 A（run 模型 + 每 run 一条既有 DrawText 命令）采纳、B/C/D/E 拒 · 决策 D44-1..7 倾向稿 · 契约 C44-1..6 · 测试 T44-1..9（+9 / 588→597，含 2 负对照）
- v2.81（2026-11-07）**新立 #88（富文本 styled spans —— 段内内联样式）：用户拍板另立项 + 「第二消费者」口径澄清**。
- v2.80（2026-11-05）**新立 #87（`CursorShape` 值域只有 `Arrow` / `IBeam` —— 第三种光标形态没有合规通路）并当日实施**。① **来源** = harness 能力需求账本 `REQ-19-A`（本仓**已读原文**、非转述）；② **归属判据** = 自述四段通路（`Widget::GetCursor` → `PlatformWindowHost::OnQueryCursor` → `WM_SETCURSOR` → `::SetCursor`）
- v2.79（2026-11-04）**新立 #86（IME「无组合直插」没有通路 —— 中文全角标点打不进）并当日快修收口；四链终验与实机验收待用户侧**。① **来源 = harness 能力需求账本 `REQ-17`**（`D:\Project\ECDI_fake_harness\docs\ecdi-capability-requests.md:727-742`，本仓已读原文、非转述）；现象 = 中文模式打「，。
- v2.78（2026-11-03）**#85 定案并快修实施 —— 前置状态已定位 = 跨越最小化态；修法为「离开最小化时重算非客户区」，边距值与阴影零改动**。① **触发器矩阵（全自动，零人工点击）**：`最小化→最大化` **白（95.0%）** / `还原→最大化` **不白** / `隐藏→显示最大化` **不白** / `改尺寸→最大化` **不白** / 仅重画**仍白** ⇒ 触发器 = **跨越最小化态**，此前「最大化触发」「100% 有 125% 无」「边距取值是唯一变量」「缓冲 alpha 污染」**四说全部作废**。
- v2.76（2026-11-03）**#85 机理订正 —— 原判断被实测推翻，三条结论全部收回**：① 作废「最大化触发」「100% 有 / 125% 无」「边距取值是唯一变量」三说（同一窗口、同一块屏、不改变最大化状态下即可双向切换，见 ③）
- v2.75（2026-11-03）**新立 #85（最大化窗口整窗白化——DWM 顶边延伸 × GDI alpha=0）**：待做区由 2 条增至 **3 条**（#80 ③ · #82 ④ · **#85 ⑥**）。① 来源 = harness 消费工程实测（最大化 → 点顶栏 `≡` 收起侧栏 → 整窗变白）
- v2.74（2026-11-01）**Phase 43 全链收口（#84 滚动条双轴厚度）—— #84 迁入「✅ 已完成」，待做区回到 2 条（#80 ③ · #82 ④）**。① 实施 = 单批 3 文件（`ScrollView.h` +9/−2 · `ScrollView.cpp` +27/−12 · `ScrollViewTests.cpp` +117），产品码合计 **+36 / −14**；② 用例 **580 → 584**（T43-1/2/3/4 四条入库）
- v2.73（2026-11-01）**Phase 43 详设稿 v1.0 落盘 + 需求 v1.2 → v1.3 + 初设 v1.1 → v1.2（详设期订正；本轮仅文档，零源码 / 零用例改动）**：① ★★ **详设期抓到一处夹具归属错误（照错稿施工必红）**：P4 是 `12 / 4` 夹具的算例，却被挂在 **T43-2**（`4 / 12`）
- v2.72（2026-11-01）**Phase 43 初设 v1.0 → v1.1 + 需求稿 v1.1 → v1.2（测试矩阵补洞；本轮仅文档，零源码 / 零用例改动）**：① ★★ **初设审核抓到一处硬伤**：v1.0 的 R1「任何单处漏改必红」**是空中楼阁**——`NeedsVerticalBar` 的 `return nV1 || (m_contentH > tH)`（`ScrollView.cpp:220`）
- v2.71（2026-11-01）**Phase 43 初设稿 v1.0 落盘（本轮仅文档，零源码 / 零用例改动）**：① **形态**：`BarThickness()` 拆 `VerticalBarThickness()` / `HorizontalBarThickness()`（**private**），**实质改动 4 处**（S1 `ScrollView.cpp:218` / S4 `:255` / S5 `:272-273` / S6 `:279-280`）+ **仅换名 2 处**（S2 `:239` / S3 `:248`）
- v2.70（2026-11-01）**Phase 43 需求稿 v1.0 → v1.1（审核 3 条吸收 + 三道闸门落盘；本轮仅文档，零源码 / 零用例改动）**：① ★★ **补漏（最重要）**：仓内 `framework-implementation-audit.md` **M5**（`:477-478`「`ScrollView` 用垂直条厚度代表水平条」，建议 `BarThickness(orientation)`）
- v2.69（2026-11-01）**Phase 43 立项（#84 滚动条双轴厚度）—— 需求稿 v1.0 落盘（本轮仅文档，零源码 / 零用例改动）**。① **来源**：消费工程 `ECDI_fake_harness` 能力需求账本 **v4.4 ②**（2026-11-01）里一条被标注为「上游判据」但**未立案**的观察（原文「`BarThickness()` 读竖条却供双轴占位」）。
- v2.68（2026-10-30）**Phase 42 全链收口（#81 Window 级浮层根 Overlay Root 与 Light Dismiss）—— #81 迁入已完成区**。① **四批施工**：批 0 测试基建 + 数据类型（556 → 558，新增公共头 OverlayTypes.h，产品码 zero-delta）→ 批 1 双根拓扑与三层 Panel 挂载（561）→ 批 2 命中派发与公共 API（566）→ 批 3 交互闭环与生命周期安全（**572**）
- v2.67（2026-10-30）**看板补账 + 台账卫生（#79 之后的对账面收尾）—— 本轮只改文档，零源码 / 零用例改动**。① **看板补账 15 行**：`docs/dev/README.md`「✅ 已完成」表补 **10 行**（Phase 31 / 32 / 33 / 34 / 36 / 37 / 38 / 39 / 40 / 41——逐行 = 机制摘要 + 台账 / harness REQ 交叉引用 + 三链读数 + 用例 / 公共头 / API / CMake 增量）
- v2.66（2026-10-30）**待做区账实核对（#79 补迁区）—— 「改状态文字 + 移区」只做半边，历史上第 5 次同类**。① **触发**：Phase 41 收口轮的 v2.65 版本行写「#79 迁入已完成区」，实测 §7.9 **待做区 #79 行仍在**（已完成区当时只有 41 / 42 / 43 / 46 / 76 / 77 / 78 / 83 / 69–72）
- v2.65（2026-10-30）**Phase 41 全链收口（#79 帧级布局 / 重绘失效结算管线）—— #79 迁入已完成区**。① **三批施工**：批 0 测试基建（547，产品码零改动）→ 批 1 机制 + 契约 + 翻转（554）→ 批 2 同族收敛（**556**），四构建链（MSVC / Clang / ClangCL / MinGW）全绿由用户侧验收。
- v2.64（2026-10-30）**Phase 41 立项（#79 帧级布局 / 重绘失效结算管线）—— 需求 v1.2 + 初设 v1.1 落盘 + 两处历史文档订正（本轮仅文档，零源码改动）**。① ★★ **契约裁决先行已兑现**：`Widget.h:147-149`（`AutoSize`「不 Arrange、不 Invalidate……布局/重绘由调用方负责」）· `:201-203`（`SetVisible` 注释 ③「不扩大到 `SetSize`/`SetPosition`/`SetText`」）
- v2.63（2026-10-29）**待做区账实核对 —— #69 / #70 / #71 / #72 四条已完成项补迁区，待做区由 8 条缩到 4 条**。① **触发**：选型时按本账原文逐条核对（不凭记忆），发现四条的性质早已是「已实施」而位置仍在「🔲 待做」——**「改状态文字 + 移区」只做了半边**（条 112 纪律，历史上第 4 次同类：v1.42 的 `HICON`→`Image`、v1.54 的 #43、v1.31 的 #42）。
- v2.62（2026-10-29）**Phase 40 全链收口 —— #83 关闭（迁 §7.9「✅ 已完成」），待做区剩 #69–#72 / #79–#82**。① **两批 + 一次负对照**：批 1 = 基础设施（两个公共头 + `TextBox.h` + 表设施 + 三后端 5 参 + 三量具 override + 4 条用例）⇒ **13 文件 / 655 insertions / 0 deletions**（`TextMeasurer.h` 是**纯 64 行新增**，4 参 `FitText` 与其默认体**一字未动**）
- v2.61（2026-10-29）**Phase 39 全链收口 —— #78 关闭（迁 §7.9「✅ 已完成」），#83 留在待做**。① **两批 + 一次负对照**：批 0 只加测试（531 → **538**，HEAD 先绿采 golden，**零回填**）→ 批 1 产品码四文件（`UTF8.h` +14/−0 · `UTF8.cpp` +13 · `TextBox.cpp` +5 · `TextMeasurer.h` +2）→ **538/538 全绿**（四构建链）。
- v2.60（2026-10-29）**Phase 39 立项（#78 UTF-8 码点索引 O(N²)）+ 需求稿 v1.0 落盘 + 新立 #83（折行支 O(L·N)）**。① ★★ **#78 原文逐条对码后订正两条、保留两条、新增一条**：**保留** ⓐ（`RecalculateLines` 循环体每码点两次换算 ⇒ O(N²)，现 `TextBox.cpp:481-489`；原文行号已因 Phase 38 重写全部漂移）· ⓓ（单点换算不在范围）
- v2.59（2026-10-29）**Phase 38 全链收口 —— #77 关闭（迁 §7.9「✅ 已完成」）+ #78 前置解除**。① **六提交**：`e254094`（四稿 + 详设 v1.1）→ `f013e7e` 批 0（**515/515**，只加测试的基准采集）→ `938c70d` 批 1（**516/516**，`TextWidget` 侧 add-only）→ `7a43a15` 批 2（**523/523**，行表换芯 + 接线合并落地）→ `89474cd` 批 3（**528/528**，接线断言）
- v2.58（2026-10-29）**Phase 38 详设 v1.0 → v1.1（同日独立对码复核：三项实质订正）+ 需求/初设/审核/详设四稿入库**。① ★★★ **`ownedEnd` 取值订正（`= b` → `= nextScan`）**：`FindLastSoftBreak` 对空格断点与 CJK 断点返回位置语义不同（前者空格后一位、后者字后一位），⑦ 终化（`TextWidget.cpp:299-303`）
- v2.57（2026-10-28）**Phase 38 初设 v1.0 → v1.1 → v1.2（外部评审「有条件通过」吸收 + 落盘后自查证伪一条论证）+ 需求稿 v1.1 → v1.2（上游回流订正）· #82 不变 · 未改任何源码**。
- v2.56（2026-10-28）**Phase 38 初设 v1.0 落盘 —— 需求 §7 闸门七项逐条收口（待评审）+ 新立 #82（D38-H 占号）**。① **闸门一 `LineRange` 新契约全文 = 两口径分立**：`LineRange(i)` 取**归属** `{startCp, ownedEnd}`（编辑器可达性三面 = 命中 `TextBox.cpp:789-791` / 选区 `:1388-1398` / IME 下划线 `:1412-1421`）
- v2.55（2026-10-28）**新立 #78–#81（外部性能分析对码复核的净增量）+ 已落地/在册项的反驳留痕 + 两条评估否决**。① **来源**：用户转来外部（Gemini 4 Argon）对「复杂程序性能瓶颈与体验退化」的分析，要求结合仓库现状评估；**复核方式 = 逐条对码 + 对本表对账**（**未改任何源码**，纯只读复核）。
- v2.54（2026-10-28）**Phase 38 需求稿 v1.0 → v1.1（外部评审「有条件通过」吸收——P0×5 + P1×9 + P2×3 全落稿，待复评）**。评审方抽查约 40 个行号锚点**全部属实**、核 HEAD `6a3807b` / 公共头 100、并实跑 `ecdi_tests.exe` = **513 passed**（★ ECDI 侧本日未自跑，此为评审侧实测）。
- v2.53（2026-10-28）**新立 #77（`TextBox` 编辑器内软折行 = Phase 29 O2 兑现）+ Phase 38 需求稿 v1.0 落盘（待评审）**。① **来源 = harness 账本 `REQ-15` 落点摘要**（维护者转述，★ **ECDI 侧未读对方仓原文**，条 105 诚实边界）+ Phase 29 详设 **O2** 挂账（`phase29-text-multiline-detailed-design.md:189` / `:336`）。
- v2.52（2026-10-26）**Phase 37 全链收口 —— #76 关闭（迁 §7.9「✅ 已完成」）**。① **三批落地**：前置基准两轮逐格一致（含批一后探针复跑逐位同 = A1 现场实证）· 批一 `074b8aa` **507/507**（△1–△6 只加不改 + T37-1/T37-7）· 批二 `ac80645` **513/513**（△7–△11 + T37-2..8）——**MSVC Debug 505 存量零回归 + 8 新用例**；MinGW/Clang/ClangCL 待用户侧补验（沿 #71 先例如实挂账）。
- v2.51（2026-10-26）**Phase 37 详设 v1.0 → v1.1（详设评审「修改后通过」吸收——P0×3 + P1 + P2 + P3×5，方案本体不变）+ 基准采集完成（实施前置过门）**。① **P0-1 T37-2 组1 期望值订正**：v1.0 断言 `0` 系算错——(30,0,1) 在 `L=16` 下 `O=(30−16)/2=7` ⇒ 期望 = **7**（`O` 序列 7/10/0）；照旧则测试必红且对「Center 误回 padding」零判别。
- v2.50（2026-10-26）**Phase 37 详设 v1.0 落盘 —— 三件套齐，可进入实施**。
- v2.49（2026-10-26）**Phase 37 初设 v1.0 → v1.1（外部评审「修改后通过」——5 项口径收紧，方案未变）**。① **超屏语义收紧**（§1.2）：「与改前逐位相同」明确**只指绘制原点**；视口外裁切 = **既有** clip 语义、非本 Phase 保证；**超屏不要求整体居中**，`EnsureCaretVisible` 与滚动**一行不改**。
- v2.48（2026-10-26）**Phase 37 初设 v1.0 落盘 —— 闸门五项逐条收口**。① §1.1 **调用点全表**：`GetTextLeftInset()` 现有 5 点逐点判归属 ⇒ 新入口 `GetTextTopInset()` **恰 3 处**（`TextBox.cpp:676` Y / `:753` / `:1338`），**无第四处**；★ 并证 `OnPaint` 内 `lineY`（`:1356`）是唯一几何基 ⇒ Selection / 行文本 / IME 下划线**全经它自动跟随**（改一处即全改）。
- v2.47（2026-10-26）**Phase 37 需求稿 v1.0 → v1.1（外部评审「修改后通过」吸收）**。
- v2.46（2026-10-26）**#76 立项 —— Phase 37（裁决 ⓑ + 正式三件套）+ 需求稿 v1.0 落盘**。① 用户拍板两条：**裁决取 ⓑ**（`TextBoxStyle` 补 `verticalAlign`，缺省 `Top` = 逐位不变）；ⓐ（零 API 无条件居中）**已否**——会改变全部既有 `TextBox` 渲染，破「新能力默认与现状逐位等价」红线；★ ⓑ 的缺省值即 ⓐ 的开关，将来若翻案只改缺省一处。
- v2.45（2026-10-26）**新立 #76（`TextBox` 内容不足一屏时无垂直对齐——harness `REQ-14` 对称登记）+ 待做区重开为「裁决先行」**。① ★★ **来源 = harness 账本 `REQ-14`（v3.8，2026-10-26 新立）**：单行 `TextBox` 恒贴顶 + `padding` 三耦合（X 内缩 / Y 内缩 / 裁切高三者同源）。
- v2.44（2026-10-25）**消费者评审吸收——cmake 导出面自洽修复（gdi32 + advapi32）**。① harness 侧消费者评审指出 `ECDITargets.cmake` 的 `INTERFACE_LINK_LIBRARIES` 缺 `advapi32`（#69 Win32FontSource 注册表读）。
- v2.43（2026-10-25）**#71 alpha 双链收口——#71 关闭（触发条件达成：harness Phase F 半透明遮罩 = 首个半透明消费者）**。① ★★ **探针双读数**（`.workbuddy/spike/p71/`，链 libECDI.a + 内部头；GL 装配 = `CreateGLRenderServices` 生产同构）：**读数 1（修复前）**——S1 遮罩场景（红底 + 黑 a=0.5）**两链本就正确**（GDI (127,0,0)/GL (128,0,0)）
- v2.42（2026-10-25）**#72 平台面快修小轮全链实施收口——#72 关闭（探针先行 + 判别力已证）**。① ★★ **探针三读数**（`.workbuddy/spike/p72/`，库外链 libECDI.a + 纯公共头）：对 lib 一行破坏模拟 GL Initialize 失败 ⇒ **读数 A（缺陷态）4s 内 paint=595571 / 动画 tick=0**（vs 健康基线 155/154）——WM_PAINT 风暴 + 定时器全饿死坐实；修复后**同破坏**读数 B=159/159（风暴灭、定时器满血）
- v2.41（2026-10-24）**盲审对账落账——2026-10-24 盲审清单（不看文档纯对码；P1×5 / P2≈15 / P3≈12）与全台账逐条比对收口**。① ★★ **对账结论**：P1×5 中 **3 条真未登记**（① GL 初始化失败 ⇒ WM_PAINT 风暴 + 定时器饿死 · ② 鼠标光标能力缺失 · ③ WM_MOUSELEAVE/TrackMouseEvent 缺失——全台账 / 实现审计 / 缺陷审计零命中，行号逐条亲核）⇒ 打包新立 **#72**（待做区 ①，探针先行）
- v2.40（2026-10-24）**#70 全链收口（Phase 36 三批 + harness 库外验收）——#70 关闭，待做区仅剩 #71（推后）**。① ★★ **三批落地**：批一 `762c483`（红线：Font::weight + GDI 两处 lfWeight + K8 四键 + T36-2）· 批二 `e394514`（解析链：FaceIdFor 六步三层规则 + ResolveFileCandidates + nameID-1 直读 + OS/2 档位 + 9 调用点 + T36-3/4/5/6/8）
- v2.39（2026-10-24）**Phase 36 详设外部评审吸收（v1.0 → v1.1，有条件通过 ⇒ 修毕 PASS，不退回初设）**。① **P0×3**：(a) `ResolveFileCandidates` 补文件名直查路径且首位（`Win32FontSource.cpp:135-148` 镜像）——`consola.ttf` 写法（ModelProbe `:474/779`）回归获救，平手取下标小者 = legacy 优先序；(b) **ZH 族名可达断言砍除**（采纳评审建议）
- v2.38（2026-10-24）**Phase 36 详设 v1.0 落盘（待评审）——探针 3 证伪初设一处假设**。① ★★ **探针 3（p36c，clang-cl /MD 链生产同款 vendored FreeType 2.14.3 静态库）**：FT `face->family_name` **优先返回 nameID-16**——msyhl.ttc f0 读 family='Microsoft YaHei' style='Light'（其 nameID1 = "Microsoft YaHei Light"）
- v2.37（2026-10-24）**Phase 36 初设外部评审吸收（v1.0 → v1.1，有条件通过 ⇒ 修毕 PASS）**。① **评审行号全量复核属实**（`GDIBackend.h:120` 键类型在头文件 · `FontSource.h:27` 及实现者/调用者全集 · `TextWidget.h:153-155` 键维注释链 · ModelProbe designated-init 三处）。
- v2.36（2026-10-24）**Phase 36 初设 v1.0 落盘（待评审）——需求 §7 两项闸门探针同日完成**。① ★★ **探针 1/1b（真实 GDI，`.workbuddy/spike/p36/p36a*.cpp`）**：7 族 × 6 档 tmWeight/GetTextFaceW 矩阵 ⇒ 映射器**绝不跨族**（Segoe UI@600 ⇒ 本族 700 而非 Semibold 族）· **族内最近字面等距取轻**（550→400 / 560→700）
- v2.35（2026-10-24）**Phase 36 需求稿外部评审吸收（v1.0 → v1.1，PASS ⇒ 可移交初设）**。
- v2.34（2026-10-24）**#70 立项 Phase 36 + 需求稿 v1.0 落盘（待评审）**。① ★★ **用户拍板**（清理轮「先列需求稿，认真核对，根据项目事实来弄」）⇒ `docs/dev/phase36-font-expressiveness-requirements.md` **v1.0**：§1 三子缺陷对码表 + harness 四手段矩阵（引用）+ **§1.4 ②③ 耦合**（family→(文件, faceIndex) 二元组才是闭合形态）
- v2.33（2026-10-24）**清理轮：待办盘点 + 三处台账卫生修复 + 一处今日勘误**。① ★ **勘误（今日 v2.32 的引用错误）**：v2.32 条与 #70 行初版写「Phase 32 #58 收口在前」——系引用 **2026-10-12 的旧快照**（审计批一时的状态），**#58 实已于 2026-10-14 关闭、Phase 32 同日全链收口**（§8 v2.30 / #55 行），两处已订正。
- v2.32（2026-10-24）**新立 #70（`Font` 表达力——字重 / face index / 复合族名第二项；harness `REQ-10`）+ #71（`Color.a` 双链不对等；harness `REQ-11`）+ `Color.h` alpha 契约注释写明双链发散**。
- v2.31（2026-10-17）**新立 #69（`Font::family` 双链语义矛盾）+ Phase 31 **O10 裁决结案**（③ 记为已知现状）**。① ★★ **来源 = harness `REQ-06` 裁决前置取证**（Phase 31 详设新增 **§13.6**；14 字体 × 8 字号 = 112 格，零源码改动）。
- v2.30（2026-10-14）**#58 关闭（Phase 32 衬底真机不可见的两个触发量）+ 两处串行错账归位**。① ★★ **故障本体**：`SetWindowBackdrop(Acrylic)` 后框架窗**屏幕合成 = 整片纯白**（320×210 中 98.3% 为 `255,255,255`），而 Button **精确等于绘制色**。
- v2.29（2026-10-13）**审计批十一落地（#68 余量批——M22/L4/M14/L2 关闭 + M3/M4 注释订正；不走正式 phase）**。① ★★ **范围判定**：#68 余量逐条按审计建议分为三类——**实修 4 条**（M22 · L4 · M14 · L2）、**仅订正注释 2 条**（M3 · M4）、**记账不立项 7 条**（M2 · M19 · M24 · L3 · L5 · L12 · L13，另有 L8 = ❌ 已有评审裁决不该修）。
- v2.28（2026-10-13）**审计批十落地（#63 §7.3 FRAMEWORK_ASSERT 纪律推广关闭——不走正式 phase）**。① ★★ **缺陷本体**：`FRAMEWORK_ASSERT` 在 Release 下展开为 `((void)0)`（`ECDIAssert.h:41`）⇒ 「契约靠断言维护」的入口在 Release 下**没有第二道防线**。
- v2.27（2026-10-13）**审计批九落地（M9 关闭——可见性变化的重绘归属；不走正式 phase）**。① ★★ **缺陷本体**（审计 §4.2 M9）
- v2.26（2026-10-13）**审计批八落地（#62 §7.2 后端契约定线关闭——不走正式 phase）**。① ★★ **机制线（本条本体）**：报告 §7.2「GL/GDI 不是同一套契约的实现」结论 → **落地形态 = 新增共享契约件** `src/Render/BackendContract.h`（内部头文件，非公共 API）——**收窄原建议「抽成共享可测试断言」**为「先共享代码、再补共享断言」：① 同一份实现不可能漂移（强于两分各写一遍再各自漂移）；② GL↔GDI 自动化差分测试在本项目结构性不可行（T26-9 先例）
- v2.25（2026-10-12）**审计批七落地（#60 C3 关闭——真实鼠标捕获；不走正式 phase）**。① ★★ **缺陷本体（Critical）**：全库**从未调用** Win32 `::SetCapture` / `::ReleaseCapture`（审计全仓 grep 0 命中）——框架的「隐式捕获」是**纯框架记账**（`Window::SetCaptureWidget` 只赋值一个指针），**OS 层从未被告知** ⇒ 两个后果：**①** 拖拽/滚条**越出客户区即失效**（收不到 `WM_MOUSEMOVE`）
- v2.24（2026-10-12）**审计批六落地（#59 §7.1 定线 + H6 三条 UAF 路径关闭；不走正式 phase）**。① ★★ **用户先问对了问题**：「这些不会让各个层级，模块间相互耦合吧？」——本轮**先做耦合评估再定线**，结论直接改变了方案选择（见 ③）。
- v2.23（2026-10-12）**审计批五落地（#66 H10 关闭；契约变更 = 方案 B；不走正式 phase）**。① ★★ **用户拍板**（2026-10-12）：「**H10 改契约吧，目前我们还没正式成库，改契约其实没什么问题**」⇒ 取**方案 B（改契约）**：把 Button 文字色归主题，而非方案 A（保持硬编码 + 收窄 `Theme.h` 措辞）。
- v2.22（2026-10-12）**审计批四落地（#67 M7 关闭；不走正式 phase）**。① ★★ **根因**：ApplyGeometry 的公式本应是 **位置 = f(锚定边, s)**（纯函数），却写成「**当前位置 + 增量**」（cy + (h0 - s) / cx + (w0 - s)）——而「当前位置」正是**上一次自己写过的值** ⇒ 每帧把增量再叠一次 ⇒ **无界漂移**。
- v2.21（2026-10-12）**审计批三落地（#65 H7 关闭；不走正式 phase）**。① ★★ **修法（两处，单一真相源）**：**①** `Window.cpp` 匿名 ns 的 `CollectFocusables` 与 `Widget::HitTest` 语义**逐条对齐**——`!IsVisible()` ⇒ **整棵子树跳过**（对齐 `HitTest:117-121` 的入口门控：不可见即 return nullptr，子节点没有机会被访问）
- v2.20（2026-10-12）**实现审计批二落地（#68 的 M/L 点修群关闭；不走正式 phase）**。① ★★ **范围**：用户 2026-10-12 指示「这些就不走正式的 phase 了」⇒ 按缺陷队列批处理，**不立需求/初设/详设三件套**，直接实现 + 回归 + 台账回写。
- v2.19（2026-10-12）**实现审计批一修复落地（#61 C2 + #64 H1/H5/H8/H9 关闭）**。① ★★ **#61 关闭（C2 动画 UAF）**：`AnimationManager` 完成帧判据 ③ 处由「只查 `cancelled`」统一为 `cancelled || !alive`（与 ① 同源）；新用例 `TestDestroyTokenOnCompletionFrame`（析构 token 且该帧完成 ⇒ 不调 onFinished）。
- v2.06（2026-10-11）**补登记 #55（窗口雾面衬底 = Phase 32）· 需求稿 v1.0 → v1.1**。① ★★ **补号**：`framework-defect-audit.md` ⑨ 行自 2026-10-09 即铸 **#55** 号并引用它，但**本文件的 `#` 命名空间 ledger 里没有该条目**（§7 表止于 #54）⇒ **同一事实两处载体**，本次补齐（同族先例 = v1.27-④ / v1.17-④）。
- v2.05（2026-10-07）**Phase 30 Release 静态库交付 harness（#51 交付事件入账）**。① ★★ **交付**：MSVC 14.51 Release 静态库（HEAD `d59561d`）干净全量重建五链 356/356 后经 `cmake --install` 装入 harness 消费前缀 `D:\Project\ECDI_fake_harness\third_party\ecdi`（`ECDI.lib` 10.3MB，2026-10-07 20:36）
- v2.04（2026-10-07）**Phase 30 全链收口（#51 关闭 · 详设 v1.2 §11）**。① ★★ **两批落地**：批一 `4409e47`——△1 `Core/TextAlignment.h`（新公共头 94→95）· △2/△4/△5 caretColor 接线五点（消费点 `TextBox.cpp:1351` `Color::Black()` 退场；主题缺省 Black 零行为变化）
- v2.03（2026-10-07）**Phase 30 详设评审通过（v1.0 → v1.1，PASS → Implementation）**。① ★★ **评审总判**：「比较明确的 PASS，非 Conditional」——14 项分表全 ✅ 无 blocker（remaining 负值/全隐藏 ×(−1)/stretch 余数/停泊顺序/H·V 兼容性[有证明 + 专测]/Button 对齐/TextAlignment{} 陷阱/caretColor/O1 围栏/CollapsiblePanel 回归/测试装置/CMake 影响面）。
- v2.02（2026-10-07）**Phase 30 初设评审通过（PASS → Detailed Design，无 blocker）· 详设 v1.0 落盘**。① ★★ **初设评审**：D30-A..F 全部认可（独立头依赖方向论证 / 内容区公式用代码事实解决疑问 / C-VIS 逐项映射扎实 / 停泊先于 SetSize 的 guard 价值 / 全可见专测锚 / O1 围栏防「枚举有了顺便接上」膨胀——评审原话：不围栏会从「Button 三态对齐」偷偷膨胀成 Phase 29.5）
- v2.01（2026-10-07）**Phase 30 需求评审通过（v1.0 → v1.1）· 初设 v1.0 落盘**。① ★★ **需求评审 = PASS → Preliminary Design**：需求目标/范围控制/与 Phase 25、29 衔接/四项处置全 ✅；评审特别核准 ④「验证钉住不改码」判断（外部报告 → 查版本 → 查 HEAD → 存在则修/不存在则回归钉 + 勘误的流程）；**明示「不建议继续给需求文档加东西」**⇒ v1.1 轻量吸收（D2 定案独立头 + 初设必钉 5 件事移交）。
- v2.00（2026-10-07）**Phase 30 立项 = #51 文本 / 交互快修小轮（需求稿 v1.0 待评审）**。① ★★ **立项**：Phase 29 收口后的顺位兑现（用户 2026-10-06 拍板）；四项打包 = ① TextBox 光标颜色样式化（`Color::Black()` 硬编码 `TextBox.cpp:1351` → `TextBoxStyle` +`caretColor`，默认 Black 零行为变化——`caretWidth` 同族补齐）
- v1.99（2026-10-07）**Phase 29 全链收口（#52 关闭 · 详设 v1.4 §12）**。① ★★ **批三完成**：T29-4（`wrap=false` 命令流逐字段 = 手工 Phase 28 基线——A2 终判）· T29-5（退化边界：width=0 退化单行 / 超长词按字硬断 / **宽 < 一码点不挂死**[E7 守卫锚] / 空串 1 行 / 单字符）· T29-WRAP-2（禁则微超：单标点 + **连续链悬挂**[`abc））`/`de`]、链外普通字符不吸收）
- v1.98（2026-10-06）**Phase 29 批二实施回填（wrap 路径落地——五链 345/345 全绿）**。① ★★ **落地**：△5/△6（`SetWordWrap`/`IsWordWrap` + `TextLine`/`TextLayout` 嵌套 + 五元组布局指纹 `(revision, font, size/family, dpi, GetWidth())` + preferred/`DrawTextContent` 双分支）
- v1.97（2026-10-06）**Phase 29 批一实施回填（FitText 三链落地——五链 339/339 全绿）**。① ★★ **四文件落地**：△1 `TextMeasurer.h`（`TextFit` + 默认二分体内联，**API +1**）· △2 `GDITextMeasurer::FitText`（`GetTextExtentExPointW` + D29-Ⅳ 代理对三步换算）
- v1.96（2026-10-06）**Phase 29 详设评审通过（v1.0 → v1.1）⇒ 可进入实施**。① ★★ **外部评审 = Conditional PASS**：「不是架构推倒重来，而是 2 个实质性设计一致性 + 2 个实现前钉死问题」——架构方向全部认可（15 项边界表全 ✅，上轮六 🟡 全闭环）；评审强 PASS 项 = TextLayout 用 startCp+cpCount 而非 string（恶疾被架构消灭）
- v1.95（2026-10-06）**Phase 29 详细设计 v1.0 落盘（详设必答 ①–⑦ 逐题钉死）**。① ★★ **七题钉死**：断行状态机（流水线序固定：fit → 软断点回退 → 行尾禁则 → 行首禁则 → 空白终化——冲突优先级防双实现歧义）· 禁则微超上界 = 禁则链 advance（普通字符不得吸收）· FitText 契约（startCp 逻辑码点索引 / fitCp 相对可消费数——评审例 A B C D E startCp=2 fitCp=2 ⇒ "C D" 正式入契约）
- v1.94（2026-10-06）**Phase 29 初设评审通过（v1.0 → v1.1）⇒ 可进入详设**。① ★★ **外部评审**：「PASS → Detailed Design（比较明确的 PASS）」——15 项状态表全 ✅（上轮六 🟡 全闭环）；评审定位 =「进入详设只需把算法边界、FitText 精确语义、缓存失效和测试样例继续钉死」并预警 **Phase 29 是 ECDI 第一次真正给 TextWidget 增加文本布局能力**（边界影响将来富文本/shaping/Bidi）。
- v1.93（2026-10-06）**Phase 29 初步设计 v1.0 落盘（四关键语义问题逐题钉死）· #51 排期拍板**。① ★★ **用户三决定**：Phase 29 写初设 · **#51 快修小轮 = 排下一个 Phase**（Phase 29 之后，harness 验证夹具现成）· **MSVC 没问题**（Phase 28 第五链验收经用户确认闭合）。
- v1.92（2026-10-06）**Phase 28 全链收口（#50 关闭 · 详设 v1.5 §10 实施回填）**。① ★★ **批四完成**：Release 静态库（MSVC cl.exe 14.51，HEAD 382bc10）经 cmake --install 装入 harness 消费前缀；harness 侧 Release 重建 + 复跑同夹具同探针，**A3 读数回**。
- v1.91（2026-10-06）**Phase 29 需求稿评审通过（v1.0 → v1.1）⇒ 可进入初设**。① ★★ **外部评审**：「PASS → Preliminary Design」——15 项 = 9✅ + 6🟡 初设必须解决；评审定位 =「D1–D5 正好是初设应解决的问题」并预警 **Phase 29 是 ECDI 第一次出现「文本布局」概念**（边界影响将来富文本/shaping/Bidi 是否推倒重来）。
- v1.90（2026-10-06）**#52 立项 Phase 29（文本多行能力 / Label word-wrap）· 需求稿 v1.0 待评审**。① ★★ **用户拍板**（2026-10-06）——Phase 28 批四 harness 读数待回、两线并行不冲突（29 勘察/设计不占用 28 代码面）。
- v1.89（2026-10-05）**Phase 28 批三落地（GDI 前缀截断 + T28-4 硬门槛通过）**。① ★★ **T28-4 硬门槛通过**：库外探针 `gdi_prefix_probe.cpp` 11/11 场景逐位一致（单窗口三帧法——首版跨窗口 1px 位移致 ClearType 相位伪影，修正后全过）；样本矩阵 = SimSun/MSYH/Consolas/22px × clip 字形中部/贴合 × 阈值闸 208/260 × 悬垂 j/g/, × 全角标点 + T28-5 三边界；Debug + Release 双链。
- v1.88（2026-10-05）**Phase 28 批二落地（TextWidget 指纹短路 + 文本入口勘误）**。① ★★ **实施勘误**：D28-B 假设「SetText 是唯一文本入口」不成立——TextBox 有 **13 处**文本变更点直接改 `m_text`（编辑/IME/Undo 全路径）⇒ 只挂 SetText 会让单行 TextBox preferred 返回陈旧尺寸；修法 = `TextWidget` protected `MarkTextChanged()`，SetText 双载 + TextBox 13 处统一调用。
- v1.87（2026-10-05）**登记 #51–#54（harness 高保真模型评估 · 9 项能力缺口 + 2 bug 核验）**。① ★★ **来源**：`ECDI_fake_harness` 高保真模型仿制评估（2026-10-05 用户转发）——9 条带证据需求逐条对代码核验属实、2 bug 核验定性。
- v1.86（2026-10-05）**Phase 28 详设评审通过（v1.0 → v1.1）⇒ 进入 Implementation**。① ★★ **外部评审**：「PASS → Implementation，可以开工了」——设计成熟度高、实现风险低～中低、**不需要再开设计迭代**；六冻结点全部认可为 C28-1..7 契约；特别认可：复用 GlyphKey、kMissingAdvance 失败也 memo、PrefKey 三依赖各管各的（「干净的 cache invalidation」）
- v1.85（2026-10-05）**Phase 28 详细设计 v1.0 落盘（六冻结点逐题钉死）**。① ★ **D28-A**：advanceCache **复用既有 GlyphKey**（`{FaceId, glyphIndex, px, hinting}`——渲染链 glyphCache 同键型，零新键类型）；值 = **现行旗标**下 `advance.x>>6`、缺字形 = `kMissingAdvance` 哨兵；**FaceId 永不复用**（FontEngine.cpp:48 既有不变量）
- v1.84（2026-10-05）**Phase 28 初设评审通过（v1.0 → v1.1）⇒ 可进入详设**。① ★★ **外部评审结论**：「PASS → Detailed Design」且「**没有必要再做一次大的方案摇摆**」——13 项分项全 PASS（K8 根因 / memo / 旗标一致性 / 指纹 / 缓存边界 / DPI / GDI prefix 待 T28-4 证明 / 命令流兼容 / TextBox 边界 / 测试设计 / 批次 / API 影响 / 风险）
- v1.83（2026-10-05）**Phase 28 初步设计 v1.0 落盘（K8 Spike 0 完成 + D2 四步裁决）**。① ★★ **K8 Spike 0 完成（红线 1 兑现）**：库外探针 `.workbuddy/spike/textcost/measure_spike.cpp`（Debug + Release 双跑——FT 纯 CPU 路径 Debug 膨胀 ~4×，GDI API 调用不受影响；读数以 Release 为准）
- v1.82（2026-10-05）**Phase 28 需求稿评审通过（v1.0 → v1.1）⇒ 可进入初设**。① ★★ **外部评审结论**：「原则上 PASS → Preliminary Design」——分项评级：问题定位/边界/数据/K1·K2 根因/cache key 发现/旗标纪律/D2 风险/D4 像素等价/API 控制 = A，行级绘制 A-，**验收指标 B+（v1.1 已重构）**，性能目标合理性需初设验证；评审特别认可「没上缓存万能药」的三链拆分与 Phase 26→27→28 递进链。
- v1.81（2026-10-05）**新立 #50（长文本的测量与绘制成本）· 立项 Phase 28**。① ★★ **第一个由消费侧数据拉动的立项**：`ECDI_fake_harness` 三笔基建（PaintProbe 探针套件 + MeasureProbe 包 `TextMeasurer` + realistic 确定性夹具）+ checkup 体检拉出正式需求；**工件与数字已经本仓库逐项核验**（`evals/checkup-*.json` 11 件；核验纪律沿 2026-10-04 先例）。
- v1.80（2026-10-04）**Phase 27 全链收口（批一–批四）⇒ #49 关闭**。「**✅ 已实施并全链收口**」——① ★★ **批一**（提交 `76da0a7`）：PaintContext 级基础设施（`Rect::Intersects` float 同源 + 严格 >0 · 构建侧镜像栈 `m_cullStack` + 种子守卫 `m_cullBase`——**仅守卫镜像栈、不门控命令发射** · `IsRectVisible`），双链 **323/323**（存量 319 零行为变化）。
- v1.79（2026-10-04）**Phase 27 详细设计评审通过（v1.0 → v1.1）⇒ 进入 Implementation**。
- v1.78（2026-10-04）**Phase 27 详细设计 v1.0 落盘（五必答钉死 + 对账实测零改动）**。
- v1.77（2026-10-04）**Phase 27 初设评审通过（v1.0 → v1.1）· 可进入详设**。① ★★ **外部评审 PASS**：13 项分项全部通过（**D3 OnPaint 盘点 = 初设最大进展**）、**无任何需要推翻架构的回退点**；特别认可 = Q1/Q2 职责划分 · `self` 同源构造 · 严格 >0 · 「有限/无限绘制世界」抽象 · 范围克制。
- v1.76（2026-10-04）**Phase 27 初步设计 v1.0 落盘（必答六问逐答）· D3 盘点放行**。① ★★ **初设 `docs/dev/phase27-viewport-culling-preliminary-design.md` v1.0（待评审）**：代码勘察 B1–B10 带行号 · 决策 D27-1..D27-8 · 公共 API +3（`Rect::Intersects` / `IsRectVisible` / `SetCullingEnabled`）· 用例 T27-1..T27-12（319 → ~331）
- v1.75（2026-10-04）**Phase 27 需求稿评审通过（v1.0 → v1.1）· D3 升级初设第一优先级**。① ★★ **外部评审结论**：可进入 Preliminary Design，**非**无条件冻结——架构 A · 范围 A · 风险 A-（D3 需完整 OnPaint 盘点）· 验收 A；核心警示 = **「Paint 被跳过」可能不只是跳过绘制**（OnPaint 承担状态推进时，剔除会改变其执行时机）。
- v1.74（2026-10-04）**Phase 26 最终收口（第四轮修复 + 四链验证闭环）⇒ #44 记账态刷新**。① ★ **第四轮缺陷（外部协作者会话定位并修复）**：`GLRenderer::PushClip` 截断量化裁剪矩形 vs 焦点框顶点 `lround` 吸附 ⇒ DPI 缩放下焦点框缺最后一行/列；修法 = 裁剪区同一 `lround` 规则（对齐 `GDIBackend` 口径）。
- v1.73（2026-10-03）**#49 立项 Phase 27（绘制命令构建层的视口剔除）**。① ★★ **用户确认开 Phase 27** ⇒ **立项**，需求稿 `docs/dev/phase27-viewport-culling-requirements.md` **v1.0 待评审**（K1–K8 带行号 · **K5 结构性安全论证** = 子树不可能画出祖先裁剪之外 ⇒ 剔除恒安全 · **D3 OnPaint 副作用 = 最大风险点**，TextBox 惰性 SyncScrollBar 为首个样本）。
- v1.72（2026-10-03）**Phase 26 全链实施收口（FreeType 文本栈 + GL 渲染后端）⇒ #44 M-4 落地**。① ★★ **批零–批四全部实施**（详设 §11 实施回填 v1.5）：vendor FreeType 2.14.3 · `FontEngine`/`FreeTypeTextMeasurer`/`FontSource` · `GLGlyphAtlas`/`GLRenderer` · ModelProbe `--gl` · `RenderingBackend::IsReady`。
- v1.71（2026-10-03）**新立 #49（绘制命令构建层的视口裁剪）· 顺延至 Phase 27**。① ★★ **来源**：测试项目对「大文本滚动卡顿」的三方向评估之 **③**——① GDI 软件光栅化（**Phase 26 GL 后端**解决）· ② 逐帧文本测量（**Phase 26 `FontEngine` 测量缓存**解决）· ③ 结构性全量重绘（**本项**，命令构建层，**换后端不消失**——GL 只省执行端）。
- v1.70（2026-10-02）**Phase 25 实施收口 ⇒ ⑤ #42 ✅ 完结 + 待做区清空**。① ★★ **收区成对**（沿 skill 条 112：**改状态文字 + 移区**必须同做）：**#42 行**由「🔲 待做」迁入「✅ 已完成」区（**完成于** = **Phase 25**（2026-10-02）），结论列改写为收口态。
- v1.69（2026-10-02）**Phase 25 详细设计 v1.0 落盘（实施规格）**。① ★ **#42 行**补「**详设稿 v1.0 已落盘待评审**」。② ★★ **基线 B11–B16 补全**——★ **B12/B13 = 最有价值的发现**：ModelProbe `:765-768` 手算 extent 自带注释解释为何不能走 `UpdateContentExtent`（隐藏行保留几何被算进范围）
- v1.68（2026-10-02）**Phase 25 初设 v1.0 → v1.1（外部评审通过 ⇒ 修 C-VIS 后可进详设）**。① **评审结论**：「原则上通过，但需要修正 C-VIS 停泊策略后再进入详细设计」——架构骨架全部获认可。
- v1.67（2026-10-02）**Phase 25 初步设计 v1.0 落盘**。① ★ **#42 行**补「**初设稿 v1.0 已落盘待评审**」。② ★★ **取证重心 = 接线机制**（B1–B10）：Arrange 每帧触发链 · SetLayout 在 Widget 基类（ScrollContent 自动布局宿主）· ★★ B4/B5/B6 三事实联合推出 **C-VIS 停泊契约**（隐藏子控件「跳过 + 停泊 (0, −行高)」——不占槽位 / extent 归零 / 不可命中）。
- v1.66（2026-10-02）**Phase 25 需求稿 v1.0 → v1.1（外部评审通过 ⇒ 可进入初设）**。① **评审结论**：「原则上通过，小修后进入 Preliminary Design」——**D1 选布局层获明确支持**（架构分层判词 = 「Layout 决定 Widget 怎么摆；数据控件决定数据怎么变成 Widget」）。
- v1.65（2026-10-02）**#42 立项 Phase 25 + D-8 处置决定（并入 FreeType 文本栈）**。① ★★ **用户拍板（2026-10-02）**：**先做 ⑤ `#42`**（= 待做区**最后一项**）⇒ **立项 —— Phase 25**，需求稿 `docs/dev/phase25-list-container-requirements.md` **v1.0 待评审**（K1–K8 现状勘察全部带行号；D1–D8 待决点，倾向 = **布局层**而非数据控件层）。
- v1.64（2026-10-01）**spike 文本观感对照结项 ⇒ #44 拍板「引入 FreeType」+ 修正 v1.63 落点错位**。① ★★ **用户拍板（2026-10-01）**：自研（无 hinting）路线观感不可接受 ⇒ **改为 vendor FreeType**；用户目视判定：**最右侧（GL 列）完全不可用，中间两档无问题**（样本 =「永」单字形对照）= 中文小字号笔画粘连的目视证据。
- v1.63（2026-10-01）**GL 管线 spike 结项 ⇒ #44 回写实测定性 + 触发新缺陷 D-8**。① ★★ **spike（探针级不入库）14/14 断言全绿**：接口面承载性（`GLBackend` 十纯虚 + `RenderServices` 成对注入）· 覆盖度两层拆分 GL 复用 + 图集（shelf 1024²，159KB，整帧单纹理绑定 = M-5 友好）· **M-4 自包含文本栈实证**（迷你 TTF + 测量/绘制同源 ±6px；20 字形一次性 58ms、缓存后每帧零栅格化）
- v1.62（2026-10-01）**Phase 24 全链收口 ⇒ #43（D-6）✅ 完结**。① ★ 用户侧 **MSVC 编译通过** + **T24-10 目视通过** ⇒ #43 行更新为「✅ 已实施并收口（本机验证级）—— Phase 24」的**全链收口**终态（四链齐备 + 目视通过）。
- v1.61（2026-10-01）**T24-10 目视验收回写**。① ★ 用户确认「**斜线边缘已经平滑，拐点也无缺口了**」⇒ T24-10 核心两项通过，#43 行同步（仅余 MSVC 用户侧跑）。② ★ 无新增记账项、无队列重排。
- v1.60（2026-10-01）**Phase 24 实施收口（本机验证级）⇒ #43（D-6）✅ 已实施 + 新立记账 #48**。① ★ **#43 行**更新为「**✅ 已实施并收口（本机验证级）—— Phase 24**」：需求 **v1.1** · 初设 **v1.2** · 详设 **v1.2**；**三链 297 / 297 全绿**（MinGW ×3 · Clang · ClangCL）
- v1.59（2026-10-01）**Phase 24 详细设计 v1.0 落盘（实施规格）**。① ★ **#43 行**补「详设稿 v1.0 已落盘待评审」。② ★ **要点**：△1–△7（新建 3 + 改动 4 · 公共头 92→92 / API +0 / CMake 0）· 契约 C1–C12 · 盯防 12 条 · 用例 **T24-1..T24-11**（自动化 +11 ⇒ **286 → 297**）· 三批 · O1–O4 收口；`LineCoverageGrid` 带 `originX/originY` 单点出参。
- v1.58（2026-10-01）**Phase 24 初设 v1.0 → v1.1（外部评审通过 ⇒ 可进入详设）**。① **评审结论**：「基本通过，可进入 Detailed Design」。② ★ **#43 行**同步为「初设稿 **v1.1 已评审通过**」。
- v1.57（2026-10-01）**Phase 24 初步设计 v1.0 落盘（探针取证 → 六项定案）**。① ★ **#43 行**补「初设稿 v1.0 已落盘待评审」。② ★ **定案**：Q2 超采样 S=8 · D3 圆帽 stadium · D1 显式分流 · **D0 = 补齐**（全库盘点 `a<1` 的 `DrawLine` 调用方 = **0**，纯增益）· D2 直算不缓存 · D4 宽度整数化同 legacy。
- v1.56（2026-10-01）**Phase 24 需求稿 v1.0 → v1.1（外部评审通过 ⇒ 可进入初设）**。① **评审结论**：「通过，可以进入 Preliminary Design」，**无需求级阻塞项**。② ★ **#43 行**引用状态同步为「需求稿 **v1.1 ✅ 已通过**」。
- v1.55（2026-10-01）**待做 ⑥（#43 / D-6）立项 ⇒ Phase 24「DrawLine 线段抗锯齿」**。① ★★ **用户拍板**（2026-10-01）：待做区仅余 ⑤（#42 列表容器）/ ⑥（#43 AA）两项，**先做 ⑥**——沿审计 §6 顺位理由「⑥ 消费者已存在且目视可见 ⇒ 比 ⑤（demo 之前不需要）更该先做」；★ ⑤（#42）顺延为队列最后一项。
- v1.54（2026-09-29）**Phase 23 实施完成 ⇒ 待做 ④（D-4 / G-3）收口并移区**。① ★★ **收区成对**（沿 skill 条 112：**改状态文字 + 移区**必须同做）：§7.9 的 **④ 行由「🔲 待做」迁入「✅ 已完成」**，完成栏写清**定案 / 规模 / 验收**。
- v1.53（2026-09-29）**Phase 23 详细设计 v1.0 → v1.1（第三轮评审吸收 —— 通过，可进入实施）**。① ★ 顺位 **④** 的引用行状态补为「需求稿 **v1.1** · 初设稿 **v1.2** · **详设稿 v1.1 已评审通过（可进入实施）**」。
- v1.52（2026-09-29）**Phase 23 详细设计 v1.0 落盘（实施规格）**。① ★ 顺位 **④** 的引用行状态补为「需求稿 **v1.1** · 初设稿 **v1.2** · **详设稿 v1.0 待评审**」。
- v1.51（2026-09-29）**Phase 23 初步设计 v1.1 → v1.2（第二轮设计评审 —— P0 并发竞态修正）**。① ★★ 初设 **§3.2 重写**：`PostThreadMessageW` **移入临界区**、失败**就地**清队列 + 置关闭态（不得调 `CloseUiDispatch()`——二次加锁自死锁）；★ **不采纳**「新增第 4 状态」的修法（**已 `return true` 的工作撤不回**）⇒ 初设 **§3.4 增状态转换表 S1–S7**。
- v1.50（2026-09-29）**Phase 23 初步设计 v1.0 → v1.1（设计评审补强吸收）**。① 初设 v1.1 采纳 5 条：`Run()` 分支**补 `hwnd` 判别**（防消息号碰撞静默吞掉窗口消息）· **新增 T23-9** 补需求 A6 的 A→T 缺口（用例锚点 **264 → 273**）· §3.5 补**退出漏斗**实测证据 · O5 补**返回值三义合流**实证 · §5 增用例锚点。
- v1.49（2026-09-29）**Phase 23 需求稿吸收评审补强 + 初步设计 v1.0 落盘**。① **需求稿 v1.0 → v1.1**：采纳「callback 不得 inline 执行」与「UI 线程调用保持同一入队语义」，新增 **R9 / R10 · D7 · Q9 / Q10 · A9 / A10**；状态改为**待复评**。
- v1.48（2026-09-29）**G-3 立项 ⇒ Phase 23 需求确认稿落盘**。① ★ **待做区顺位 ④** 的引用行登记为「**已立项 —— Phase 23**（需求稿 **v1.0 待评审**）」；队列仍保持 ④⑤⑥，未提前宣称能力已实现。
- v1.47（2026-09-29）**MSVC 链回填 ⇒ Phase 22（D-7）四链齐备**。① ★★ **`MSVC` 由用户侧跑通：264 / 264 全绿**（`/MDd` ⇒ 断言启用）⇒ **完成栏的验证由「三链 + 待跑」改为「四链全绿（含 MSVC）」**，**详设稿 v1.2 → v1.3**。
- v1.46（2026-09-29）**Phase 22 单批实施完成 ⇒ 待做 ⑦（D-7）收口并移区**。① ★★ **收区成对**（★ 沿 skill 条 112：**改状态文字 + 移区**必须同做）：§7.9 的 **D-7 行由「🔲 待做」迁入「✅ 已完成」**，并在完成栏写清**定案 / 规模 / 验收**（`ApplyStartupSize()` · 9 文件 · 用例 **261 → 264** · 三链 264/264 + MSVC 待跑）。
- v1.45（2026-09-29）**Phase 22 详设升 v1.1（外部评审处置）⇒ 详设评审通过**。① **状态同步**：§7.9 待做 **⑦**（D-7）的引用行更新为「需求稿 **v1.1** · 初设稿 **v1.1** · 详设稿 **v1.1** 均已通过评审」⇒ ★ **Phase 22 三份设计文档全部通过，可进实施**；★ **无新增记账项**。
- v1.44（2026-09-29）**Phase 22 详细设计 v1.0 落盘（待评审）**。① **状态同步**：§7.9 待做 **⑦**（D-7）的引用行更新为「需求稿 **v1.1** · 初设稿 **v1.1** 已通过评审 · **详设稿 v1.0 待评审**」；★ **无新增记账项**。
- v1.43（2026-09-28）**Phase 22 初设升 v1.1（外部评审处置）⇒ 初设评审通过**。① **状态同步**：§7.9 待做 **⑦**（D-7）的引用行更新为「需求稿 **v1.1** · 初设稿 **v1.1** 均已通过评审」；★ **无新增记账项**（本轮为文档处置，无新缺陷/延期）。
- v1.42（2026-09-28）**Phase 22 立项 + 待做区收区**。① ★★ **`HICON` → `Image`（引用行）自「🔲 待做」迁入「✅ 已完成」**——它**内容已是"Phase 21 已实施"、条目却还留在待做区**（★ 与 `docs/dev/README.md` 2026-09-28 修正的是**同一个坑**：**收口动作必须是「改状态文字 + 移区」成对**）。
- v1.41（2026-09-27）**Phase 21 实施收口（详设 v1.1 → v1.2）**。① **状态同步**：§7.9 待做 ③ 的引用行更新为「详设稿 **v1.2 ✅ 已通过并实施**」，★ 并注明 **用例 261 / 261（三链 @125% 全绿）**。
- v1.40（2026-09-26）**Phase 21 初设升 v1.4（§2.9 的回填 ①② 已执行 ⇒ 标 ✅ 收口）**。① **状态同步**：§7.9 待做 ③ 的引用行更新为「初设稿 **v1.4 ✅ 已通过**」。② ★ **元数据修订**：`desktopnest-roadmap.md` **v1.10**（§3/§4 改判 + 补第三问）与**本文件 v1.39**（**#47**）**均已落盘** ⇒ 初设 **§2.9 的 ①② 标 ✅**；★ 初设**设计结论零变动**。
- v1.39（2026-09-26）**回填 Phase 21 初设 §2.9-①② + 新立记账 #47**。① ★★ **`desktopnest-roadmap.md` §3/§4 的 `SHGetFileInfo` 行改判为「✅ 进框架」**（该文件 v1.8 → **v1.10**）：**§4 判据由两条补为三条**（★ 新增第三问「**留在应用层会不会逼应用层 include Win32 头 / 自管 Win32 句柄**」+ 一句话判据「**产出物是不是框架的既有公共类型**」）
- v1.38（2026-09-26）**Phase 21 初设升 v1.3（回扫修正 + 6 项杂修）**。① **状态同步**：§7.9 待做 ③ 的引用行更新为「初设稿 **v1.3 ✅ 已通过**」。② ★★ **根因（可推广）**：**「修正一条规则」≠「只改规范章节」**——v1.2 改了 §2.7，却漏改**引用它的四处**（★★ **§4 C8 契约** · §1.3 D4 行 · §3.2 草案 · §3.3 草案）⇒ **契约漏改最危险**（规范层自相矛盾）。
- v1.37（2026-09-26）**Phase 21 详设升 v1.1（外部评审 2 项微调已处置）⇒ 评审通过，可进实施**。① **状态同步**：§7.9 待做 ③ 的引用行更新为「详设稿 **v1.1 ✅ 已通过**」。
- v1.36（2026-09-26）**Phase 21 初设升 v1.2（实测修正）+ 详细设计 v1.0 落盘**。① ★★ **前置探针 P9–P13（第二轮独立探针）修正了初设 §2.7 的一条规则**：判据由「**位深**（32bpp ⇒ 用 alpha）」改为「**alpha 是否携带信息**（**alpha 全 0 ⇒ 用 mask**）」——**P10 / P11 实测 `GetIconInfo` 对「无 alpha 的源」一律把 color 归一化为 32bpp 且 alpha ≡ 0**（传入 24bpp / 1bpp 皆然）
- v1.35（2026-09-26）**Phase 21 初步设计 v1.0（含平台语义实测）**。① **产出** `docs/dev/phase21-icon-to-image-preliminary-design.md`（**v1.0 待评审**，372 行 · 十节模板）。
- v1.34（2026-09-25）**Phase 21 需求稿升 v1.1（评审通过）**。① **评审结论**：「**通过，可以进入 Preliminary Design**」——**无需求级阻塞项**；逐条处置见需求稿 **§1.4**（**9 条 + 1 条综合**）。
- v1.33（2026-09-25）**D-3 立项 → Phase 21（系统图标 → Image）**。① **立项依据**：§7.9 待做 ③ = 审计 **§4 D-3** = `desktopnest-roadmap` §5 **G-2**（**desktop 唯一阻断项**）；★ **用户 2026-09-25 从三个候选中拍板**（另两个 = **#43 抗锯齿扩展** / **D-4 工作线程投递**）。
- v1.32（2026-09-25）**§7.9 按处置状态三分（可读性改进，零内容改动）**。① ★★ **原单表把「已完成 / 待做 / 记账」混在一起**（9 条同表）⇒ 拆为三节：**✅ 已完成（已收口）** = **#41**（Phase 19）+ **#8**（Phase 20 + 子阶段 20.1）· **🔲 待做** = 引用 G-2 / G-3 + **#42** / **#43**（顺位 ③–⑥）· **⬜ 记账** = **#44** / **#45** / **#46**（形态 / 架构边界，**不在待做队列**）。
- v1.31（2026-09-24）**Phase 20 + 20.1 全阶段收口 ⇒ #8 标 ✅ 已实施并收口 · 新立 #46**。① ★★ **#8 收口**：**Phase 20**（需求 v1.2 / 初设 v1.1 / 详设 **v1.3**）+ **子阶段 Phase 20.1**（需求 **v1.3** / 初设 **v1.2** / 详设 **v1.3**）**全部落地并验收通过**——**100% 与改前一致 · 125% / 150% 视觉正常 · 跨屏完全正常**（用户四工具链 ModelProbe 目视）
- v1.30（2026-09-24）**Phase 20.1 详细设计升 v1.1（评审通过 → 可进入实现）**。 ① **评审结论**：「**通过，可以进入实现**」，★ **无阻塞性架构问题**；评审认可详设**可直接作为实现 checklist**。
- v1.29（2026-09-24）**Phase 20.1 初设升 v1.1（评审处置）+ 详细设计 v1.0 落盘（待评审）**。① **初设 v1.1**（评审结论「**基本通过，可以进入详细设计**」，零阻塞项）：★ **采纳两处文档修正**——**§2.5** 收紧「必然零回归」（数学恒等成立，但**不得外推成「247 个用例必然不变」**；改为**三层表述**：单值 / 几何字段 = **数学恒等（强）**，**整条链 = 工程判断、须实测**）
- v1.28（2026-09-24）**Phase 20.1 初步设计 v1.0 落盘（待评审）**。① **产出** `docs/dev/phase20.1-render-dpi-scaling-preliminary-design.md`（288 行 · 十节模板）。
- v1.27（2026-09-24）**Phase 20.1 需求稿升 v1.1（评审第一轮处置）**。① **评审结论**：外部评审「**通过，可以进入 Preliminary Design**」，**零阻塞项**——★ 评价本稿「**修正了 Phase 20 的单边界模型**」，并确认「`RenderCommand` 是框架内部 DIP 语义的**最后一个载体**」。
- v1.26（2026-09-24）**新立子阶段 Phase 20.1（渲染层 DPI 缩放）—— Phase 20 的缺口补完**。① **来源**：Phase 20 详设 **§14 实施记录 R1**（2026-09-24 用户跨屏 / 主屏 125% 实测发现内容缩小约 1/3；★ **当时误记**——该缺口后正名为 **`RG-1`**、正式登记于 **§14.5**，见 v1.31）+ **用户拍板「新开子阶段」**。
- v1.25（2026-09-24）**Phase 20 详细设计升 v1.1（评审第一轮处置）**。① **评审结论**：外部评审「**总体通过，可进入实现阶段**」，附 **1 处实施前必修 + 2 处文档精确性**。② ★★ **采纳评审的实质发现（实测确认，且比其举例更普遍）**：`DipToPixels` / `PixelsToDip` 的 half-up **对负数不成立**——C++ 整数除法**向 0 截断**，而 `+ 48` / `+ dpi/2` 的偏移是按「向 +∞」设计的。
- v1.24（2026-09-24）**Phase 20 详细设计 v1.0 落地**。① **产出** `docs/dev/phase20-dpi-awareness-detailed-design.md`（**406 行 / CRLF + BOM**，十三节）。
- v1.23（2026-09-24）**Phase 20 初步设计升 v1.1（评审通过）**。① **评审结论**：外部评审第一轮 ✅ **通过、可进入 Detailed Design、无阻塞项**；逐条处置见初设 **§1.4**。
- v1.22（2026-09-24）**Phase 20 初步设计 v1.0 落地**。① **产出** `docs/dev/phase20-dpi-awareness-preliminary-design.md`（**356 行 / CRLF + BOM**，十节模板）——回答需求 §8 的 **Q1–Q6**，把 **D0–D8 / 路线 B** 从"倾向"转为**定案**。
- v1.21（2026-09-24）**Phase 20 需求稿升 v1.1（外部评审第一轮处置）**。① **评审结论：需求确认通过，可进初步设计**——Q1–Q6 已正确归类为初设决策，**需求边界不再扩大**。② ★ 本版为**核实补充 + 论证加固**，**方向未变**（G1–G5 / N1–N5 不动）。
- v1.20（2026-09-24）**#8 DPI 感知立项 → Phase 20**。① **需求确认 v1.0 落地**（`docs/dev/phase20-dpi-awareness-requirements.md`）：**K1–K12 现状勘察全部带行号**——★ **K1 DIP 契约已立**（`Win32PlatformWindow.cpp:376`「换算点唯一在此——公共 API 语义恒为 DIP」）
- v1.19（2026-09-23）**#41 关闭（Phase 19 已实现并收口）**。① **#41 标 ✅ 已实现**：`MouseEvent` 族新增「当前按下的按键位 + 修饰键」——**四工具链 `ecdi_tests` 236 全绿**（231 + 5）· 断言特征串 **11 → 11** · 公共头 **92 → 92** · **公共 API +2**（`MouseEvent::IsButtonDown` / `HasModifier`）· **8 文件改动 / 无新文件**。
- v1.18（2026-09-23）**新立 #45「3D 渲染扩展边界」（优先级最低）**。
- v1.17（2026-09-23）**按用户给出的后端路线图修正 #44 的判断**。① ★ **自我修正**：原把 **M-3「submit 与 present 合一」**列为缺口——**过重**。`EndFrame` 同时承担提交与呈现，对 **GDI / GL 这类"画完即呈现"的模型是正确抽象**（GL 的 `SwapBuffers` / `eglSwapBuffers` 恰好落在这一位）；**只有 Vulkan / D3D12**（需分离 submit 与 present）才会暴露 ⇒ **降级为"Vulkan 阶段的前瞻项"**。
- v1.16（2026-09-23）**新立 #43 / #44（同源两条：抗锯齿与后端可替换性）**。① **#43 抗锯齿只覆盖圆角**（= 审计 **D-6**）：证据 = 勾线走 `DrawLine`（`CheckBox.cpp:99-102`）而 `GDIBackend::DrawLine` 用 GDI `MoveToEx`/`LineTo` 无 AA；★ 与 **#44 同源**——都是"**视觉语义属后端私有实现**"的侧面。
- v1.15（2026-09-22）**新立 §7.9「框架缺陷修复队列」+ 排期转向**。① 用户拍板「**先做缺陷修复**」——desktop demo **推迟**到框架缺失补齐之后（demo 是"用法示范"，能力未定型时写它 = 维护两份真相；ModelProbe 继续承担验证职责）。
- v1.14（2026-09-22）**#39 关闭（Phase 18 已实现并收口）+ #40 就地解决（Phase 18.1 搁置）**。① **#39 标 ✅ 已实现**：四工具链 **231 全绿** · 断言特征串 11→11 · 公共 API +2 · A1–A7 全过；勘误 △8「6 处 → **3 处**」（详设回写 v1.2）。
- v1.13（2026-09-22）**新立 §7.8（#40）+ Phase 18.1 立项**：由 **Phase 18 A6 目视实测**派生——root 级留白必然连带内缩 `CaptionBar`（`padding` 布局级单一 int，对全部子一律），而 Phase 18 只解决了「清屏白」这一半。
- v1.12（2026-09-21）**#39 立项 → Phase 18**：**§7.7 标题标注「已立项 Phase 18」**，#39 备注追加重启记录；需求确认 **v1.0** 落地（`docs/dev/phase18-window-background-requirements.md`）
- v1.11（2026-09-21）**#38 关闭（已实现）+ 新立 §7.7（#39）**。① **#38 标 ✅ 已实现——Phase 17**（批 A/B + A6 落盘；`ecdi_tests` **226 全绿**；断言特征串 10 → **11**；A1–A6 实测通过；文档详设 **v1.2** / 需求 **v1.2**）。
- v1.10（2026-09-20）**#38 状态推进：立项 → 三阶段文档齐备**。原 v1.9 记「倾向方案 B」，本条记录实际推进：① 用户拍板**方案 B（框架侧）**；② 需求确认 **v1.0** 落地（K1–K10 现状勘察带行号 · R1–R10 · D0–D5 · N1–N7）；③ 初步设计 **v1.1** 落地（两轮外部评审：第二轮指出 **T17-5 判据错误**——`remaining` 是「给 stretch 子的可用空间」而非「所有子主轴尺寸总和」，已修正；并冻结 **O1** 断言形态）
- v1.9（2026-09-19）新增 **§7.6 布局内边距**（条目 **#38**）——用户观察 ModelProbe 内容贴边触发；已核实「零边距是结构性的」（`VerticalLayout::Arrange` 跨轴恒 0 + `remaining` 无 inset）；倾向 **方案 B**（`LinearLayout` 加 `padding` 形参，`Arrange` 改 4 处，root 一处即全局生效）；备选 A（demo 侧包裹 + `SetSize` 同步）一并记录。
- v1.8（2026-09-18）Phase 15 需求稿 v1.1 回写同步：**修正 §7.5 编号撞号（v1.0 引入）**——原用 28–32，与 §1.2 的 `28`、§7 的 `29` 重复，统一顺延为 **30–34**；条 30 补 **`CaptionBar` 窄窗越界实例**（窗口宽 < 138px，既有缺陷）；新增条 35 嵌套滚动停递（D7 v1.1 降级）· 条 36 横向滚轮（K15/K16 实测：平台无翻译 + Event 无修饰键）· 条 37 负向内容（D6 extent 钳 0）。
- v1.7（2026-09-17）新增 §7.5 Phase 15 延期项（①②③④⑤ 五条）：K4 命中约束通用化（以 `ClipsChildren()` 门控局部收口）· 焦点滚入 · 平滑/惯性 · 虚拟化 · TextBox 横向滚动条（Phase 9.5 R1 记账的边界澄清——仅指 TextBox，非容器级）。
- v1.2（2026-09-11）新增 **§7 Phase 8.6 渲染抗锯齿**（条目 #29）——把 `phase9.5-alpha-primitive-detailed-design.md` §4 的「抗锯齿升级」正式纳入总表并立项（该延期项此前只存在于 9.5 详设清单，总表零记录，属登记遗漏）。本次**仅补登记 AA 一项**；9.6 / 9.7 / 9.8 / 10 / 11 / 12 的延期项批量回填仍待单独授权（见头部已知缺口声明）。
- v1.1（2026-08-15）**Phase 7 拆 7.1/7.2**（用户决策）：测试体系入 7.2（新增 #28——5.5.2 P8 承诺的 Selection 单元测试补测；Phase 10 转库前测试保障）。
- v1.0（2026-08-15）总表定稿：全部延期项分组到阶段（7/7.5/8/8.5/9/9.5）；确认 SetFont 入 8.5、21-25 入 9.5。
