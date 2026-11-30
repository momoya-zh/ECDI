# Phase 49 · 浮层过渡与焦点视觉运行时一致性 · 初步设计

> 状态：**v1.3（2026-11-29）：三轮审核通过（P0/P1 清零）并吸收 R3-1..3；用户已全按推荐案拍板 §7（D49-1A / D49-2A / D49-3 / D49-4 / D49-5a + 跨仓 R49-1 + 立项账本），放行进入详细设计**。
> 上游 = [phase49-overlay-focus-animation-correctness-requirements.md](phase49-overlay-focus-animation-correctness-requirements.md)（v1.3）· 审核 = [phase49-overlay-focus-animation-correctness-design-review.md](phase49-overlay-focus-animation-correctness-design-review.md)（v1.2）。
> ★ 基线：HEAD `f80cbb8`；用例 **653 → 663**（+10：`T49-1..10`）、公共头 **102**（不变）、设计文档 **232 → 233**（含后续详细设计稿；收口续订见 §5）。

---

## §1 改动总览与接口清单

### 1.1 公共接口变更（公共头 `102` 不变，不新增头文件）

1. **`ECDI/include/ECDI/Render/RenderCommand.h`（`:72-76`）**：`DrawImageCommand` **结构体末尾**追加字段：
   ```cpp
   struct DrawImageCommand
   {
       Rect dest;
       Image image;
       Color color = Color::White(); ///< 非预乘（straight）RGBA 调制色；White 为恒等值
   };
   ```
   - 追加在末尾可保持既有两字段聚合初始化（`RendererTests.cpp:112`、`:588`）零改动通过编译，默认值自动为 `Color::White()`。

2. **`ECDI/include/ECDI/Render/PaintContext.h`（`:71`）**：`DrawImage` 追加带默认值的第三参：
   ```cpp
   void DrawImage(const Rect& dest, const Image& image,
                  const Color& color = Color::White());
   ```
   - 既有两参调用点（`RendererTests.cpp:167` `:200`、`IconDecodeTests.cpp:394`、`ImageDecodeTests.cpp:195`、`examples/VisualTest/main.cpp:92`）零改动兼容，且命令颜色恒为 `Color::White()`（C49-1）。

3. **`ECDI/include/ECDI/Render/RenderingBackend.h`（`:124`）**：纯虚接口追加第三参，**不放默认实参**：
   ```cpp
   virtual void DrawImage(const Rect& dest, const Image& image,
                          const Color& color) = 0;
   ```
   - 两层独立依据：① 沿 `RenderingBackend.h:66` 的**单一默认值来源**原则——默认 `Color::White()` 只归 `PaintContext::DrawImage` 一处承载，不让后端接口形成第二处默认值来源；② 规避 C++ 虚函数默认实参按静态类型绑定的常规陷阱。

4. **`ECDI/include/ECDI/Widget/Widget.h`（`:369` 及 `protected` 区）**：
   - `SetShowFocusRect` 改为 **Template Method** 并**移除 `noexcept`**（见 §4.1 核查）：
     ```cpp
     void SetShowFocusRect(bool show) {
         if (m_showFocusRect == show) {
             return;
         }
         m_showFocusRect = show;
         OnShowFocusRectChanged();
         Invalidate();
     }
     ```
   - `protected` 区新增受保护虚钩子（`protected` 面 **+1**）：
     ```cpp
     /// @brief ShowFocusRect 真变后的子类视觉重定目标钩子（基类默认空实现；重绘已由 SetShowFocusRect 保底）
     virtual void OnShowFocusRectChanged() {}
     ```

5. **派生控件 `protected` 区声明 `override`**（公共可调用 API 零新增）：
   - `CheckBox.h`（`:38` 旁）、`Radio.h`（`:45` 旁）：`void OnShowFocusRectChanged() override;`
   - `Button.h`（`:83` 旁）、`TextBox.h`（`:195` 旁）：`void OnShowFocusRectChanged() override;`（按推荐案 D49-5a 纳入；若延期则不改这两个文件）。

### 1.2 内部接口、测试替身与跨仓消费方变更

- **`ECDI/src/Render/Renderer.cpp`（`:103-108`）**：`ExecuteCommand(const DrawImageCommand&, float)` 改为 `m_backend.DrawImage(ScaleRect(cmd.dest, scale), cmd.image, cmd.color);`（`color` 与 `image` 均不随 DPI 缩放）。
- **`GDIBackend.h/.cpp`、`GLRenderer.h/.cpp`**：同步更新 `DrawImage` override 签名与实现（详见 §2.3 / §2.4）。
- **`ECDI/src/Render/RecordingBackend.h/.cpp`（`:68-72`、`:116`、`:40-44`）**：
  - `RecordingBackend::ImageDraw` 末尾追加 `Color color = Color::White();`；
  - `RecordingBackend::DrawImage` 同步三参并原样记录 `imageCalls.emplace_back(ImageDraw{ dest, image, color });`（不 Clamp、不预乘，保证测试能直接观测命令原值）。
