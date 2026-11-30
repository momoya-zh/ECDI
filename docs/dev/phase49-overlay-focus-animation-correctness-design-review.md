# Phase 49 · 浮层过渡与焦点视觉运行时一致性 · 初设审核

> 状态 = **v1.3（2026-11-29）· 详设复核完成**：§1–§7 = 首轮（初设 **v1.0**）；§8 = 二轮（初设 **v1.1**）；§10 = 三轮（初设 **v1.2**）；**§11 = 详设（v1.0）**。首轮 13 项 → 12 关闭 / 1 转出；二轮 6 项 → 三轮 6/6 关闭；详设新增 **3 项 P2 + 5 项 P3**，**P0 / P1 清零**。
> 审核对象 = 初设 [phase49-overlay-focus-animation-correctness-preliminary-design.md](phase49-overlay-focus-animation-correctness-preliminary-design.md) **v1.0 → v1.1 → v1.2** · 详设 [phase49-overlay-focus-animation-correctness-detailed-design.md](phase49-overlay-focus-animation-correctness-detailed-design.md) **v1.0** · 上游需求稿同期升至 **v1.3**
> 基线 = HEAD `f80cbb8`（`git log -1` 复核一致；两份 phase49 文稿**均未跟踪**）
> 方法 = ① 逐条亲核源码锚点（§1–§6 的引用基本全查）；② `tools/doc_lint.py --line-refs` 对两份 49 稿（先 `git add -N` 纳入扫描）**0 defect**——仅 1 条 STYLE（初设稿缺 UTF-8 BOM，见 §5-P3-5）+ 2 条 INFO（EOL 记录）；实测 `tests=653 headers=102 docs=231`（本审核稿入库后 docs=232，见 §7）；③ 实跑 `cmake-build-debug-clangcl/ecdi_tests.exe` = **653 passed / 0 failed**；④ 跨仓核对 `D:\Project\ECDI_fake_harness`（第 4 个后端实现者 + 2 处 `SetShowFocusRect` 调用点）
> 结论 = **首轮 有条件通过**（P0 ×1 · P1 ×2 · P2 ×5 · P3 ×5）→ **二轮 有条件通过**（P1 ×1 · P2 ×2 · P3 ×3，P0 清零）→ **三轮 通过，可进详细设计**（P0 / P1 清零）→ **详设 有条件通过**（P2 ×3 属「照抄会编不过 / 判据写不出」，P3 ×5 属措辞与一致性；后端规格与像素期望值**逐条复算一致**）。数学闭环（先 Clamp 再乘 `a`、预乘不变量、缓存正交）、调用点精算、四控件 150ms 同值、`noexcept` 调用方排查——**逐条亲核为真**；三轮下来**方案、论证、判据三层都已可执行且可证伪**。

---

## §0 结论与规模

| 项 | 结论 |
|---|---|
| 基线事实 | ✅ 全部成立：HEAD `f80cbb8` · 公共头 **102** · doc_lint 实测 **tests 653 / headers 102 / docs 231** · `ecdi_tests.exe` **653/653 passed** |
| 承重论证 | ✅ 预乘调制闭合解 · 「严禁 `Shade`」 · GDI 快/慢路径 · 区间隔离 `[cmdStart, size)` · Template Method · D49-5a 双向 150ms · 16 处调用点 —— 逐条命中 |
| 锚点精度 | 逐条亲核约 60 处引用，**硬事实全中**；漂移仅 3 处且都不影响结论（范围尾部 §5-P3-1 · 汇总计数 §5-P3-3 · 示例数字 §4-P2-4），**0 处指向不存在的行、0 处指错文件** |
| 阻断项 | ❌ **P0 ×1**（§1）· **P1 ×2**（§2 / §3）· **P2 ×5**（§4）· **P3 ×5**（§5） |
| 处置建议 | §1–§3 改完即可移交详设；P2 随详设落；P3 属文字订正 |

---

## §1 P0-1 · 库外第 4 个 `RenderingBackend` 实现者未进改动面（跨仓交付项缺失）

**文档主张**：§5「仅自定义实现 `RenderingBackend` 子类的代码需同步三参 override（**仓库内已全部覆盖**）」；§5 文件清单与 §7 拍板清单**都没有跨仓项**。

**实测**（`D:\Project\ECDI_fake_harness`，本仓已知的外部消费工程）：

```
gui/src/PaintProbe.h:19    class PaintProbe : public RenderingBackend {
gui/src/PaintProbe.h:38    void DrawImage(const Rect& dest, const Image& image) override;
gui/src/PaintProbe.cpp:59  void PaintProbe::DrawImage(const Rect& dest, const Image& image) {
gui/src/PaintProbe.cpp:62      m_inner->DrawImage(dest, image);
```

⇒ 纯虚签名一改，**该工程直接编译失败**；即便补上第三参，若照旧转 `White`，harness 全部探针读数会**静默丢失调制**（外部工程看不出错、只看到图片不淡出）。

**为什么这是交付项而不是「风险说明」**：本仓对**同一个类**已有先例判决——`phase33-draw-arc-requirements.md:30`（K5「库外还有第 4 个实现者」）与 `:67`（R9「跨仓库交付项……**属本 Phase 明确交付项，不是「风险说明」**」，P0）。P49 的破坏面在类型上与 `DrawArc` 纯虚化**完全同构**（加必填参）。

**修法**：
1. §5 增一行 `ECDI_fake_harness/gui/src/PaintProbe.h/.cpp`：三参 override + **逐参透传**（不得吞掉 color），分类计数照旧；
2. §7 拍板清单增一条「跨仓 R49-1」；验收补「harness 重建 + `--draw-probe`/图片探针读数不回归」；
3. 若本期确实不做跨仓，必须显式登记为**已知破坏面 + 延期项**——不能以「仓库内已全部覆盖」收口，那句话会让评审得出「外部零工作」的错误结论。

---

## §2 P1-1 · T49-2 的判别力没钉住：真实计时器与手工 Tick 会叠加（N49-1 有假绿窗口）

**文档主张**：§6 T49-2「`AnimationManager::Tick` 推进到中间帧（如 p ≈ 0.5）……**删掉 DrawImage 分支时本测必须变红**」。

**实测三条事实**：