- **`ECDI/src/Tests/WindowProbe.h`（`:49-67`）**：新增非拥有观测指针 `RecordingBackend* recorder = nullptr;`（在构造将 `recorderOwned` 移交 `RenderServices` 前保存裸指针），供 `T49-2` 在整窗浮层帧中直接断言 `DrawImage` 调制参数，不放宽产品类 `private`。
- **跨仓第 4 个 `RenderingBackend` 实现者（P0 交付项 `R49-1`，沿 `phase33-draw-arc-requirements.md:67` R9 先例）**：
  - `D:\Project\ECDI_fake_harness\gui\src\PaintProbe.h:38`、`PaintProbe.cpp:59-62` 同步三参 `DrawImage(const Rect& dest, const Image& image, const Color& color) override`，并**逐参透传**给 `m_inner->DrawImage(dest, image, color)`（不得吞掉 `color` 传 `White`，否则 harness 图片探针静默丢失调制），分类计数与计时语义保持不变；验收须含 **harness 重建 + `--cull-probe` 的 `TotalCommands` / `ImageCommands` / 每帧命令数与耗时读数与改前一致**。

---

## §2 模块一：DrawImage 调制全链（R49-A · D49-1A）

> 若用户最终拍板选 **D49-1B（`float opacity = 1.0f` 标量）**，本节改动面仅收窄为：三层参数由 `Color` 换为 `float opacity`、GDI 去掉 §2.3.2 的 RGB 逐像素分支、GL 固定 `glColor4f(ca, ca, ca, ca)`；其余架构（命令区间隔离、缓存正交、零 alpha 早退、调用点与跨仓 `PaintProbe` 同步）完全不变。

### 2.1 数学契约与「先 Clamp 后相乘」不变量

- `Image` 像素为 32bpp **premultiplied BGRA** `(B_p, G_p, R_p, A_s)`，满足 $B_p, G_p, R_p \le A_s$。
- `DrawImageCommand::color` 为 **straight RGBA** `(r, g, b, a)`，构造不 Clamp，由后端在消费前逐分量 Clamp：
  $$c_r = \mathrm{clamp}(r, 0, 1),\quad c_g = \mathrm{clamp}(g, 0, 1),\quad c_b = \mathrm{clamp}(b, 0, 1),\quad c_a = \mathrm{clamp}(a, 0, 1)$$
- 调制后的目标预乘源像素为：
  $$(R_{\text{out}}, G_{\text{out}}, B_{\text{out}}, A_{\text{out}}) = (R_p \cdot c_r \cdot c_a,\; G_p \cdot c_g \cdot c_a,\; B_p \cdot c_b \cdot c_a,\; A_s \cdot c_a)$$
- **为何必须先 Clamp 再相乘**：
  - 因为 $R_p \le A_s$ 且 $c_r, c_a \in [0, 1]$，故 $R_{\text{out}} \le A_s \cdot c_a = A_{\text{out}}$，预乘不变量（C49-3）对任意越界输入恒成立。
  - 若反过来把 `r * a` 交给 `glColor4f` 乘后 Clamp，`(2, 1, 1, 0.5)` 会得出 `(1.0, 0.5, 0.5, 0.5)`（`R > A`），`(-1, 1, 1, -0.5)` 会得出 `(0.5, 0, 0, 0)`（全透明红光），破坏 C49-3 并导致双后端分裂。

### 2.2 `PaintContext` → `Window::MultiplyCommandAlpha` → `Renderer`

- `PaintContext::DrawImage(dest, image, color)`：`m_commands.emplace_back(DrawImageCommand{ dest, image, color });`（原样入命令，不 Clamp）。
- `Window.cpp:47-59` 的 `MultiplyCommandAlpha` 在 `if constexpr` 列表补入 `|| std::is_same_v<T, DrawImageCommand>`：
  ```cpp
  c.color.a *= alpha;
  ```
  - 与其余 6 类绘制命令完全同型：**叠乘（`*=`）而非覆盖（`=`）**，满足 C49-10；
  - 复用 `PaintOverlayTree` 既有的 `[cmdStart, m_commands.size())` 区间循环（`Window.cpp:1372-1379`），主内容树与其它浮层命令绝对隔离（C49-2）；
  - `entry->opacity >= 0.999f` 时跳过倍乘循环，`opacity <= 0.001f` 时跳过整棵浮层绘制，默认与稳定态零额外开销（C49-9）。

### 2.3 `GDIBackend::DrawImage` 双路径与零 alpha 早退（闸门 §8.7）

在 `GDIBackend.cpp:1275-1357` 中按如下顺序执行：

1. **可用性守卫与先 Clamp 量化**：
   ```cpp
   if (!BackendContract::ImageIsDrawable(image)) {
       return;
   }
   const auto ToByte = [](float v) -> BYTE {
       const float clamped = std::clamp(v, 0.0f, 1.0f);
       return static_cast<BYTE>(clamped * 255.0f + 0.5f);
   };
   const BYTE aByte = ToByte(color.a);
   if (aByte == 0) {
       return; // C49-11：全透明早退
   }
   const BYTE rByte = ToByte(color.r);
   const BYTE gByte = ToByte(color.g);
   const BYTE bByte = ToByte(color.b);
   ```
   - **C49-11 语义定义（v1.2 改口径，回应二轮审核 R2-1）**：
     - **本 Phase 直接定义的语义**：`aByte == 0` 的 `DrawImage` **不触碰背景缓冲、不建临时 DIB、也不触发尾部 `FixupSentinelFrosted` 修扫**。
     - **为何改作语义定义而非「与 `SCA=0` + 修扫逐位等价」的推导**：二轮复核实测 `GDIBackend::DrawRect` 在 `m_backdropActual != None && color.a < 1` 时调 `WriteRoundedRectPremultiplied` 后直接 return（`GDIBackend.cpp:718-739`），无尾部修扫；在浮层淡出末段 `opacity ∈ (0.001, 0.00196)` 窗口内（`PaintOverlayTree:1366` 仅跳过 `<= 0.001f`），该函数会写出 `(0, 0, 0, 0)`，在 `Acrylic`（`0x00382F2B`）下属于 `A == 0 && RGB != clearRGB`。此时「先 `AlphaBlend(SCA=0)` 再修扫」会把前序像素误抬为 `A = 255`，而直接早退不会破坏前序像素——因此早退语义本身优于「先混再修扫」，将其明确为定义，其中「不触碰缓冲 / 不触发修扫」由 `T49-3 ②` 在 `Acrylic` 模式下经 `DebugBackBufferBits()` 前后快照逐字节钉死（「不建临时 DIB」由代码路径审阅保证，不混入像素观测口径，见 §6）。

2. **临时 DIB 拷贝（快路径 vs. RGB 调制路径）**：
   - **快路径判据**：`const bool isRgbIdentity = (rByte == 255 && gByte == 255 && bByte == 255);`
     - 命中（包括默认 `Color::White()` 与全部浮层 alpha 淡入/淡出）：维持既有逐行 `memcpy`，**零额外像素循环**。
   - **RGB 调制路径（`!isRgbIdentity`）**：
     - 仅写临时 DIB `dst`（绝不触碰 `image.pixels`，满足 C49-3），逐行逐像素按预乘通道缩放 B/G/R，A 通道原样保留：
       ```cpp
       const auto ScaleChannel = [](BYTE src, BYTE factor) -> BYTE {
           return static_cast<BYTE>((static_cast<unsigned>(src) * factor + 127u) / 255u);
       };
       // 对每像素 (B, G, R, A)：
       dstRow[x * 4 + 0] = ScaleChannel(srcRow[x * 4 + 0], bByte);
       dstRow[x * 4 + 1] = ScaleChannel(srcRow[x * 4 + 1], gByte);
       dstRow[x * 4 + 2] = ScaleChannel(srcRow[x * 4 + 2], rByte);
       dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
       ```
     - **预乘合法性验证**：因源像素满足 `srcB <= srcA` 且 `bByte <= 255`，故 `dstB <= srcB <= srcA = dstA`，临时 DIB 严格满足 `AC_SRC_ALPHA` 的预乘前置条件。
3. **统一 `AlphaBlend` 提交**：
   - `blend.SourceConstantAlpha = aByte;`（取代原固定 `255`）。
   - Win32 `AlphaBlend` 以 `AC_SRC_OVER | AC_SRC_ALPHA` 合成：源 RGB 按 `SCA / 255` 缩放，目标项以 `1 - (srcA / 255) · (SCA / 255)` 为混合系数，源端等效输入精确等于 `(B_p·c_b·c_a, G_p·c_g·c_a, R_p·c_r·c_a, A_s·c_a)`，与 §2.1 公式一致。
   - 非早退路径末尾的 `FixupSentinelFrosted`（`m_backdropActual != BackdropMode::None`）保持不变。

### 2.4 `GLRenderer::DrawImage` 调制与缓存正交

在 `GLRenderer.cpp:639-716` 中：

1. **先 Clamp 与零 alpha 早退**：
   - 在 `!m_ready || !BackendContract::ImageIsDrawable(image)` 之后立即计算：
     ```cpp
     const float cr = std::clamp(color.r, 0.0f, 1.0f);
     const float cg = std::clamp(color.g, 0.0f, 1.0f);
     const float cb = std::clamp(color.b, 0.0f, 1.0f);
     const float ca = std::clamp(color.a, 0.0f, 1.0f);
     if (ca <= 0.0f) {
         return;
     }
     ```
   - 早退发生在修改 `m_boundTexture` 与缓存查询之前，零 GL 状态污染。
2. **纹理缓存完全不变（C49-4）**：
   - `ImageCacheKey{ width, height, hLo, hHi }`、LRU 淘汰与大图像旁路均原样保留；缓存纹理永远保存未调制源图。
3. **绘制调制（严禁调用 `Shade(color)`）**：
   - `GLRenderer.cpp:700-701` 保持 `glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);`，将固定 `glColor4f(1.0f, 1.0f, 1.0f, 1.0f);` 替换为：
     ```cpp
     glColor4f(cr * ca, cg * ca, cb * ca, ca);
     ```
   - 在固定管线默认 `GL_MODULATE` 下，片元输出 = `texel * (cr*ca, cg*ca, cb*ca, ca)`，精确命中 §2.1 公式；`Color::White()` 时为 `(1, 1, 1, 1)`，逐位等价于原路径。

### 2.5 签名同步点与调用点全量精算（闸门 §8.5，HEAD `f80cbb8` 亲核）