1. `Window::OnAnimationTick`（`Window.cpp:641-655`）用 `steady_clock` **真实 elapsed**；`AnimationManager::Start` 会 `StartTimer`（`kAnimationTickIntervalMs = 16`，`AnimationManager.h:39`）。
2. `WindowProbe::PumpOneFrame`（`WindowProbe.h:102-107`）走**真实消息泵**；Win32 的 `WM_PAINT` **只在队列无其它消息时才被合成**，排队中的 `WM_TIMER` 先被取出 ⇒ **手工 `Tick(75ms)` 之后、真正出帧之前，可能再吃 1 个真实 tick**。本仓已把这条当成夹具常识（`DesktopLayerTests.cpp:62-65`：`WM_TIMER`「要到期才进队列」）。
3. `NormalizeProgress`（`Animation.h:30-51`）对 elapsed **累加**；`EaseOut` 是二次式（`Easing.cpp:24`）：75ms → t=0.5 → 0.75 → 再加一个 16ms tick → 0.845；而 `PaintOverlayTree` 在 `opacity >= 0.999f` 时**整段跳过倍乘**（`Window.cpp:1375`）。

⇒ 一旦出帧时 `opacity >= 0.999`，Rect 与 Image 的 `color.a` **都等于原值** ⇒「两者相等」恒真 ⇒ **删掉 DrawImage 分支也不会红**。这不是「可能不准」，而是**判据在某个时间窗口内完全失去区分力**。

**附带第二个坑（同样会让断言取错对象）**：`RecordingBackend` 的 `imageCalls` **跨帧累加、无清空 API**（`RecordingBackend.h:87-97`）——`ShowAndSettle` 期间已画过的帧也在里面，按「第 1 条记录」取会取到旧帧。

**修法（三条都很便宜）**：
1. T49-2 先断言**实测** `rectAlpha ∈ (0, 0.999)`，并用浮层矩形命令的 `color.a` **反推 p**（不要假设 p≈0.5）；p 不在中间态 ⇒ **断言失败**，不得静默通过；
2. 出帧前 `recorder->imageCalls.clear()`，用 `dest` 区分主树 / 浮层两条记录；
3. 把夹具次序写成硬约束：**`ShowOverlay` 必须在 `ShowAndSettle` 之后**，且 `Tick` 与出帧之间不得额外泵消息。

**同一约束也适用于 T49-5**（它不泵消息 ⇒ 天然确定），但「不泵」必须写成硬约束——否则日后有人为「让画面更新」加一句 `PumpOneFrame`，`lround(slideOffset)` 会被真实 tick 推到 0，用例当场判空。

---

## §3 P1-2 · GDI「零 alpha 早退 ⇔ `SCA=0`」的等价论证用错理由，且该等价**无测试覆盖**（闸门 §8.7）

**文档主张**（§2.3.1）：「`FixupSentinelFrosted` 只修补 `A == 0 && RGB != clearRGB` 的像素，对未被修改的缓冲同样无效果 ⇒ 早退与 `SCA=0` **逐位像素等价**」。

**实测**：`FixupSentinelFrosted`（`GDIBackend.cpp:433-467`，在本函数尾部 `:1348-1356` **无条件**调用）对 `A == 0` 且 RGB 不等于哨兵色的像素**写 `p[3] = 255`**（`:464`）。所以「`SCA=0` 走完 + 修扫」与「直接 return」**只在一条额外不变量下才等价**：dest 区内不存在 `A == 0` 的非哨兵像素。

**该不变量在本框架里确实成立，但依据不是文档写的那句**：① 衬底清屏把整缓冲写成 `(clearRGB, A=0)` = 哨兵本身（`:609-624`）；② 每条墨迹路径收尾都紧跟修扫，partial coverage 一律被抬成 `A=255`。⇒ **结论对、理由错**。而且文档紧接着写「（且避免把未画出的区域**误扫**）」，与「**逐位等价**」**互斥**：若真逐位等价，就没有「误扫」可避免。

**更硬的一层：这条等价今天根本没有测试钉它。** `TestGDIBackendAlphaBlend`（`RendererTests.cpp:214-280`）用的是默认状态 `m_backdropActual = None`（`GDIBackend.h:117`），而修扫在 `None` 下**首行就 return**（`:435-438`）。T49-3 的「零 alpha 与底色完全一致」因此只测了 `None` 路径 ⇒ 等价性宣称为真但判据为零。

**修法**（二选一，必须选一个）：
- **A（推荐）**：§2.3.1 改写成「在上述两条不变量下等价」，把不变量写成 C49-11 的附注；T49-3 增一个 `SetBackdropSurface(Degraded / Acrylic, …)` 的零 alpha 用例；
- **B**：保留早退，但把 §8.7 的措辞降级为「语义等价（不触碰缓冲）+ 省一次 DIB 与一次修扫」，并删掉「逐位」二字。

---

## §4 P2（5 项）

### P2-1 · 先例误引：`RenderingBackend.h:66` 讲的不是「虚函数默认实参静态绑定」

文档 §1.1-3 写「依据 `RenderingBackend.h:66` 先例：纯虚接口不放默认实参，规避虚函数默认实参按静态类型绑定的陷阱」。**实测**该行注释的原文理由是「否则默认白就有了**第二处来源**」（避免默认值出现第二个来源），**不是**静态绑定陷阱。

结论仍然正确（静态绑定陷阱属实），但**依据要另写**——否则详设照抄这条「先例」，评审去核 66 行会对不上，反过来削弱整篇的可信度（本仓文档的可信度正是建立在「引一行 = 一行成立」上）。

### P2-2 · 「ABI / 源码兼容」缺半句

`Widget` 新增一个虚函数 = **vtable 布局变化**；`DrawImageCommand` +16B ⇒ `RenderCommand` / `CommandBuffer` 尺寸变化。§5 的小标题写「ABI / 源码兼容」，正文只给了源码兼容结论。应写明：「**ABI 不兼容**：本仓静态库与消费工程须整体重编」——这正好也是 §1（P0-1）的依据。

### P2-3 · N49-4 有一半判别力不成立：「把调制烘入源图 ⇒ T49-1 必红」做不到

T49-1 的观测面是 `RecordingBackend`，它拿到的是**命令自带的 `Image` 值拷贝**（`RecordingBackend.cpp:40-44`，注释已写明「值语义」）；后端无从改写调用方对象，而命令本身持有独立副本（`RenderCommand.h:75`），改命令副本也影响不到下一次绘制。

⇒ 真正有牙的判据是：在**真实后端**（GDI / GL）调用后，用**调用方那张 `Image`** 的 `pixels` 逐字节比对（应挂到 T49-3 / T49-4），缓存烘焙那一半仍由 T49-4 承担。**把 N49-4 拆成两条**，各自挂到有牙的用例上；现在这条若照写，实施时会「怎么改都不红」，然后被当成「已覆盖」。

### P2-4 · T49-5 的「非零负值」判据太弱（`-1` 也能过 ⇒ N49-2 假绿）

夹具几何：稳定矩形 `[y, y+h)`、瞬时矩形 `[y+dy, y+h+dy)`，探针取 `y-2`。只有 `dy <= -2` 时 `y-2` 才落在**瞬时-only 带**内。若出帧时 `lround(slideOffsetY) == -1`（t 偏大），`y-2` 对**两种实现都**「不命中浮层」⇒ 用例仍绿，N49-2 失去区分力。

**订正两点**：
1. 判据从「非零负值」改成 **`lround(dy) <= -2`**，并在夹具里断言这一点；
2. 数字对齐：默认 `Tick(75ms)` / 150ms 下 t=0.5、`EaseOut`=0.75、`dy = -6 × (1-0.75) = -1.5 → lround = -2`；文档举的 `-3` 需 `Tick ≈ 44ms`（t≈0.293）。两种都可行，但**「-3」与自然夹具差一档**，照抄会让人以为 75ms 能得到 -3。

### P2-5 · 规模增量、`usage.md`、落地锚点义务全缺（本仓常规交付项）

1. **用例增量未登记**：T49-1..10 = **+10** ⇒ 653 → **663**。全套（需求稿 + 初设）没有一处写这个数——而这是本仓每份设计稿的必备行。
2. **`docs/usage.md` 未进改动面**：它正是被改 API 的文档面——`:152` 的「`SetShowFocusRect(false)` = ……Button/CheckBox/Radio/TextBox **统一门控**」在 D49-5a 之后应改述为「目标动画驱动」（绘制侧门控已移除）；`:553`/`:615` 的 `DrawImage` 签名要补第三参。
3. **落地锚点续订义务缺失**：`docs/dev/README.md:23-25`（「当前规模锚点：测试 **653** · 公共头 **102** · `docs/` **229**」+ 阶段表）与 `README.md` 规模行都需在收口时续订；doc_lint 的 **L13** 会拿实测值校验这两处，漏改收口即红。Phase 45 的「落地锚点续订义务」是现成模板。
4. **立项账本未落**：全仓 `Phase 49` 只出现在它自己的两份文稿里——`roadmap-deferred.md` 与 `docs/dev/README.md` 都没有条目（Phase 48 仍在「当前」行）。若是有意等拍板后再登记，请在 §7 写明；否则属遗漏。

---

## §5 P3（5 项，纯文字 / 范围）

| # | 位置 | 订正 |
|---|---|---|
| **P3-1** | §3 引 `Window.cpp:1177-1294` 覆盖 Show/HideOverlay | HideOverlay 的动画路径到 `:1300`、同步路径到 `:1299` |
| **P3-2** | §2.3.3「`AlphaBlend` 将临时 DIB 的 `(dstB,dstG,dstR,srcA)` 四通道同乘 `aByte/255`」 | 精确表述：源 RGB 按 `SCA` 缩放、目标项以 `A_s·SCA` 为混合系数；**目标 alpha 通道是被写，不是「同乘」**。结论不变，但这句话会被拿去当公式 |
| **P3-3** | §2.5 标题「产品 **5 处** + 测试 **16 处**」 | 与 §5 表不一致：另有 **4 处头文件声明**（`RenderingBackend.h:124`/`GDIBackend.h:53`/`GLRenderer.h:75`/`RecordingBackend.h:116`）不改则编不过。建议把「签名同步点」单列一行，否则会被按 5 处估工 |
| **P3-4** | §4.3 D49-5a「**唯一变化** = 首帧瞬隐 → 150ms 淡出」 | 还有半档：改前 `SetShowFocusRect` **根本不 Invalidate**（`Widget.h:369`），焦点框要等下一次无关重绘才消失；改后总是立即重绘。方向是修好，但属可观测变化，宜一并登记 |
| **P3-5** | 初设稿文件编码 | 同批需求稿带 UTF-8 BOM，**初设稿没有**（`doc_lint` 报 `STYLE L01`）。本仓 230 篇里 218 篇带 BOM；入库后这一条会出现在 lint 输出里，顺手补上 |

---

## §6 已逐条亲核为真的部分（不必再讨论）