| 类别 | 数量 | 具体位置 | 改造方式 |
|---|---|---|---|
| 库内头文件签名同步点 | **5 处** | `PaintContext.h:71` · `RenderingBackend.h:124` · `GDIBackend.h:53` · `GLRenderer.h:75` · `RecordingBackend.h:116` | 同步三参声明（仅 `PaintContext.h` 带默认实参） |
| 库内产品实现/转发 | **5 处** | `Renderer.cpp:107` · `PaintContext.cpp:66` · `GDIBackend.cpp:1275` · `GLRenderer.cpp:639` · `RecordingBackend.cpp:40` | 同步三参定义与转发/实现 |
| **跨仓实现者（P0）** | **2 处** | `ECDI_fake_harness/gui/src/PaintProbe.h:38` · `PaintProbe.cpp:59-62` | 同步三参 override 并**逐参透传**给 `m_inner->DrawImage` |
| 库内测试直接调后端 | **12 处** | `GLBackendTests.cpp:130, 422, 459, 486, 494, 507, 508, 518, 519, 788, 789`（×11）· `RendererTests.cpp:260`（×1） | 补第三参 `Color::White()` |
| 库内测试经 `PaintContext` | **4 处** | `RendererTests.cpp:167, 200` · `IconDecodeTests.cpp:394` · `ImageDecodeTests.cpp:195` | 保持两参（走默认 `Color::White()`） |
| 命令聚合初始化 | **2 处** | `RendererTests.cpp:112, 588` | 保持两字段（末字段默认 `Color::White()`） |
| 示例程序 | **1 处** | `examples/VisualTest/main.cpp:92` | 经 `PaintContext`，保持两参不变 |

---

## §3 模块二：浮层滑移与命中生命周期契约（R49-B · D49-2A）

- **产品代码零改动**：经核查 `Window.cpp:568-627`（`HitTestWindow`）、`:1177-1300`（`ShowOverlay` / `HideOverlay`）、`:1351-1398`（`PaintOverlayTree`），现有实现已严格满足 D49-2 四态表：
  1. **打开动画中**：`PaintOverlayTree` 按 `lround(slideOffsetX/Y)` 偏移绘制，不写回 `Widget::SetPosition`（C49-6）；`HitTestWindow` 直接读 `child->GetX()/GetY()`，稳定几何立即可交互（C49-5）。
  2. **打开完成 / `animate == false`**：`opacity == 1`、`slideOffset == 0`，绘制与命中重合。
  3. **关闭动画中**：`HideOverlay` 同帧置 `closing = true`，`HasActiveOverlay` 返回 `false`，`HitTestWindow` 跳过该浮层（Normal 回落主树、Modal 不再兜底阻断），`onClosed` 与卸载仍延迟到 `FinalizeOverlayClose`。
  4. **Tooltip 任意阶段**：`HitTestWindow` 跳过 `m_tooltipLayer`，永远穿透。
- **收口交付物**：在 `OverlayTests.cpp` 补齐 `T49-5`（打开滑移稳定命中）与 `T49-6`（关闭即时失去输入），并用 `N49-2` 负对照验证测试确实能区分「稳定命中」与「跟随滑移命中」。
- **T49-5 夹具几何与硬约束（v1.1 收紧防假绿）**：
  - 必须构造**带 `anchorWidget` 的 `OverlayLayer::Normal` 浮层**并设 `AnchorPlacement::Below`、`animate = true`（`Modal` 或无锚点时 `ComputeOverlaySlideOffset` 返回 `(0,0)`，`Window.cpp:36`）。
  - **不泵消息硬约束**：`ShowOverlay` 后直接调用 `AnimationManager::Tick(75ms)` 并立即探测 `HitTestWindow`，**期间不得泵消息**（避免真实 `WM_TIMER` 叠加推进把 `lround(slideOffsetY)` 推回 `0`）。
  - **数字对齐与强判据**：`startSlideY = -6.0f`，`Tick(75ms)`（150ms 总长下 `t = 0.5`、`EaseOut = 0.75`）得 `slideOffsetY = -6.0f * (1.0f - 0.75f) = -1.5f`，`std::lround(-1.5f) == -2`。夹具必须前置断言 **`std::lround(slideOffsetY) <= -2`**（弱写「非零负值」时 `dy == -1` 也能过，会导致探针 `y - 2` 对两种实现都返回未命中，使 `N49-2` 假绿）：
    - 设稳定矩形为 `[x, x+w) × [y, y+h)`，瞬时绘制矩形为 `[x, x+w) × [y-2, y+h-2)`；
    - 探测**仅稳定覆盖条带** `(x + w/2, y + h - 1)` → 必须命中浮层；
    - 探测**仅瞬时覆盖条带** `(x + w/2, y - 2)` → 必须不命中浮层；
    - 同时断言浮层 `GetX()/GetY()/GetWidth()/GetHeight()` 与 `NeedsLayout()` 全程未变（C49-6）。

---

## §4 模块三：焦点视觉开关与四控件重定目标（R49-C/D · D49-3/4/5a）

### 4.1 `Widget::SetShowFocusRect`（Template Method + 移除 `noexcept`）

- **结构性重绘不变量**：
  - 将 `if (m_showFocusRect == show) return; m_showFocusRect = show; OnShowFocusRectChanged(); Invalidate();` 固定在基类 `Widget::SetShowFocusRect` 中，基类默认 `OnShowFocusRectChanged()` 为空函数。
  - 同值调用零副作用（不调钩子、不 `Invalidate`、不动布局脏）；真变调用恒保证一次 `Invalidate()` 且不触碰 `NotifyGeometryChanged`（C49-7）。
- **`noexcept` 移除核查（闸门 §8.6）**：
  - 全库搜索 `SetShowFocusRect` 仅命中 `WidgetTests.cpp:241, 245, 251` 三处普通测试函数，无任何 `noexcept` 函数调用或函数指针类型绑定。移除 `noexcept` 源码 100% 兼容。

### 4.2 `CheckBox` / `Radio` 重定目标（D49-4 · 必须收口）