| 主张 | 亲核结论 |
|---|---|
| 预乘闭合解 `(R_p·c_r·c_a, …)` + 先 Clamp 后相乘 | ✅ `Color.h:8-19`（构造不 Clamp、`a` 是**不透明度**）· `Image.h` premultiplied · GL 两条混合函数确实相反（`GLRenderer.cpp:240-252` vs `:700`） |
| 严禁 `Shade(color)` | ✅ `Shade` 直送 straight（`:941-944`）；`glColor4f` 是固定管线 Clamp 点 ⇒ 乘前 Clamp 必要，`(2,1,1,0.5)` 反例成立 |
| GDI 无 RGB tint | ✅ `BLENDFUNCTION` 只有 `SourceConstantAlpha`（`:1331-1339`）；`rgb==(1,1,1)` 快路径 = 现状 memcpy（`:1317-1325`） |
| 区间隔离可复用 | ✅ `PaintOverlayTree:1372-1379` 的 `[cmdStart, size)` + `*=` 与其余 6 类同型；`opacity` 双阈值（`:1366`/`:1375`）如述 |
| 16 处调用点精算 | ✅ 逐处命中：直接后端 **12**（`GLBackendTests` 11 + `RendererTests:260`）· 经 `PaintContext` **4** · 聚合 **2**（`RendererTests:112/588`，末字段默认值可零改动）· 示例 **1** |
| 四控件 150ms 同值 | ✅ `Button.h:123` / `TextBox.h:532` / `CheckBox.h:51` / `Radio.h:51` 全部 150ms EaseOut |
| `noexcept` 无调用方 | ✅ 全仓 `SetShowFocusRect` 仅 `Widget.h:369` + `WidgetTests.cpp:241/245/251`（均为普通测试函数，无 `noexcept` 上下文、无函数指针绑定） |
| 钩子落点行号 | ✅ `CheckBox.h:38`、`Radio.h:45`、`Button.h:83`、`TextBox.h:195` **全在 `protected` 段内**（CheckBox 27-41 / Radio 32-48 / Button 67-101 / TextBox 192-）——与 §1.1「protected 区声明」自洽 |
| 跨仓 2 处 `SetShowFocusRect` **不受影响** | ✅ `PromptBar.cpp:65`、`AppTranscript.cpp:2340` 都在**构造期 / 挂树前**，无 Window ⇒ 走「即时到位」分支，无可见变化。**这条可以为 D49-5a 背书**，建议写进 §4.3（比「同根伴生」更有说服力） |
| D49-2 四态与现实现一致 | ✅ `HitTestWindow:568-627`（不读 slideOffset / 跳过 closing / 跳过 tooltip）· `HasActiveOverlay:1400-1411` · `ComputeOverlaySlideOffset:33-45`（Modal 或无锚点 ⇒ `(0,0)`） |
| 两份 49 稿自身质量 | ✅ `doc_lint --line-refs` **0 defect**（行引用、空行、EOL 干净）；仅 1 条 `STYLE L01`（初设稿缺 BOM，P3-5） |

---

## §7 处置清单（给作者）

1. **P0-1**：§5 + §7 补 `ECDI_fake_harness/gui/src/PaintProbe.h/.cpp` 跨仓交付项（含逐参透传与 harness 重建验收）。
2. **P1-1**：T49-2 补三条——实测 `rectAlpha ∈ (0,0.999)` 前置断言、`imageCalls.clear()` + 按 `dest` 区分、夹具次序硬约束；T49-5 同步写「不泵消息」。
3. **P1-2**：§2.3.1 的等价论证改口径（不变量 + 不矛盾），T49-3 补衬底态用例或降级措辞。
4. **P2-1..5**：先例依据改写 · ABI 半句 · N49-4 拆两条 · T49-5 判据改 `dy <= -2` 并对齐数字 · 补 `+10` 用例增量 / `usage.md` / 锚点续订 / 立项登记。
5. **P3-1..5**：文字 / 编码订正（含初设稿补 BOM）。

**规模影响（本审核稿自身）**：本稿入库后 `docs/` **231 → 232**，收口续订锚点时一并计入；若采纳 P2-5，则收口值 = 用例 **663** · 公共头 **102** · 设计文档 **232**。

---

## §8 二轮复核（设计稿 v1.1，2026-11-29）

### 8.1 首轮 13 项处置核对（12 关闭 / 1 转出）

| 首轮项 | v1.1 处置（实测） | 判定 |
|---|---|---|
| **P0-1** 跨仓 `PaintProbe` | §1.2 / §2.5（单列「跨仓实现者」行）/ §5 文件表 / §7-5（R49-1），含**逐参透传**要求 | ✅ 关闭 |
| **P1-1** T49-2 假绿 | 前置 `rectAlpha ∈ (0.001, 0.999)` + 出帧前清 `draws`/`imageCalls` + 按 `dest` 区分 + `ShowAndSettle` 之后 | ✅ 关闭（余一处分寸见 R2-4） |
| **P1-2** C49-11 等价论证 | 改为「两条框架不变量」，删掉自相矛盾的「避免误扫」，并承诺 T49-3 衬底态子用例验证 | ⚠️ **转出 → R2-1**（不变量②可举反例；用例选在真空模式） |
| **P2-1** 先例误引 | 拆成「① 单一默认值来源（`RenderingBackend.h:66`）+ ② 静态绑定陷阱」两层 | ✅ 关闭 |
| **P2-2** ABI | §5 明写「**ABI 不兼容**」，含 harness 须重编 | ✅ 关闭 |
| **P2-3** N49-4 | 拆 `N49-4a`（源图不可变 → T49-3/4）与 `N49-4b`（缓存不烘焙 → T49-4），T49-3/4 增「调用方 `Image::pixels` 逐字节未改写」 | ✅ 关闭 |
| **P2-4** T49-5 判据 | `lround(slideOffsetY) <= -2` + 75ms→`-2` 数字对齐 +「不泵消息」硬约束 | ✅ 关闭 |
| **P2-5** 规模 / usage / 锚点 / 立项 | `+10 → 663`；`docs/usage.md` 三行；`README`/`docs/dev/README.md` 锚点行；§7-6 立项账本 | ✅ 关闭 |
| **P3-1..4** | `Window.cpp:1177-1300`、`AlphaBlend` 精确表述、5 处头文件签名同步点单列、D49-5a 两档行为变化 + 跨仓两处构造期背书 | ✅ 关闭 |
| **P3-5** BOM | 实测 `BOM=True`；`doc_lint` 对该稿只剩 `INFO L02`（EOL 记录） | ✅ 关闭 |

> 说明：§2.5 现在把「5 处头文件签名同步 + 5 处产品实现 + 2 处跨仓 + 12 处测试直调 + 4 处经 `PaintContext` + 2 处聚合 + 1 处示例」全部单列，首轮的「5 + 16 会被按 5 处估工」问题已消除。

### 8.2 R2-1（P1）· C49-11 的「两条不变量」可举反例，且唯一验收用例选在真空模式

**(a) 不变量②不成立——`DrawRect` 的半透明衬底分支没有尾部修扫，能写出 `A == 0` 且 `RGB != 哨兵` 的像素。**

- `GDIBackend::DrawRect` 在 `m_backdropActual != None` 且 `color.a < 1` 时调 `WriteRoundedRectPremultiplied(rect, 0, color, kEmptyMask)`，随后 `:738` **直接 return**（`GDIBackend.cpp:718-739`）——**没有** `FixupSentinelFrosted`。全场修扫只有 5 个落点：`:804`（`DrawText`，经 `DrawTextImpl`）、`:1036`（`DrawLine` 的线 bbox）、`:1187`（`DrawRoundedRect` 的 legacy 分支）、`:1355`（本 Phase 的 `DrawImage`）、`:1611`（`DrawFocusRect`），**`DrawRect` 不在其中**。
- 该函数对 cov=1 带写 `preA = toByte(color.a)`、`preB/G/R = toByte(color.x * color.a)`（`:497-500`），`toByte(v) = clamp(v,0,1)*255 + 0.5`（`:490-493`）。取 `color.a = 0.0015`：`0.0015*255 + 0.5 = 0.8825 → BYTE = 0` ⇒ 写出 `(0, 0, 0, 0)`。
- 若清屏是 Acrylic（`0x00382F2B` ⇒ RGB=(43,47,56)、A=0），这些像素恰好属于「`A == 0` 且 `RGB != clearRGB`」⇒ 后续任一重叠命令的 `FixupSentinelFrosted` 会把它们抬成 `A = 255`，而早退不会。**两条路径结果不同，等价性破。**
- 可达性不是纸面假设：浮层淡出时 `MultiplyCommandAlpha` 把矩形 `a` 乘成 `opacity`，而 `PaintOverlayTree:1366` **只跳过 `opacity <= 0.001f`** ⇒ 淡出末段必然穿过 `opacity ∈ (0.001, 0.00196)`（`0.00196*255 + 0.5 = 0.9998` 仍为 0；16ms tick 下 `t ≈ 0.96` 那一帧的 `opacity ≈ 0.0016` 正落在窗口内），当场写出 `A == 0` 像素。

**(b) T49-3 ② 选了 `Degraded` ⇒ 把要钉的分支排除在外，用例恒绿。**

`Degraded` 的清屏色是 `0xCCCCCCCC` ⇒ **全缓冲四字节 204**（`WindowBackdropTests.cpp:145`、`:173-179` 逐字节断言含 `A == 204`）。而修扫的第一条就是 `if (p[3] != 0) continue;`（`GDIBackend.cpp:456-459`）——**`A == 0` 的哨兵在 Degraded 下根本不存在**，故「早退」与「`SCA=0` + 修扫」在该模式下**恒等价且无内容**：这个子用例即便 `DrawImage` 整个被跳过（例如被 `ImageIsDrawable` 拦下）也会全绿。

**(c) 观测面没写，且断言口径不可执行。**

DIB 是私有的；`Degraded` 的提交分支是 `AlphaBlend`（`GDIBackend.h:78` `DebugCommitUsesAlphaBlend`），`GetPixel` 读回的是**与桌面合成后的颜色**，不是缓冲字节。既有先例是 `DebugBackBufferBits()`（`GDIBackend.h:75`，T32 观测缝）+ `BitsView`（`WindowBackdropTests.cpp:168-179`）。另外，「与清屏哨兵一致」这一句只在整个区域本来就是哨兵时才有意义——它无法区分「早退」与「`SCA=0` + 修扫」两种实现（两者都让哨兵保持哨兵）。

**修法（三步，半小时）**：
1. **改口径**：§2.3.1 把「逐位像素等价」改成「**本 Phase 定义的语义：`c_a == 0` 的 `DrawImage` 不触碰缓冲、也不触发修扫**」，删掉不变量②（或诚实枚举「除 `DrawRect(a<1)` 之外」——不建议，太脆）。这个语义**比「先混再修扫」更好**（不破坏前序像素），值得作为定义而不是当作等价推导。
2. **换模式**：T49-3 ② 用 `BackdropMode::Acrylic`（`0x00382F2B`，A=0），不要 `Degraded`。
3. **换判据 + 写死观测缝**：先记 `DebugBackBufferBits()` 的**整块快照** → 以 `Color(1,1,1,0)` 调 `DrawImage` → 断言**前后逐字节完全一致**（含 A 通道）。这直接钉住「不触碰缓冲」，无需一个不存在的对照实现。

### 8.3 R2-2（P2）· 验收引用了不存在的 `--draw-probe`

v1.1 §1.2 与 §5 的验收写成「harness 重建与 `--draw-probe` / 图片探针读数不回归」。实测 harness 的开关表里**没有 `--draw-probe`**（`gui/src/main.cpp` 的分支只有 `--cull-probe` / `--state-probe` / `--hit-probe` / `--overlay-probe` …），`PaintProbe` 的唯一消费者是 `--cull-probe`（`gui/src/App.cpp` 的包装点，读数入口在 `App.h`）；「图片探针」对应的读数是 `PaintProbe::ImageCommands()`。

⇒ 验收改成可执行的形式：**harness 重建 + `--cull-probe` 的 `TotalCommands` / `ImageCommands` / 每帧命令数与耗时读数与改前一致**。实质要求（探针必须逐参透传、计数不得因签名变化而漂移）是对的，只是开关名对不上。

### 8.4 R2-3（P2）· T49-6 的 Modal 判据可能静默判空

v1.1 仍写「`HitTestWindow` 均不再命中浮层（Normal 回落主树、Modal 不再兜底阻断）」。但若探针点不在任何主树控件上，「Modal 仍阻断」（回归）与「Modal 已放行」**都返回 `nullptr`** ⇒ 「不命中浮层」恒真，用例静默通过（与首轮 P2-4 同类）。

⇒ 补两句：探针点必须落在**主树某个可命中控件**上，并断言返回的正是该控件（而不是「不是浮层」）；Normal 与 Modal 各用一个。

### 8.5 R2-4..6（P3）

| # | 位置 | 订正 |
|---|---|---|
| **R2-4** | T49-2 的取样 | `PumpOneFrame` 若先吃到 `WM_TIMER` 可能出 **2 帧**，清缓冲后仍会有两组记录。补一句「断言每个 `dest` 恰好 1 条记录」，把「取第一帧还是最后一帧」变成自检而不是默认 |
| **R2-5** | 设计稿 §4 的上游链接 | 仍写「审核 = …（**v1.0**）」；本稿已升 v1.1，链接文字随详设一并更新 |
| **R2-6** | §2.3.3 混合系数写法 | `1 - (srcA * SCA) / 255^2` 数学正确，但写作 `1 - (srcA/255)·(SCA/255)` 更不易被误读量纲 |

### 8.6 二轮结论与规模