- **`CheckBox::OnShowFocusRectChanged()`**（`CheckBox.cpp`）：
  ```cpp
  void CheckBox::OnShowFocusRectChanged() {
      AnimateBorderTo(GetTargetBorderColor());
  }
  ```
- **`Radio::OnShowFocusRectChanged()`**（`Radio.cpp`）：
  ```cpp
  void Radio::OnShowFocusRectChanged() {
      AnimateBorderTo(GetTargetBorderColor());
  }
  ```
- **关键性质验证**：
  - 复用既有 `AnimateBorderTo`：有 Window 时从**当前** `m_displayedBorder` 以 150ms EaseOut 重启同一 `m_borderAnimToken`（自动替换旧动画）；目标已等于 `m_displayedBorder` 时自动 `Cancel(m_borderAnimToken)`，消除旧回调回写（C49-8）；无 Window 时即时赋值。
  - 不触碰 `m_backgroundAnimToken`、`m_checkAnimToken`（CheckBox）与 `m_dotAnimToken`（Radio）。
  - 不在 override 内重复调用 `Invalidate()`（基类 setter 已结构性保证）。

### 4.3 `Button` / `TextBox` 同根闭环（推荐案 D49-5a，附 D49-5b 差分）

- **推荐案 D49-5a（四类控件统一双向 150ms 平滑过渡）**：
  1. `Button::OnShowFocusRectChanged()`（`Button.cpp`）与 `TextBox::OnShowFocusRectChanged()`（`TextBox.cpp`）：
     ```cpp
     void Button::OnShowFocusRectChanged() {
         AnimateFocusTo((HasFocus() && ShowFocusRect()) ? 1.0f : 0.0f);
     }
     ```
     （`TextBox` 同形，不触碰 `m_showCaret`、光标闪烁定时器、IME Caret 或文本内缩。）
  2. 清理绘制侧冗余硬门控：
     - `Button.cpp:331`：`if (m_displayedFocusAlpha > 0.001f && ShowFocusRect())` → `if (m_displayedFocusAlpha > 0.001f)`
     - `TextBox.cpp:1566`：`if (m_displayedFocusAlpha > 0.001f && ShowFocusRect())` → `if (m_displayedFocusAlpha > 0.001f)`
  3. **非默认路径行为变化显式登记（v1.1 补全两档 + 跨仓背书）**：
     - 默认路径（`ShowFocusRect() == true`）：该门控原本恒真，移除后**逐位等价**（红线 1）；
     - 离线/未聚焦或 `ShowFocusRect() == false` 期间获焦：`OnFocusGained` 传目标 `0.0f`，`m_displayedFocusAlpha` 恒为 `0.0f`，不绘制焦点框；
     - **跨仓真实消费者背书**：`ECDI_fake_harness` 仅有的两处 `SetShowFocusRect(false)`（`PromptBar.cpp:65`、`AppTranscript.cpp:2340`）均在**构造期 / 挂树前**调用，此时无 Window ⇒ 走即时到位分支，**现有业务行为零变化**；
     - **运行时持焦期间切换 `SetShowFocusRect(false)` 的两档可观测变化**：① 改前 `SetShowFocusRect` 不调用 `Invalidate()`，焦点框要等到下一次无关重绘才消失；改后立即请求重绘；② 消失方式由「下次重绘时整块瞬隐」变为「150ms 平滑淡出」，与 CheckBox / Radio 完全统一，且消除后台空跑 150ms 隐形动画。
- **备选差分 D49-5b（若拍板坚持关闭瞬隐）**：
  - 保留 `Button.cpp:331` / `TextBox.cpp:1566` 的 `&& ShowFocusRect()`；
  - `OnShowFocusRectChanged()` 在 `ShowFocusRect() == false` 时改为取消 `m_focusAnimToken` 并直接置 `m_displayedFocusAlpha = 0.0f`（不启 150ms 空跑动画），仅在 `HasFocus() && ShowFocusRect()` 时调用 `AnimateFocusTo(1.0f)`。

---

## §5 改动文件清单与影响评估