**结论：有条件通过（P1 ×1 · P2 ×2 · P3 ×3，P0 清零）。** 方案、数学、改动面、测试蓝图都已到位；R2-1 是唯一「改完才能进详设」的项，且改动只涉及**论证口径与一个用例的夹具**，不动产品设计。R2-2 / R2-3 是「验收步骤能不能真跑、判据会不会静默判空」，属于本仓一贯最在意的判据纪律，建议同批改掉。

**规模不变**：本稿是既有文件的升版，`docs/` 仍为 **232**；收口值 = 用例 **663** · 公共头 **102** · 设计文档 **232**。

---

## §10 三轮复核（设计稿 v1.2，2026-11-29）

### 10.1 R2-1..6 处置核对（**6/6 关闭**，含上游同步）

| 二轮项 | v1.2 处置（实测） | 判定 |
|---|---|---|
| **R2-1（P1）** C49-11 | §2.3.1 改口径为「**本 Phase 定义的语义**：`aByte == 0` 不触碰缓冲、不建 DIB、不触发修扫」，并**如实记录反例**（`DrawRect(a<1)` 在 `Acrylic` 下写出 `(0,0,0,0)`）；T49-3 ② 换 `Acrylic` + **先构造前序 `(0,0,0,0)` 态** + `DebugBackBufferBits()` 前后快照 | ✅ 关闭，且**超出建议**（见 10.1 注） |
| **R2-2（P2）** `--draw-probe` | 改为 `--cull-probe` 的 `TotalCommands` / `ImageCommands` / 每帧命令数与耗时（§1.2 · §5 · §7-5） | ✅ 关闭 |
| **R2-3（P2）** T49-6 | 探针落点改为**主树可命中控件之上**，并断言返回值**精确等于该控件指针**（显式写明「避免 `nullptr` 静默判空」） | ✅ 关闭 |
| **R2-4（P3）** T49-2 取样 | 增「每个 `dest` 恰 1 条记录」自检 | ✅ 关闭 |
| **R2-5（P3）** 版本引用 | 顶栏改为审核稿 **v1.1** | ✅ 关闭 |
| **R2-6（P3）** 系数写法 | 改为 `1 - (srcA / 255) · (SCA / 255)` | ✅ 关闭 |
| **上游同步** | 需求稿升 **v1.3**：C49-11（`:176`）、闸门 §8.7 第 7 条（`:241`）、修订记录（`:247`）三处同步改口径 | ✅ 需求稿与初设稿不再分裂 |

> **注（R2-1 的处置优于建议）**：我原先只要求「前后快照逐字节一致」。v1.2 多做了关键一步——先用 `DrawRect(..., Color{0,0,0,0.0015f})` **真的造出** `A==0 && RGB != 哨兵` 的像素（`toByte(0.0015) = 0`，且 `preB/G/R = toByte(color·a)` 同样为 0，`GDIBackend.cpp:490-500`），Acrylic 清屏 `0x00382F2B` 的 RGB=(43,47,56)（`WindowBackdropTests.cpp:205-219`）⇒ 这些像素正落在修扫的目标集合里。**这样「误触发修扫」才从「改不动任何东西的 no-op」变成「必然改变像素」**——否则该用例本身也会是真空的。这一步是本轮质量的分水岭。

### 10.2 R3-1（P2）· T49-3 ② 的判别前提没有写成断言（不阻断进详设）

用例的**构造**现在是对的，快照对比也确实能在「误触发修扫」时变红。但「**dest 区确实存在 `A==0` 非哨兵像素**」这一前提只是**靠构造隐含**，没有被断言：

- 若日后有人给 `DrawRect(a<1)` 补上尾部修扫（这正是本 Phase 讨论过的「修好那个 wart」的改动，动机完全合理），dest 区会变成 `A=255`；此后**误触发修扫不再改变任何像素** ⇒ 用例恒绿，而 §2.3.1 里「误触发 `FixupSentinelFrosted` 时必红」这句就悄悄失效了。这与首轮 P2-4、二轮 R2-3 是同一类风险：**判据的判别力依赖一个没被钉住的前提**。
- **修法一行**：快照之后先断言「该区域 `A == 0` 且 `RGB != 清屏色` 的像素数 **> 0**」（`DrawRect` 刚整块写过，必然成立），再比对前后快照。这样「必红」是**结构性**的，不依赖前序路径当下恰好不修扫。

### 10.3 R3-2..3（P3，措辞）

| # | 位置 | 订正 |
|---|---|---|
| **R3-2** | §2.3.3 末句「末尾 `m_backdropActual != None` 时的 `FixupSentinelFrosted` 保持不变」 | 与 C49-11「早退不经过修扫」并存，易读成矛盾。改「**非早退路径**的尾部修扫保持不变；C49-11 早退路径不经过它」 |
| **R3-3** | §2.3.1「由 `T49-3 ②` … 逐字节钉死」 | 该句实际覆盖三件事：不触碰缓冲（可观测）、不触发修扫（经像素变化间接可观测）、**不建临时 DIB（不可观测）**。措辞收窄为「前两条由 T49-3 ② 钉死」，第三条作为实现约束保留即可 |

### 10.4 已核查但不登记为 finding 的两点

- **`--line-refs` 下该稿会报 2 条 `STYLE L12`**（`Project\ECDI_fake_harness\gui\src\PaintProbe.h` 无法在本仓解析）。这是**仓内既有形状**（`gdi-mixed-font-baseline-and-overhang-design.md:4` 同款；全仓 L12 共 64 条），且 `--line-refs` 是 opt-in 检查，不属本 Phase 引入的问题，无需处理。
- **T49-1 仍保留「源 `Image::pixels` 未被修改」**：经 `RecordingBackend` 这条断言本身判不出后端写回（值拷贝），但真正的判据已由 T49-3 / T49-4 承担（N49-4a）。此处保留属冗余而非错误。

### 10.5 三轮结论与规模

**结论：通过（可进详细设计）。** P0 / P1 清零；R2-1..6 全部关闭，且 R2-1 的处置比要求更硬——它把「等价性论证」换成了「语义定义 + 可证伪的前后快照」，并在夹具里主动造出了对抗状态。剩下的 1 项 P2 是**夹具加固**（一行断言），2 项 P3 是措辞，都不影响详设开工。

**规模不变**：本稿为既有文件升版，`docs/` 仍 **232**；收口值 = 用例 **663** · 公共头 **102** · 设计文档 **232**。

---

## §11 详设复核（设计稿 v1.0，2026-11-29）

> 详设稿 = [phase49-overlay-focus-animation-correctness-detailed-design.md](phase49-overlay-focus-animation-correctness-detailed-design.md) **v1.0**（517 行）。方法 = ① 10 处逐文件代码规格与真实源码逐行比对；② §2.2 的**全部像素期望值**按 `AlphaBlend` / `GL_MODULATE` 公式独立复算；③ 用 `g++` 实测 `sizeof`（现头文件）；④ 夹具可得性核查（类型/成员在目标 TU 里是否真的存在）。

### 11.1 代码规格逐行核对（10/10 与源码自洽）

| 位置 | 核对结论 |
|---|---|
| §1.1 `RenderCommand.h` | ✔ 末字段 + 默认 `White`；`RendererTests.cpp:112`/`:588` 的两字段聚合初始化确实只需零改动 |
| §1.2 `PaintContext.h/.cpp` | ✔ 默认实参只在头；`.cpp` 原样入命令、不 Clamp（与 `Color` 契约分工一致） |
| §1.3 `RenderingBackend.h`/`Renderer.cpp` | ✔ 纯虚无默认实参；只折 `dest`，`color` 不随 DPI |
| §1.4 `GDIBackend` | ✔ 与现函数逐行同构：早退在 `CreateCompatibleDC` **之前**；快路径判据 = 三通道皆 255；慢路径只写临时 DIB、A 原样（保预乘）；`ScaleChannel` 的 `+127` 四舍五入正确；`SCA = aByte`；修扫仅在非早退路径 |
| §1.5 `GLRenderer` | ✔ 插入点确实在 `m_boundTexture = 0`（`:654`）之前；`glColor4f(cr*ca, cg*ca, cb*ca, ca)` 与原文 `glColor4f(1,1,1,1)` 同点替换 |
| §1.6 `RecordingBackend` | ✔ `ImageDraw` 末字段 + 三参原样记录（不 Clamp / 不预乘） |
| §1.7 `Window::MultiplyCommandAlpha` | ✔ 与现实现同型，仅多一个 `is_same_v<DrawImageCommand>` 分支；`noexcept` 保留 |
| §1.8 `Widget.h` | ✔ `:528 ContainsPoint` / `:530 OnPaint` 确在 `protected`（`519+`）段内，钩子落点成立 |
| §1.9 四控件 | ✔ 四个 `protected` 段行号全中（CheckBox 27-41 / Radio 32-48 / Button 67-101 / TextBox 192+）；`AnimateBorderTo`/`AnimateFocusTo` 均为本类成员 |
| §1.10 `WindowProbe` | ✔ `recorder = recorderOwned.get()` 在 `std::move` 之前，次序正确 |

### 11.2 像素期望值独立复算（**全部命中**）

源图 = `32×32` premultiplied 50% **黄**：(B,G,R,A) = (0,128,128,128)；底色蓝 (0,0,255)。

| 调制色 | 文档期望 | 我的复算（`R` / `B`） | 判定 |
|---|---|---|---|
| `Color::White()` | (128,128,127) | R=128·1=128；B=0+255·(1−128/255)=127 | ✔ |
| `(1,1,1,0.5)` | (64,64,191) | R=128·(128/255)=64.3；B=255·(1−(128/255)²)=190.7 | ✔ |
| `(1,0,0,0.5)` | (64,0,191) | R=64.3；G 乘 0；B 同上 191 | ✔ |
| `(2,0,0,0.5)` | (64,0,191) | 先 Clamp ⇒ r=1，与上一行同 | ✔ |
| `(-1,0,0,-0.5)` | (0,0,255) | a→0 ⇒ 早退，底色不动 | ✔ |
| `(1,1,1,0)` | (0,0,255) | 同上，早退 | ✔ |
| GL 四条（Frame 1-4） | 同上 | `GL_MODULATE` + `(GL_ONE, 1−srcA)` 与 GDI 前两行同解 | ✔ |
| 缓存计数 | `miss==1` / `hit==3` | 帧1 miss、帧2-4 hit、帧5 早退不动计数器、帧6 旁路不计 | ✔ |

★ **最容易踩的坑本稿避开了**：既有夹具 `RendererTests.cpp:250-259` 的源图是「50% **红**」，若照抄该图，上表所有期望值都会错。详设特意改成「50% **黄**」并相应给出 (128,128,127) 这一组数——复算一致，说明数字是算出来的而不是抄的。

### 11.3 三项 P2（**均属「照抄会编不过 / 写不出」**，改文档即可）

**R4-1（P2）· T49-5 的「必须前置断言 `lround(slideOffsetY) <= -2`」没有观测面**

- `slideOffsetY` 是 `Window::OverlayEntry` 的**私有**字段（`Window.h:487-498`）；`Window` 公共面没有任何浮层透明度/滑移访问器（只有 `GetOverlayRoot()`，`Window.h:80`），红线 5 也排除「为本 Phase 新增公共调试访问器」。
- 文档的退路「（或通过绘制前探测稳定几何 `[x,x+w)×[y,y+h)` 与瞬时偏移 `-2` 验证）」更绕：观测绘制偏移必须出帧 → 出帧必须泵消息 → 泵消息可能叠加 `WM_TIMER`（正是 R2-4 那条），又回到不确定。
- **修法（推荐，且能顺手删掉这条前置断言）**：探针从 `y-2` 改成 **`y-1`**。瞬时矩形 = `[y+dy, y+h+dy)`，对**任意** `dy ∈ [-6,-1]` 都包含 `y-1`；而稳定矩形从 `y` 起，`y-1` 恒在其外。⇒ 「命中跟随滑移」的错误实现在 `dy == -1` 时也会被探到（`y-1` 命中浮层 ⇒ 断言失败），正确实现恒不命中。**判据从此对 `lround` 的具体值不敏感**，`dy == -1` 的假绿窗口自然消失。
- 备注：`y = 80` 时 `y-1 = 79` 落在锚点按钮 `[50,80)` 内，断言写成「返回值 ≠ 浮层（且 == 锚点按钮）」即可，与现文档口径一致。