| 文件 | 改动类别 | 改动摘要 |
|---|---|---|
| `ECDI/include/ECDI/Render/RenderCommand.h` | 公共头（+1 字段） | `DrawImageCommand` 末尾追加 `Color color = Color::White();` |
| `ECDI/include/ECDI/Render/PaintContext.h` | 公共头（+1 默认参） | `DrawImage` 追加 `const Color& color = Color::White()` |
| `ECDI/include/ECDI/Render/RenderingBackend.h` | 公共头（纯虚签名） | `DrawImage` 追加 `const Color& color`（无默认实参） |
| `ECDI/include/ECDI/Widget/Widget.h` | 公共头（protected +1） | `SetShowFocusRect` 改 Template Method + 去 `noexcept`；新增 `virtual void OnShowFocusRectChanged() {}` |
| `ECDI/include/ECDI/Widget/CheckBox.h` · `Radio.h` | 公共头（protected override） | 声明 `void OnShowFocusRectChanged() override;` |
| `ECDI/include/ECDI/Widget/Button.h` · `TextBox.h` | 公共头（protected override，D49-5） | 声明 `void OnShowFocusRectChanged() override;` |
| `ECDI/src/Render/PaintContext.cpp` · `Renderer.cpp` | 渲染实现 | `DrawImage` 构造与转发携带 `color` |
| `ECDI/src/Render/GDIBackend.h/.cpp` | 后端实现 | 三参 override；先 Clamp、`aByte==0` 早退、`rgb==255` 快路径、非 White 临时 DIB RGB 缩放、`SourceConstantAlpha = aByte` |
| `ECDI/src/Render/GLRenderer.h/.cpp` | 后端实现 | 三参 override；先 Clamp、`ca<=0` 早退、`glColor4f(cr*ca, cg*ca, cb*ca, ca)`，缓存键/纹理不变 |
| `ECDI/src/Render/RecordingBackend.h/.cpp` | 测试替身 | `ImageDraw` 加 `color`；三参 override 原样记录 |
| `ECDI/src/Window/Window.cpp` | 浮层实现 | `MultiplyCommandAlpha` 补 `DrawImageCommand` 分支（`c.color.a *= alpha;`） |
| `ECDI/src/Widget/CheckBox.cpp` · `Radio.cpp` | 控件实现 | 实现 `OnShowFocusRectChanged()` 调 `AnimateBorderTo(GetTargetBorderColor())` |
| `ECDI/src/Widget/Button.cpp` · `TextBox.cpp` | 控件实现（D49-5） | 实现 `OnShowFocusRectChanged()`；D49-5a 同步清理 `OnPaint` 冗余 `&& ShowFocusRect()` |
| `ECDI/src/Tests/WindowProbe.h` | 测试夹具 | 暴露非拥有 `RecordingBackend* recorder = nullptr;` |
| `ECDI/src/Tests/RendererTests.cpp` · `GLBackendTests.cpp` · `OverlayTests.cpp` · `CheckBoxTests.cpp` · `WidgetTests.cpp` | 测试（**+10 → 663**） | 更新 12 处直接调后端调用点 + 新增 `T49-1..10`（沿既有 `Register*Tests()` 挂载） |
| **`ECDI_fake_harness/gui/src/PaintProbe.h/.cpp`** | **跨仓交付项（P0 · R49-1）** | 同步三参 `DrawImage` override 并逐参透传给 `m_inner->DrawImage`；重建并验证 `--cull-probe` 的 `TotalCommands` / `ImageCommands` / 每帧命令数与耗时读数不回归 |
| `docs/usage.md` | 文档同步 | `:152` 更新 `SetShowFocusRect` 描述（D49-5a 目标动画驱动）；`:553` / `:615` 补 `DrawImage` 第三参 |
| `docs/dev/README.md` · `README.md` | 落地锚点续订（收口项） | 收口时同步续订规模锚点（测试 **663** · 公共头 **102** · 设计文档实测数）与阶段表，确保 `doc_lint` L13 绿 |

- **公共头总数**：维持 **102** 不变。
- **ABI / 源码兼容**：
  - **ABI 不兼容**：`Widget` 新增虚函数改变 vtable 布局，`DrawImageCommand` +16B 改变 `RenderCommand` / `CommandBuffer` 尺寸；本仓静态库与外部消费工程（`ECDI_fake_harness`）须整体重编。
  - **源码兼容**：业务侧 `PaintContext::DrawImage(dest, img)` 与 `Widget::SetShowFocusRect(bool)` 100% 源码兼容；`RenderingBackend` 子类（库内 3 个 + 跨仓 `PaintProbe`）须同步三参 override（已全部纳入上表）。

---

## §6 测试矩阵细化与负对照执行计划（+10 → 663）

| 用例 | 归属文件 | 核心场景与断言 |
|---|---|---|
| **T49-1** | `RendererTests.cpp` | 两参 `PaintContext::DrawImage` → `Renderer::Execute(..., scale=1.5f)` → `RecordingBackend`：断言 `color == Color::White()`、`dest` 按 1.5 缩放、源 `Image::pixels` 未被修改；再测显式传非 White `color` 原样转发 |
| **T49-2** | `OverlayTests.cpp` | 基于 `WindowProbe`（使用新增 `recorder` 指针）：**硬约束** `ShowOverlay` 在 `ShowAndSettle` 之后，且 `Tick` 与出帧之间不额外泵消息；出帧前执行 `recorder->draws.clear()` 与 `recorder->imageCalls.clear()`。主树放一张源图，浮层内同帧发 `DrawRect` + 两张 `DrawImage`（一张默认 White，一张预设 `color.a = 0.5f`），各用不同 `dest` 区分。推进到中间帧并出帧后：① 断言每个 `dest` 在 `recorder->imageCalls` 中**恰好有 1 条记录**（若 `PumpOneFrame` 先吃到 `WM_TIMER` 出了 2 帧则立刻暴露，避免默认取首/末帧）；② **前置断言实测浮层 `rectAlpha ∈ (0.001f, 0.999f)`**（防止真实 `WM_TIMER` 叠加使 `opacity >= 0.999` 跳过倍乘导致假绿）；③ 以实测 `p = rectAlpha` 断言浮层 White Image 的 `color.a ≈ p`、半透明 Image 的 `color.a ≈ 0.5f * p`（叠乘非覆盖 C49-10）、主树 Image 的 `color == Color::White()`（区间隔离 C49-2） |
| **T49-3** | `RendererTests.cpp` | 复用既有真 GDI 窗口 + `GetPixel` 夹具：① 默认 `None` 态下，底色已知，分别绘 White、纯 alpha `0.5`、非 White RGB `(1, 0, 0, 0.5)`、越界 `Color(2, 0, 0, 0.5)` 与零 alpha `Color(1, 1, 1, 0)`，断言像素符合预乘合成公式（容差 ±3），且调用方 `Image::pixels` 逐字节未被改写（承接 N49-4a）；② **Acrylic 衬底态子用例（C49-11）**：设置 `SetBackdropSurface(BackdropMode::Acrylic, 0x00382F2B)`，先在 dest 区经 `DrawRect(..., Color{0,0,0,0.0015f})` 构造含 `(0,0,0,0)` 的真实前序缓冲状态，经既有内部观测缝 **`DebugBackBufferBits()`**（`GDIBackend.h:75`）拍取整块缓冲快照 → **快照后须前置断言 dest 区内 `A == 0 && (B, G, R) != (0x2B, 0x2F, 0x38)` 的像素数 `> 0`**（防日后 `DrawRect(a<1)` 补修扫导致本测悄悄判空） → 以 `Color(1, 1, 1, 0)` 调用 `DrawImage` → 断言**调用前后背景缓冲逐字节完全一致（含 A 通道）**（既钉死不触碰缓冲，也在误触发 `FixupSentinelFrosted` 时必红） |
| **T49-4** | `GLBackendTests.cpp` | 复用 `HiddenGLWindow + CaptureBackbufferRGBA`：覆盖缓存命中与超大绕过两条路；同源图先后以 `(1,1,1,0.5)` → `(1,1,1,1)` → `(1,0,0,0.5)` → `(2,1,1,0.5)` 绘制并读回像素，断言各自精确命中预乘公式（容差 ±3）、不串色、不出现加法发光、缓存命中计数符合预期，且调用方 `Image::pixels` 逐字节未被改写（承接 N49-4a/b） |
| **T49-5** | `OverlayTests.cpp` | 带 `anchorWidget` 的 `Normal` 层浮层（`AnchorPlacement::Below`，`animate=true`），`ShowOverlay` 后直接 `Tick(75ms)` **不泵消息**，前置断言 **`std::lround(slideOffsetY) <= -2`**（预期 `-2`）：探测稳定-only 条带 `(x + w/2, y + h - 1)` 命中浮层、瞬时-only 条带 `(x + w/2, y - 2)` 不命中浮层；全程断言浮层几何与 `NeedsLayout()` 不变 |
| **T49-6** | `OverlayTests.cpp` | `Normal` 与 `Modal` 浮层（`animate=true`）各自叠加在**主树某个可命中控件**之上；调用 `HideOverlay` 后、关闭动画完成前：断言 `HasActiveOverlay` 同帧为 `false`，在覆盖该主树控件的坐标点探测 `HitTestWindow`，**断言返回值精确等于该主树控件指针**（Normal 与 Modal 均须返回该主树控件而非仅断言「非浮层」，避免 Modal 仍阻断返回 `nullptr` 时静默判空）；`onClosed` 此时未触发，Tick 完后触发 |
| **T49-7** | `CheckBoxTests.cpp` | 持焦 CheckBox 在边框动画中途连续 `false → true → false`（交错 `Tick`）：每次从当前 `m_displayedBorder` 平滑过渡，终点精确等于最新 `GetTargetBorderColor()`；并行选中态背景 / 对勾动画进度不受干扰 |
| **T49-8** | `CheckBoxTests.cpp` | 持焦 Radio 同 T49-7，叠加选中圆点动画并行：边框收敛到最新目标、圆点进度不受干扰 |
| **T49-9** | `WidgetTests.cpp` | 在真窗口（`WindowProbe` region 判据）与无窗口两种环境下测 `SetShowFocusRect`：同值设置不脏 region、不启动动画；真变设置脏 region 且 `NeedsLayout()` 保持 `false`；`HasFocus()` / 选中态不变 |
| **T49-10** | `WidgetTests.cpp` | 持焦 `Button` 与 `TextBox` 双向切换 `SetShowFocusRect`：`false → true` 时焦点 alpha 从 0 过渡到 1 且反复切换无旧目标回写；D49-5a 下额外断言 `true → false` 中间帧仍发射半透明 `DrawFocusRect`（D49-5b 下断言首帧无焦点框且无活动动画） |

### 负对照验证清单（实施阶段逐条红→绿留证）
- **N49-1**：临时注释 `MultiplyCommandAlpha` 的 `DrawImageCommand` 分支 → `T49-2` 必红（受 `rectAlpha ∈ (0.001, 0.999)` 前置断言保护，无假绿窗口）。
- **N49-2**：临时在 `HitTestWindow` 减去 `slideOffset` → `T49-5` 必红（受 `lround(slideOffsetY) <= -2` 与不泵消息约束保护）。
- **N49-3**：临时清空 `CheckBox/Radio::OnShowFocusRectChanged` → `T49-7 / T49-8` 必红。
- **N49-4a（源图不可变）**：临时在真实后端（GDI / GL）写回调用方 `Image::pixels` → `T49-3 / T49-4` 必红。
- **N49-4b（缓存不烘焙调制）**：临时把调制烘入 GL 缓存纹理 → `T49-4` 必红。
- **N49-5**：临时把 GL `DrawImage` 改为 `Shade(color)`（直送 straight RGBA）→ `T49-4` 必红。

---

## §7 进入详细设计前的拍板清单

> ✅ **已拍板（2026-11-29）**：用户确认全按推荐案执行（D49-1A / D49-2A / D49-3 / D49-4 / D49-5a / 跨仓 R49-1 / 立项账本）。