**R4-2（P2）· T49-3 Phase B 引用的 `TestWindow` 在 `RendererTests.cpp` 里不存在**

- `struct TestWindow` 只定义在 `WindowBackdropTests.cpp:40`（匿名 namespace，`:36` 开），**跨不了 TU**；`RendererTests.cpp` 只有自己的 `MakeAlphaTestWindow`（`:319-338`，右下角**可见**窗口）。而 §2.1 把 T49-3 归在 `RendererTests.cpp`。
- **修法（推荐）**：把 Phase B 移到 `WindowBackdropTests.cpp`，**沿 `Test32AcrylicDrawRectSemantics`（`:399-451`）的现成夹具**——`TestWindow` + `BitsView` + `SetBackdropSurface(Acrylic, 0x00382F2B)` + 整缓冲逐像素断言全都在那儿，注册函数 `RegisterWindowBackdropTests()`（`:564`）也在；命名随该文件前缀 `WindowBackdrop.*`（如 `WindowBackdrop.DrawImageZeroAlphaSemantics`）。次选：在 `RendererTests.cpp` 复刻一个匿名 namespace 隐藏窗口 helper；不建议用可见的 `MakeAlphaTestWindow`。§2.1 归属表与 §3 Batch 1 范围随之调整。

**R4-3（P2）· §1.11 的 `PaintProbe` 片段引用了不存在的成员**

- 文档写 `++m_imageCommands; ++m_totalCommands;`；harness 实际是 `++m_images; OnCommand();`（`PaintProbe.cpp:59-63`；`OnCommand()` 私有、`m_images` 由 `ImageCommands()` 读，`PaintProbe.h:63`）。照抄 Batch 3 直接编不过。
- **修法**：
  ```cpp
  void PaintProbe::DrawImage(const Rect& dest, const Image& image, const Color& color) {
      ++m_images;
      OnCommand();
      m_inner->DrawImage(dest, image, color);   // ★ 逐参透传
  }
  ```

### 11.4 五项 P3

| # | 位置 | 订正 |
|---|---|---|
| **R4-4** | §1.1「`RenderCommand` variant 尺寸增大 16 字节」 | **实测不成立**（`g++` + 现头文件）：`DrawImageCommand` 56 → 72，`DrawTextCommand` = 104，`RenderCommand` **112 → 112**（最大分支是 `DrawTextCommand`）。ABI 不兼容**结论仍成立**（分支布局变了 + 纯虚签名 + 新增虚函数），依据改成「`DrawImageCommand` 布局变化；variant 尺寸虽不变，任何分支布局变化即 ABI 不兼容」 |
| **R4-5** | T49-9 的 `WidgetTests.cpp` | 该文件 include 列表（`:1-36`）无 `WindowProbe.h`，需补 `#include "WindowProbe.h"`（同目录先例 `OverlayTests.cpp:3`）。§1.10 只列了指针与 12 处调用点，漏了这一行 |
| **R4-6** | §4.4 的 `doc_lint --line-refs` 口径 | 按现状**不可满足**：初设稿在该命令下有 2 条 `STYLE L12`（`:69`/`:176` 的跨仓路径解析不到），而它是未跟踪文件 ⇒ 收口时相对 HEAD 就是「新增 style」。改法：把这两处写成**不带 `:行号`** 的形式或移进 fenced 块；或把口径改为「零新增 **defect**，style 与基线逐条比对」 |
| **R4-7** | T49-3 的注册名 | `GDIBackend.*` 前缀全仓不存在，同文件同族是 `Renderer.GDIBackendAlphaBlend`（`:793`）。若采纳 R4-2 迁移，则用 `WindowBackdrop.*` |
| **R4-8** | T49-6 | 建议补一条「关闭前」对照：`HideOverlay` 之前同一坐标 `HitTestWindow(140,115) == nullptr`，把「该点确实受该浮层影响」钉住（Modal 的 `hasActiveModal` 是**全局阻断**，与浮层矩形无关，没有这条时定位偏移了也看不出来） |

### 11.5 结论与规模

**结论：有条件通过（P2 ×3 · P3 ×5，P0 / P1 清零）。** 后端与控件规格逐行对得上源码，像素期望值**逐条复算一致**，分批与回滚边界清楚——这正是详设最容易出错的两块，本稿都过了。三项 P2 全是「照抄会编不过 / 判据写不出」的落地问题，只改文档，预计半天；改完即可按 Batch 1 开工。

**规模**：本稿未新增文件，`docs/` 仍 **233**；收口值 = 用例 **663** · 公共头 **102** · 设计文档 **233**。

---

## §12 修订记录

- **v1.3（2026-11-29）**：新增 §11 详设复核（详设 v1.0）：10 处代码规格逐行核对（10/10 自洽）；T49-3/T49-4 的**全部像素期望值独立复算一致**；新增 R4-1（T49-5 前置断言无观测面，P2 · 建议改探 `y-1`）、R4-2（`TestWindow` 跨 TU 不可用，P2 · 建议迁 `WindowBackdropTests.cpp`）、R4-3（`PaintProbe` 片段成员名不存在，P2）；R4-4..8（variant 尺寸实测不变 · `WidgetTests` 缺 include · `--line-refs` 口径不可满足 · 注册名前缀 · T49-6 补关闭前对照，P3）。
- **v1.2（2026-11-29）**：新增 §10 三轮复核（设计稿 v1.2）：R2-1..6 **6/6 关闭**（含需求稿 v1.3 上游同步）；新增 R3-1（T49-3 ② 判别前提未断言，P2）、R3-2..3（措辞，P3）；登记两点「已核查但不登记」（L12 既有形状、T49-1 冗余断言）。**结论转为通过**。
- **v1.1（2026-11-29）**：新增 §8 二轮复核（设计稿 v1.1）：首轮 13 项核对（12 关闭、P1-2 转出）；新增 R2-1（C49-11 不变量可举反例 + 验收用例真空，P1）、R2-2（`--draw-probe` 不存在，P2）、R2-3（T49-6 Modal 判据可静默判空，P2）、R2-4..6（P3）。
- **v1.0（2026-11-29）**：首轮审核（设计稿 v1.0）：P0 ×1 · P1 ×2 · P2 ×5 · P3 ×5。