1. **D49-1**：按本稿 **A（完整 `Color`，先 Clamp 再乘 `a`）**，还是收窄为 **B（`float opacity` 标量）**？
2. **D49-2**：确认采纳 **A（视觉-only 滑移 + 稳定几何交互）**。
3. **D49-3 / D49-4**：确认采纳 Template Method + 移除 `noexcept` + CheckBox/Radio 重定目标。
4. **D49-5**：确认 **D49-5a（Button/TextBox 同批闭环 + 清理绘制侧冗余门控，四类控件统一双向 150ms 平滑过渡；跨仓两处构造期调用零行为变化）**，还是改选 **D49-5b（瞬隐 + 直接 Cancel 置 0）** 或延期？
5. **跨仓 R49-1（P0）**：确认同步交付 `ECDI_fake_harness/gui/src/PaintProbe.h/.cpp` 三参逐参透传 + harness 重建与 `--cull-probe`（`TotalCommands` / `ImageCommands` / 每帧命令数与耗时）验证（沿 Phase 33 R9 先例）；若本期暂不动跨仓，须显式登记为已知破坏面与延期项。
6. **立项账本**：确认拍板后随详细设计一并登记 `docs/dev/README.md` 阶段表（以及视需要更新 `roadmap-deferred.md`）。

---

## §8 修订记录

- **v1.3（2026-11-29）**：吸收三轮审核（v1.2）R3-1..3 并登记 §7 用户全按推荐案拍板：① **R3-1（P2）**：`T49-3 ②` 快照后前置断言 dest 区内 `A == 0 && (B, G, R) != (0x2B, 0x2F, 0x38)` 像素数 `> 0`；② **R3-2（P3）**：§2.3.3 明确为「非早退路径末尾的 `FixupSentinelFrosted`」；③ **R3-3（P3）**：§2.3.1 将像素快照断言口径收窄至「不触碰缓冲 / 不触发修扫」。同步顶栏审核稿版本至 v1.2、设计文档数记账 `232 → 233`（含后续详设）。
- **v1.2（2026-11-29）**：吸收二轮初设审核（v1.1）全部意见（P0 / P1 清零）：① **R2-1（P1）**：§2.3.1 将 C49-11 从「不变量等价推导」改口径为「本 Phase 直接定义的语义：`aByte == 0` 不触碰缓冲、不建 DIB、不触发修扫」，记录 `DrawRect(a<1)` 在 `Acrylic` 下写出 `(0,0,0,0)` 的真实反例；`T49-3 ②` 由 `Degraded` 改为 `Acrylic`（`0x00382F2B`），并改用 `DebugBackBufferBits()` 整块快照对比调用前后逐字节一致（含 `DrawRect(a=0.0015f)` 构造的前序 `(0,0,0,0)` 像素，误触发修扫必红）；② **R2-2（P2）**：将不存在的 `--draw-probe` 修正为 `--cull-probe`（`TotalCommands` / `ImageCommands` / 每帧命令数与耗时）；③ **R2-3（P2）**：`T49-6` 补齐 Normal 与 Modal 探针落点均在主树可命中控件上，且断言返回值精确等于该主树控件指针，消除 Modal 静默判空；④ **R2-4..6（P3）**：`T49-2` 补「每个 `dest` 恰 1 条记录」自检、顶栏审核稿版本升至 v1.1、§2.3.3 混合系数改写为 `1 - (srcA / 255) · (SCA / 255)`。同步需求稿 C49-11 / §8.7 口径至 v1.3。
- **v1.1（2026-11-29）**：吸收初设审核全部意见：① **P0-1**：将跨仓 `ECDI_fake_harness/gui/src/PaintProbe.h/.cpp` 纳入 §1.2、§2.5、§5、§7 为 P0 跨仓交付项（R49-1）；② **P1-1**：T49-2 补 `rectAlpha ∈ (0.001, 0.999)` 前置断言、`recorder` 缓冲区清空与按 `dest` 区分、以及 `ShowAndSettle` 后置夹具次序，T49-5 补「不泵消息」硬约束；③ **P1-2**：修正 §2.3.1 的 C49-11 等价论证（改为衬底哨兵 + 前序修扫两条框架不变量，删掉矛盾的「避免误扫」），并在 T49-3 增衬底态零 alpha 子用例；④ **P2-1..5**：修正 `RenderingBackend.h:66` 先例表述、补「ABI 不兼容」声明、将 N49-4 拆为 N49-4a（T49-3/4）与 N49-4b（T49-4）、收紧 T49-5 判据为 `lround(slideOffsetY) <= -2` 并对齐 75ms → `-2`、补用例增量 `+10 → 663` / `docs/usage.md` / 落地锚点续订与立项账本；⑤ **P3-1..5**：修正 `Window.cpp:1177-1300`、`AlphaBlend` 精确表述、单列 5 处头文件签名同步点、补齐 D49-5a 两档行为变化与跨仓两处构造期背书，并补齐文件 UTF-8 BOM。
- **v1.0（2026-11-29）**：初稿落盘。基于需求稿 v1.2 完成接口清单、DrawImage 双后端调制与先 Clamp 数学闭环（含 GDI 临时 DIB 快/慢路径与零 alpha 早退等价论证）、16+ 处调用点精算、浮层稳定命中契约与夹具构造、Widget Template Method + 四控件焦点视觉重定目标方案，以及 T49-1..10 与 N49-1..5 测试矩阵。
