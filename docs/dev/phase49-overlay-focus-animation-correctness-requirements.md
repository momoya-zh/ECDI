# Phase 49 · 浮层过渡与焦点视觉运行时一致性 · 需求稿

> 状态：**v1.3（2026-11-29）：随初设二轮审核（v1.1 R2-1）同步 C49-11 与 §8.7 口径（零 alpha 早退改为直接定义的语义，不宣称与 `SCA=0 + 修扫` 逐位等价）。D49-1..5 仍为建议案，待用户拍板**。
> 修订触发 = 初设二轮审核 R2-1 口径同步（避免需求稿与初设稿在 C49-11 上表述分裂）。
> 上游 = `24fb1ff feat(ui): add animated interaction states and smooth scrolling` 引入的浮层显隐 / 控件状态过渡，以及 2026-11-26 对当前实现的直接代码勘察。
> ★ **源码行号**已对 HEAD `f80cbb8` 亲核（2026-11-27）。基线：测试注册数 **653**（本轮未重跑）、公共头 **102**、设计文档 **229 → 230**（含本稿；本稿当前未跟踪）。

**红线（五条，任一破了本 Phase 即失败）**

1. **默认路径零行为变化**：既有两参 `DrawImage(dest, image)`、`OverlayOptions::animate == false`、浮层动画完成后的稳定态，以及默认 `ShowFocusRect() == true` 的既有行为全部保持；既有 **653** 条用例零回归。
2. **图片调制不污染源数据与缓存身份**：`Image` 永远保持 32bpp premultiplied BGRA；不得改写调用方图像、不得把某次浮层透明度烘进缓存纹理，也不得让相同源图的不同调制结果互相串用。
3. **透明度作用域严格限于当前浮层条目**：只处理该条目 `Paint` 新产生的命令；主内容树、窗口清屏 / 雾面衬底以及其它浮层条目不得被连带调制。
4. **视觉动画不改变逻辑生命周期**：浮层滑移不修改 Widget 布局几何；关闭动画开始后立即失去输入资格，Tooltip 始终穿透；`SetShowFocusRect` 只改变视觉，不改变 `HasFocus`、Tab 导航、选中态或布局。
5. **不做通用合成系统**：不引入离屏图层、通用 opacity stack、新的动画管理器或第二套渲染命令流；公共头数量维持 **102**，只允许为既有契约补必要字段 / 参数与受保护变更钩子。

---

## §1 输入与问题陈述

### 1.1 输入

本轮收口的三个主问题均来自当前代码，而不是凭观感推测：

1. 浮层淡出 / 淡入会缩放多种图元颜色的 alpha，但图片命令没有可缩放的透明度字段，导致同一张浮层里的图片与其它内容不同步。
2. 锚点浮层的滑移量只进入绘制偏移，命中仍读取稳定几何；需要明确这究竟是缺陷，还是应正式冻结为「视觉-only 滑移、稳定位置可交互」的契约。
3. `CheckBox` / `Radio` 的焦点边框目标色同时读取 `HasFocus()` 与 `ShowFocusRect()`，但运行时切换后者没有重新驱动颜色过渡，显示色可能停留在旧目标。

勘察时另发现同根边界：`Button` / `TextBox` 在「已聚焦且焦点视觉关闭」后再打开开关，`m_displayedFocusAlpha` 也可能一直为 0。该项是否并入本 Phase 见 **D49-5**，不默认扩大实施授权。

### 1.2 事实矩阵（源码对 HEAD `f80cbb8` 亲核，2026-11-27）

| # | 事实 | 证据（文件:行） |
|---|---|---|
| **K49-1** | `MultiplyCommandAlpha` 仅处理 Rect / Text / Line / Arc / RoundedRect / FocusRect 六类命令，没有 `DrawImageCommand` 分支 | `ECDI/src/Window/Window.cpp:47-58` |
| **K49-2** | `PaintOverlayTree` 在浮层 `Paint` 前记录 `cmdStart`，之后仅倍乘 `[cmdStart, m_commands.size())` 内的命令；这个区间隔离原则可直接复用 | `ECDI/src/Window/Window.cpp:1351-1379` |
| **K49-3** | `DrawImageCommand` 只有 `dest` 与 `image`；`PaintContext::DrawImage` 和 `RenderingBackend::DrawImage` 也只有这两个参数 | `ECDI/include/ECDI/Render/RenderCommand.h:69-76` · `PaintContext.h:69-71` · `RenderingBackend.h:121-124` |
| **K49-4** | `Renderer` 只缩放 `dest` 并原样转发 `image`；三个后端签名均需随任何契约扩展同步更新 | `ECDI/src/Render/Renderer.cpp:103-108` · `GDIBackend.h:53` · `GLRenderer.h:75` · `RecordingBackend.h:116` |
| **K49-5** | GDI 当前固定 `SourceConstantAlpha = 255`；GL 当前固定 `glColor4f(1,1,1,1)`，两条链都没有额外的图片调制输入 | `ECDI/src/Render/GDIBackend.cpp:1329-1339` · `GLRenderer.cpp:699-707` |
| **K49-6** | `Image` 契约是 premultiplied BGRA；`Color` 分量语义为 `[0,1]`，构造不 Clamp，越界由后端消费时 Clamp | `ECDI/include/ECDI/Core/Image.h:9-21` · `Color.h:8-19` |
| **K49-7** | GL 图片缓存键由图像尺寸与源像素哈希构成，纹理保存的是源图；调制应发生在每次绘制，不应改写缓存键或缓存纹理 | `ECDI/src/Render/GLRenderer.cpp:656-697` |
| **K49-8** | 滑移动画写入 `OverlayEntry::slideOffsetX/Y`；绘制时将其 `lround` 后作为 `Paint(ctx, dx, dy)` 偏移 | `ECDI/src/Window/Window.cpp:1177-1205` · `:1370-1374` |
| **K49-9** | `HitTestWindow` 不读滑移量，只按 `child->GetX/Y()` 换算；Normal / Modal 会跳过 closing 浮层，Tooltip 整层跳过命中 | `ECDI/src/Window/Window.cpp:568-627` |
| **K49-10** | `HideOverlay` 在关闭动画前即设置 `closing = true`；`HasActiveOverlay` 同帧返回 false，最终卸载延迟到动画完成 | `ECDI/src/Window/Window.cpp:1214-1290` · `:1400-1423` |
| **K49-11** | `SetShowFocusRect` 当前只是内联赋值：无同值守卫、无 `Invalidate`、无变更通知 | `ECDI/include/ECDI/Widget/Widget.h:362-372` |
| **K49-12** | CheckBox / Radio 的目标边框均依赖 `HasFocus() && ShowFocusRect()`，但只有焦点与主题 / 样式变化会刷新 `m_displayedBorder` | `ECDI/src/Widget/CheckBox.cpp:86-103` · `Radio.cpp:106-122` |
| **K49-13** | Button / TextBox 获焦时也按 `ShowFocusRect()` 决定目标 alpha；绘制虽再次门控，但运行时从 false 改 true 不会自行把既有 alpha 0 推到 1 | `ECDI/src/Widget/Button.cpp:227-256` · `:330-338` · `TextBox.cpp:260-303` · `:1564-1572` |
| **K49-14** | 既有 `Widget.ShowFocusRectToggle` 只断言布尔读写；CheckBox / Radio 过渡用例覆盖聚焦 / 选中，不覆盖运行时切换视觉开关 | `ECDI/src/Tests/WidgetTests.cpp:234-253` · `CheckBoxTests.cpp:275-397` |
| **K49-15** | 现有测试夹具可复用：`AnimationManager::Tick` 可确定性推进；GDI 有真实 `GetPixel` 读回先例；GL 有 `HiddenGLWindow + CaptureBackbufferRGBA` | `ECDI/src/Tests/OverlayTests.cpp:801-846` · `RendererTests.cpp:214-276` · `GLBackendTests.cpp:391-425` |
| **K49-16** | `WindowProbe` 注入了 `RecordingBackend`，但当前没有保留非拥有指针；若要在整窗浮层测试中直接断言后端图片调用，需要补一个测试侧观测缝，不能放宽产品类 private | `ECDI/src/Tests/WindowProbe.h:49-66` |
| **K49-17** | ★ **GL 两条路径的混合函数不同，`Color` 语义因此相反**：实心原语走 `RestoreDefaultBlendFunc` 的 `glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)`，`Shade` 把 straight RGBA 直送 `glColor4f`；而 `DrawImage` 切到 `glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)`（源为 premultiplied）⇒ **同一个 `Color` 传给 DrawImage 必须按 premultiplied 解释**，直送 straight 值会得到「RGB 不衰减、alpha 减半」的加法发光 | `ECDI/src/Render/GLRenderer.cpp:240-252` · `:700-701` · `:941-944` |
| **K49-18** | Win32 `AlphaBlend` 的 `BLENDFUNCTION` **没有 RGB tint 参数**，只有 `SourceConstantAlpha` ⇒ GDI 的 RGB 调制只能落在**临时 DIB 的 CPU 逐像素循环**上；`rgb == (1,1,1)` 时可保留 `memcpy + SCA` 快路径 | `ECDI/src/Render/GDIBackend.cpp:1317-1339` |
| **K49-19** | `AnimationManager::Start`（内部堆分配 `unique_ptr<Animation>`）与 `Widget::Invalidate` **均非 `noexcept`**；现有 `SetShowFocusRect` 却标了 `noexcept`，一旦钩子链启动动画即构成 `std::terminate` 隐患 | `ECDI/include/ECDI/Animation/AnimationManager.h:58` · `ECDI/src/Widget/Widget.cpp:696` · `Widget.h:369` |
| **K49-20** | Button / TextBox 绘制侧对焦点框有 `&& ShowFocusRect()` **硬门控**：即使 alpha 仍在过渡中，开关一关首帧即整块消失 ⇒ 「启动 150ms 淡出 + 首帧已不可见」的空跑动画 | `ECDI/src/Widget/Button.cpp:331` · `TextBox.cpp:1566` |

### 1.3 靶子现象与定性

| 编号 | 现象 | 证据链 | 当前定性 |
|---|---|---|---|
| **R49-A** | 浮层含图片时，其它图元随 `entry.opacity` 淡出，图片仍以原始 alpha 绘制 | K49-1..5 · K49-17 · K49-18 | **代码路径已确认的一致性问题**；本 Phase 必须收口 |
| **R49-B** | 滑入 / 滑出时，视觉矩形与命中矩形相差最多 6 DIP；若不做契约选择，消费者无法判断哪个位置应可点 | K49-8..10 | **语义未冻结**；优先以契约 + 回归测试收口，不预设必须改命中代码 |
| **R49-C** | 持焦 CheckBox / Radio 运行时切换 `ShowFocusRect`，目标色已变但显示色仍可能停在旧值 | K49-11 · K49-12 · K49-20 | **代码路径已确认的状态一致性问题**；本 Phase 必须收口 |
| **R49-D** | 持焦 Button / TextBox 在 alpha 已为 0 时重新打开视觉开关，可能仍无焦点视觉 | K49-13 · K49-20 | **同根伴生边界**；是否并入由 D49-5 拍板 |

### 1.4 消费者证据矩阵

| 消费者 | 当前用法 | 本 Phase 之后必须得到的保证 |
|---|---|---|
| **带图标菜单 / 图片按钮 / 图文 Tooltip** | 浮层默认 `animate = true`，同一控件树同时产生图片与矢量 / 文本命令 | 整棵浮层的图片与其它图元使用同一个进入 / 退出透明度进度 |
| **锚点下拉、气泡、右键菜单** | 显示后立即可交互，显隐时有 6 DIP 轻量滑移 | 输入生命周期与视觉参数解耦；打开、关闭、Tooltip 三类命中规则稳定且可测试 |
| **运行时可配置的表单** | 持焦期间允许切换焦点视觉开关 | CheckBox / Radio 不会残留旧边框色；开关不改变真实焦点和选中状态 |
| **既有无动画 / 无图片消费者** | 两参 `DrawImage` 或 `animate = false` | 默认 White 调制与原路径等价，既有测试与像素结果不变 |

---

## §2 方案选型

### 2.1 R49-A：图片透明度与调制

| 方案 | 内容 | 判定 |
|---|---|---|
| **A · 为 DrawImage 增加 Color 调制（建议）** | `DrawImageCommand` 末尾追加默认 `Color::White()` 的 `color`；沿 PaintContext → Command → Renderer → Backend 传递，Window 只倍乘当前浮层图片命令的 `color.a` | ✅ 与既有图元命令形态一致；默认 White 可保持原行为；同时保留双后端统一的调制语义 |
| **B · 只增加 opacity 标量** | 同样贯穿各层，但只支持整体 alpha | ⚠️ 改动面并不显著更小，却形成与现有 `Color` 原语不同的专用字段；可作为评审替代案 |
| **C · Window 每帧修改 Image 像素** | 在浮层绘制后逐像素倍乘图片 BGRA | ❌ 引入逐帧拷贝 / 像素成本，破坏源值语义，并会改变 GL 缓存哈希；明确否决 |
| **D · 后端设置全局透明度状态** | 在浮层前后设置 / 恢复后端状态 | ❌ 给纯数据命令流引入隐式作用域，易跨命令 / 跨浮层泄漏；明确否决 |

### 2.2 R49-B：滑移期间的命中语义

| 方案 | 内容 | 判定 |
|---|---|---|
| **A · 视觉-only 滑移（建议）** | 动画只改变绘制偏移；打开期间稳定几何立即可交互，关闭开始立即不可交互 | ✅ 与当前逻辑生命周期一致，避免「看得见的稳定位置点不到」；主要是冻结契约并补测试 |
| **B · 命中逐帧跟随视觉位置** | HitTest 同步减去 `slideOffsetX/Y` | ❌ 指针与目标在 150ms 内持续相对运动，且还要同步 cursor、hover、Light Dismiss 与捕获边界；本 Phase 不扩大 |

### 2.3 R49-C：焦点视觉开关变更通知

| 方案 | 内容 | 判定 |
|---|---|---|
| **A · 基类受保护钩子 + 控件重定目标（建议）** | setter 同值 no-op；真变时更新值、调用受保护虚钩子并请求重绘；CheckBox / Radio 从当前显示色重新过渡到最新目标色 | ✅ 不复制 setter，不打断既有 150ms 过渡语义；公共可调用 API 不新增 |
| **B · 各控件隐藏基类 setter** | CheckBox / Radio 各写同名 setter | ❌ 经 `Widget&` 调用时行为分裂，且产生重复状态写入 |
| **C · Paint 时直接覆盖显示色** | 每帧比较目标色并立即赋值 | ❌ 会扼杀焦点过渡或反复重启动画，也无法可靠取消旧 token |

---

## §3 待拍板的核心决策（均为建议案）

### D49-1 · DrawImage 调制契约（建议采纳 §2.1-A）

**语义基线（v1.1 纠正；依据 K49-6 / K49-17）**：`Color` 是**非预乘（straight）RGBA**（`Color.h`，构造不 Clamp），`Image` 是 **premultiplied BGRA**（`Image.h`）。⇒ DrawImage 新增的 `color` 参数与其余六类命令同义 = **straight RGBA**；但它在 GL 的 `DrawImage` 路径下必须换算成 premultiplied 后再送 `glColor4f`，因为该路径混合函数是 `(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)`，与实心原语的 `(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)` **相反**。

- `DrawImageCommand` **结构体末尾**追加 `Color color = Color::White()`，避免破坏既有聚合初始化顺序；既有两参调用等价于 White。
- **唯一合法调制公式**：设源像素 premultiplied 值为 `(R_p, G_p, B_p, A_s)`、color 为 straight `(r, g, b, a)`，则
  **`(R_out, G_out, B_out, A_out) = (R_p·r·a, G_p·g·a, B_p·b·a, A_s·a)`**
  —— RGB 三通道分别乘 `r·a` / `g·a` / `b·a`，alpha 乘 `a`。当 `color = (1,1,1,a)` 时四通道同乘 `a`，预乘不变量严格保持（C49-3）。
- ⛔ **v1.0 此处写错，现已作废**：原文「源 BGRA 与 color 的对应分量相乘」会得出 `(R_p·r, G_p·g, B_p·b, A_s·a)`——`r=g=b=1` 时 RGB 不衰减而 alpha 减半，**直接违反 C49-3**，且与同段下一句「四通道施加相同 alpha 倍率」自相矛盾。也**不需要**「反预乘 → 乘 alpha → 再预乘」的迂回实现：上式已是闭合解。
- **GL 落地**：**先将 `r, g, b, a` 逐分量 Clamp 到 `[0, 1]`** 得到 `(cr, cg, cb, ca)`，再传 `glColor4f(cr * ca, cg * ca, cb * ca, ca)`。★ **不得**直接复用 `Shade(color)`——`Shade` 直送 straight 值，只在 `GL_SRC_ALPHA` 路径下正确；DrawImage 路径直送会得到「RGB 不衰减 + alpha 减半」的加法发光。★ **也不得**依赖 `glColor4f` 的乘后 Clamp 替代乘前 Clamp：例如 `color = (2, 1, 1, 0.5)` 乘后再 Clamp 会得到 `(1.0, 0.5, 0.5, 0.5)`（`R > A` 违反 C49-3），`(-1, 1, 1, -0.5)` 会负负得正成红光。RGB tint 在 GL 侧零 CPU 成本。
- **GDI 落地**：同样先逐分量 Clamp 到 `[0, 1]`；`ca` 量化为 `0` 时早退（C49-11）；`rgb` 量化全为 `255` 时保留既有 `memcpy + SourceConstantAlpha = caByte` 快路径（**浮层淡出的主路径，零额外像素循环**）；`rgb` 任一通道 `< 255` 时必须在**临时 DIB** 上做 CPU 逐像素乘法后再 `AlphaBlend`，且只写临时缓冲、绝不触碰 `image.pixels`。
- `BLENDFUNCTION` 无 RGB tint 参数（K49-18）⇒ GDI 的 RGB 支持**必然带条件成本**。必须如实记账，不得宣称「双后端零成本对称」。
- 缓存纹理保存未调制源图；调制是单次 draw 的输入。相同源图以不同 color 绘制时允许复用同一纹理，但输出不得串色。
- GDI 与 GL 都必须消费完整 color，而非只让其中一链支持 alpha；越界分量按既有 `Color` 契约在**后端消费前**逐分量 Clamp 到 `[0, 1]`，确保双后端对任意越界输入结果一致且严格满足预乘不变量。
- 这是既有公共签名的兼容扩展，不是零改动：所有后端 override 与测试记录结构必须同步，需求评审不得把它误记为「只改 Window.cpp」。
- **接口形状**：`RenderingBackend::DrawImage` 追加第三参但**不放默认实参**（纯虚接口上的默认实参按声明处静态绑定，是本仓库明确规避的坑——`RenderingBackend.h:66` 有同款注释）；默认值只放在 `PaintContext::DrawImage` 上。

### D49-2 · 浮层逻辑与视觉状态表（建议采纳 §2.2-A）

| 状态 | 绘制 | 命中 / 逻辑活动性 |
|---|---|---|
| 打开动画中 | opacity 与 slideOffset 随进度变化 | **稳定几何立即可交互**；即使首帧 opacity 为 0，也不另设输入延迟 |
| 打开完成 / `animate=false` | opacity = 1，slideOffset = 0 | 稳定几何可交互 |
| 关闭动画中 | 继续淡出 / 滑出直至卸载 | **立即不可交互**，`HasActiveOverlay=false`；模态不再阻断主树 |
| Tooltip 任意视觉阶段 | 照常参与浮层绘制 | 永远穿透，不截留输入 |

- 滑移不得写回 `Widget::SetPosition`，不得使布局脏，也不得改变锚点定位的稳定真值。
- 本 Phase 不追求「指针视觉位置与命中位置重合」，而是明确选择「目标不移动、输入不等动画」。

### D49-3 · `SetShowFocusRect` 通用 setter 契约（建议；v1.1 改 Template Method）

**v1.1 修订理由**：v1.0 用「override 必须调用基类钩子」这条**人肉约束**保证重绘，子类漏调即失守。改为把不变步骤固定在基类 setter 里，使「保证一次重绘」成为**结构性不变量**。

- 基类 setter 固定顺序（全部写在 `Widget.h` 内联体内）：
  `if (m_showFocusRect == show) return; m_showFocusRect = show; OnShowFocusRectChanged(); Invalidate();`
- 同值设置：严格 no-op —— 不请求重绘、不启动 / 取消动画、不调用钩子。
- 真变设置：更新 `m_showFocusRect` → 调受保护虚钩子 `OnShowFocusRectChanged()` → **由基类保证**一次 `Invalidate`；不新增布局脏。
- 基类默认钩子 = **空函数体**；具体控件 override 只负责「把正在显示的焦点视觉重新导向最新目标」，**不再承担重绘义务**（重绘已由基类结构性保证，子类漏调也不会丢帧）。
- `HasFocus()` 与 `CanFocus()` 不因开关改变；TextBox 文本内缩、Caret、Selection、IME 坐标也不随之改变。
- **移除 `noexcept`（v1.1 定案，不再留到初设）**：`Widget::Invalidate`（`Widget.cpp:696`）与 `AnimationManager::Start`（`AnimationManager.h:58`，内部堆分配）均非 `noexcept`，钩子一旦启动动画，保留 `noexcept` 就是 `std::terminate` 隐患。移除是**源码兼容放宽**（调用方无需改动），不是破坏性变更。

### D49-4 · CheckBox / Radio 重定目标（必须收口）

- 开关真变后，以**当前** `m_displayedBorder` 为起点，向新的 `GetTargetBorderColor()` 过渡；快速反复切换不得从旧动画的起点跳变。
- 若新目标已等于显示色，复用既有 `AnimateBorderTo` 的取消逻辑清掉旧 token，避免旧回调继续写回过期目标。
- 只重定边框 token；CheckBox 的背景 / 对勾与 Radio 的圆点动画不得被重建或改变目标。
- 无 Window 时沿用既有即时到位语义；有 Window 时沿用 150ms EaseOut，不为开关另造时长。

### D49-5 · Button / TextBox 是否同批纳入（待拍板，**强烈建议纳入**；v1.1 补绘制侧分析）

- **建议纳入**：复用 D49-3 的同一钩子，将目标设为 `HasFocus() && ShowFocusRect() ? 1.0f : 0.0f`，并复用各自 `AnimateFocusTo`。
- 理由：若不处理，基类只补 `Invalidate` 能解决「关闭后立即隐藏」，却不能解决「在 alpha 已为 0 时重新打开」；同一公共 setter 会在四类控件上呈现半截语义。
- ⚠ **v1.1 补的关键漏点（K49-20）**：Button / TextBox 的 `OnPaint` 对焦点框有 `&& ShowFocusRect()` **硬门控**（`Button.cpp:331`、`TextBox.cpp:1566`）。若只按上面那句接上钩子，`true → false` 会启动一个 150ms 淡出动画（每帧 `Invalidate`），但**首帧焦点框就因门控整块消失** ⇒ 「画面瞬闪没 + 后台空跑 150ms 无效重绘」，且与 CheckBox / Radio 的双向 150ms 平滑过渡**语义不一致**。故 D49-5 必须二选一并明确记账：
  - **D49-5a（推荐）· 去掉绘制侧冗余门控**：焦点框唯一视觉真相改为 `m_displayedFocusAlpha > 0.001f`（目标值已由 `OnFocusGained` / `OnFocusLost` / 变更钩子完整驱动），四类控件统一为双向 150ms 平滑过渡。★ 默认路径（`ShowFocusRect() == true`）下该门控恒真，**移除它是逐位等价**；非默认路径的行为变化 = `SetShowFocusRect(false)` 由「瞬隐」变为「150ms 淡出」，须在初设中显式登记并补回归。
  - **D49-5b（最小变更）· 保留瞬隐**：则 `true → false` **不得**启 150ms 动画，应直接 `Cancel` 旧 token 并置 `m_displayedFocusAlpha = 0.0f`；代价是四类控件切换语义不一致（CheckBox/Radio 淡变、Button/TextBox 瞬变）。
- 若评审要求最小批次，可只保留 CheckBox / Radio，但必须把 Button / TextBox 的「重新打开不恢复」登记为明确延期项，不得在文档中宣称四类控件都已闭环。

---

## §4 边界与不变量

- **C49-1（White 恒等）**：默认两参 `DrawImage` 的命令颜色为 White；Renderer 仍只缩放 `dest`，源 `Image` 字节内容原样转发。
- **C49-2（区间隔离）**：浮层透明度只修改 `[cmdStart, 当前命令数)` 内图片命令的 `color.a`；主树图片与同帧其它浮层图片不受影响。
- **C49-3（预乘合法）**：任意合法 color 调制后仍满足预乘关系，且调用方 `Image::pixels` 不发生任何写入。
- **C49-4（缓存正交）**：同一源图先以 alpha 0.5、再以 alpha 1.0 绘制，两次结果各自正确；纹理缓存命中不得把第一次的调制带到第二次。
- **C49-5（输入生命周期）**：打开动画期间稳定位置可命中；closing 浮层从同帧起不可命中；Tooltip 穿透与模态兜底规则不变。
- **C49-6（几何稳定）**：整个滑移过程中，浮层 Widget 的 `GetX/GetY/GetWidth/GetHeight` 与布局脏状态不因动画偏移改变。
- **C49-7（开关纯视觉）**：`SetShowFocusRect` 不改变焦点、选中状态、键盘导航与文本编辑几何；同值设置不产生任何可观测副作用。
- **C49-8（动画重入）**：焦点边框 / alpha 动画进行中反复切换开关，每次从当前显示值向最新目标收敛，不出现旧目标回写。
- **C49-9（默认回归）**：`animate=false` 与 `opacity=1` 不引入额外像素变换；默认 White 路径与既有双后端输出等价。
- **C49-10（叠乘非覆盖）**：`MultiplyCommandAlpha` 对 DrawImage 的 `color.a` 必须是 `*=`（与其余六类命令同型）；源命令自带 `color.a < 1` 时浮层透明度**叠乘**其上，不得整体赋值。
- **C49-11（GDI 零 alpha 早退语义）**：Clamp 量化后 `aByte == 0` 时 GDI 直接 return，**不建临时 DIB、不触碰背景缓冲、也不触发 `FixupSentinelFrosted` 扫描**（本 Phase 直接定义的语义：避免在 `Acrylic` 衬底态下误抬前序 `DrawRect(a<1)` 写出的 `(0,0,0,0)` 像素；由 `T49-3` 的 `Acrylic` 快照子用例直接钉死）。

---

## §5 明确不做

1. 不引入通用 Widget opacity、离屏纹理合成、浮层截图或跨命令状态栈。
2. 不让命中、hover、cursor、捕获区域逐帧跟随 6 DIP 滑移；这些行为统一由 D49-2 的稳定几何契约覆盖。
3. 不调整动画时长、easing、锚点翻转、Light Dismiss、Focus Trap 与延迟析构机制。
4. 不处理 disabled / invisible 控件的焦点归属、焦点守卫或强制失焦；那是另一条焦点生命周期议题。
5. 不借新增 color 实现图片灰度化、着色主题或色域转换等**消费者特性**。调制原语本身是完整 `Color`（D49-1 选型 A），但**产品侧唯一消费者是浮层 alpha，RGB 恒为 1**；非 White 的 RGB 只由测试直接驱动，用以钉住双后端语义不分叉。⇒ 不得把本条读成「只实现 alpha 标量」，也不得据此宣称 RGB 通道无成本（GDI 侧有条件 CPU 成本，见 D49-1 / K49-18）。
6. 不顺手处理 #82、#90 或其它 roadmap 项；#90 的账本订正属于独立文档维护，不混入本 Phase 产品改动。

---

## §6 预计变更面（仅供评审，不构成实施授权）

| 家族 | 预计文件 | 说明 |
|---|---|---|
| 图片命令与转发 | `RenderCommand.h`、`PaintContext.h/.cpp`、`RenderingBackend.h`、`Renderer.cpp` | 追加调制字段并贯通；既有调用保持 White 默认值 |
| 后端与测试替身 | `GDIBackend.h/.cpp`、`GLRenderer.h/.cpp`、`RecordingBackend.h/.cpp` | 双后端消费 color（GL 走 `glColor4f(r*a,g*a,b*a,a)`，GDI 保留 `rgb==1` 快路径）；RecordingBackend 记录完整调制参数 |
| 调用点改造（v1.1 精算） | 产品 **5 处** + 测试 **16 处** | 直接调后端两参 `DrawImage` 的 **12 处**必须补第三参；经 `PaintContext::DrawImage` 的 **4 处**可保留默认值（默认实参只放 `PaintContext`） |
| 浮层 | `Window.cpp` | 让 `MultiplyCommandAlpha` 覆盖 DrawImage；若采纳 D49-2-A，命中产品码可保持不变 |
| 焦点视觉 | `Widget.h`、`CheckBox.h/.cpp`、`Radio.h/.cpp` | 同值守卫、受保护钩子、重绘与边框重定目标 |
| 可选同根扩项 | `Button.h/.cpp`、`TextBox.h/.cpp` | 仅 D49-5 采纳时纳入 |
| 测试 | `RendererTests.cpp`、`OverlayTests.cpp`、`CheckBoxTests.cpp`、`GLBackendTests.cpp`，必要时 `WindowProbe.h` | 命令、像素、命中与动画重入；测试观测缝不得变成产品公共 API |

> **调用点明细（v1.1 精算，HEAD `f80cbb8` 亲核）**：产品侧 5 处 = `Renderer.cpp:107` · `PaintContext.cpp:66` · `GLRenderer.cpp:639` · `GDIBackend.cpp:1275` · `RecordingBackend.cpp:40`。测试侧直接调后端 **12 处** = `GLBackendTests.cpp` 的 `:130` `:422` `:459` `:486` `:494` `:507` `:508` `:518` `:519` `:788` `:789`（×11）+ `RendererTests.cpp:260`（×1）；经 `PaintContext::DrawImage` 的 **4 处** = `RendererTests.cpp:167` `:200` · `IconDecodeTests.cpp:394` · `ImageDecodeTests.cpp:195`。★ 外部评审估「~10 处」偏少，以此 16 处为准。

---

## §7 验收测试蓝图（初步设计阶段细化）

| 用例 | 验证目标 | 必须具备的判别力 |
|---|---|---|
| **T49-1 · 默认兼容** | 两参 `PaintContext::DrawImage` → Command → Renderer → RecordingBackend 全链 | color 恒为 White；`dest` 缩放、源像素值语义与旧断言一致；源图未被修改 |
| **T49-2 · 浮层图片同步淡出** | 自定义浮层同时发射 DrawRect + DrawImage，动画推进到中间帧 | 两者 alpha 使用同一进度；仅当前浮层命令被改，主树图片不变；**必须覆盖「源命令本身已带 `color.a < 1` 时为叠乘（`*=`）而非覆盖（`=`）」**；删掉 DrawImage 分支时本测必须变红 |
| **T49-3 · GDI 像素等价与调制** | 复用真实 GDI 窗口 / `GetPixel` 夹具 | White 与旧公式一致；半透明图再乘 0.5 的合成结果符合预乘公式（容差沿既有 ±3）；非 White color 不得被静默忽略 |
| **T49-4 · GL 像素与缓存正交** | 复用 `HiddenGLWindow + CaptureBackbufferRGBA`，覆盖缓存命中与旁路 | White / 半 alpha / 非 White 结果正确；同源图不同 color 不串用；EndFrame 后读取仍按既有负对照失败 |
| **T49-5 · 打开滑移稳定命中** | 锚点浮层打开到中间帧，分别探测稳定区域与仅瞬时偏移覆盖区域 | 稳定区域命中浮层，瞬时-only 区域不命中；若改成命中跟随 slideOffset，本测必须变红。★ **夹具硬约束**：必须是**带 `anchorWidget` 的 Normal 层**浮层（`Modal` 或无锚点时 `ComputeOverlaySlideOffset` 直接返回 `(0,0)`，见 `Window.cpp:36`），且必须在 `lround(slideOffset) != 0` 的中间帧探测，否则本测判空 |
| **T49-6 · 关闭即时失去输入** | HideOverlay 后、关闭动画完成前探测原浮层及主树 | 原浮层不再命中；Normal 可回落主树，Modal 不再兜底阻断；onClosed 仍等动画结束 |
| **T49-7 · CheckBox 开关重定目标** | 持焦并在边框动画中途 false → true → false | 每次从当前色过渡，最终精确等于最新目标；背景 / 对勾 token 不受影响 |
| **T49-8 · Radio 开关重定目标** | 同 T49-7，附加圆点动画并行 | 边框收敛到最新目标，圆点进度不受干扰；仅基类重绘而不 override 时本测必须变红 |
| **T49-9 · setter 通用边界** | 同值设置、真变设置、无 Window 设置 | 同值无 Invalidate / 无动画；真变请求重绘且无布局脏；焦点与选中态不变 |
| **T49-10 · 可选 Button / TextBox** | 持焦时关闭与重新打开焦点视觉的双向切换 | D49-5 采纳后，`false → true` 两者 alpha 能从 0 过渡到 1 且反复切换无旧目标回写；若选 **D49-5a**，须额外断言 `true → false` 中间帧仍发射半透明 `DrawFocusRect`（证明绘制侧硬门控已移除）；若选 **D49-5b**，则断言 `true → false` 首帧即无焦点框且动画计数归零（无后台空跑） |
| **全量回归** | MinGW Debug 过程自检，MSVC / Clang / ClangCL / MinGW 最终验收 | 既有 **653** 条零回归；报告必须注明断言启用状态与当时显示缩放 |

### 负对照要求

- **N49-1**：故意移除 `MultiplyCommandAlpha` 的 DrawImage 分支，T49-2 必须红。
- **N49-2**：故意让 HitTest 加上滑移量，T49-5 必须红；恢复后全绿，证明测试确实区分两种契约。
- **N49-3**：故意让 CheckBox / Radio 只调用基类重绘、不重定边框目标，T49-7 / T49-8 必须红。
- **N49-4**：故意把调制烘入源图或缓存纹理，T49-1 / T49-4 至少一项必须红。
- **N49-5（v1.1 新增，专守 P0 那个坑）**：故意让 GL 的 `DrawImage` 改用 `Shade(color)`——即 `glColor4f(r,g,b,a)` 直送 straight 值——而非正确的 `glColor4f(r*a, g*a, b*a, a)`，T49-4 必须红。这是本 Phase 判别力最强的一条：它直接区分「预乘路径上传 straight」与「预乘路径上传 premultiplied」两种实现。

---

## §8 进入初步设计前的闸门

1. 拍板 D49-1：完整 `Color` 调制（**v1.1 公式已纠正**），还是收窄为 opacity 标量。
2. 拍板 D49-2：是否正式采用「视觉-only 滑移、稳定位置交互」。
3. 拍板 D49-3 / D49-4 的同值 no-op、Template Method 与 150ms 重定目标语义。
4. 拍板 D49-5：Button / TextBox 同批闭环，还是显式延期；若闭环，须在 **D49-5a（去绘制侧冗余门控，推荐）/ D49-5b（保留瞬隐 + 直接 Cancel 置 0）** 中选定，并把非默认路径的行为变化显式登记。
5. 初设必须列出所有 DrawImage 后端 override、聚合初始化与测试替身改动点；不得再把本项估成单文件修复。**v1.1 已精算：产品 5 处 + 测试 16 处调用点**（见 §6 注）。
6. **（v1.1 已定案，不再是待办）移除 `SetShowFocusRect` 的 `noexcept`** —— 依据 K49-19：`Widget::Invalidate` 与 `AnimationManager::Start` 均非 `noexcept`、后者堆分配动画记录；移除是源码兼容放宽。初设只需确认没有调用方依赖该异常契约（例如某 `noexcept` 函数内调用它）。
7. 初设必须为 GDI 的 RGB 调制写明临时 DIB 改造点与 `rgb == (1,1,1)` 快路径判据，并明确 C49-11「`aByte == 0` 早退不触碰缓冲、不建 DIB、不触发 `FixupSentinelFrosted` 扫描」的语义定义及 `Acrylic` 快照验证口径。

---

## §9 修订记录

- **v1.3（2026-11-29）**：随初设二轮审核（v1.1 R2-1）同步 C49-11 与 §8.7 口径：删去「与 `SCA=0 + 修扫` 逐位像素等价」的推导表述（`DrawRect(a<1)` 在 `Acrylic` 下可写出 `(0,0,0,0)` 构成反例），改为直接定义「`aByte == 0` 不触碰缓冲、不建 DIB、不触发修扫」并由 `Acrylic` 缓冲快照钉死。
- **v1.2（2026-11-29）**：吸收二轮评审。① 纠正 D49-1 中 GL 越界 Clamp 口径：明确**先逐分量 Clamp 到 `[0,1]` 再算 `cr*ca` / `cg*ca` / `cb*ca`**，不得依赖 `glColor4f` 乘后 Clamp（防 `(2,1,1,0.5)` 破预乘、`(-1,1,1,-0.5)` 负负得正）；GDI 同口径先 Clamp 再判早退与快路径。② 补齐 T49-10 对 D49-5a（中间帧平滑淡出）与 D49-5b（首帧瞬隐 + 无空跑动画）的判别力。③ 修正 §8.7 排版空格。
- **v1.1（2026-11-27）**：回应外部评审（有条件通过）。**P0 已修**：D49-1 的预乘调制公式自相矛盾——v1.0「源 BGRA 与 color 对应分量相乘」会破坏预乘不变量，且与同段「四通道同乘 alpha」互相矛盾；已按源码（K49-17：GL 两条路径混合函数相反、`Color` straight vs `Image` premultiplied）纠正为唯一闭合解 `(R_p·r·a, G_p·g·a, B_p·b·a, A_s·a)`，并钉死 GL 必须 `glColor4f(r*a,g*a,b*a,a)`、**不得**复用 `Shade`。**P1 已补**：① D49-5 补 Button/TextBox 绘制侧 `&& ShowFocusRect()` 硬门控分析（K49-20），给出 D49-5a/5b 二选一；② 消解 D49-1 选型 A 与 §5.5 的张力，并如实登记 GDI RGB 调制的条件 CPU 成本与 16 处调用点精算。**P2 已纳**：D49-3 改 Template Method（重绘成为结构性不变量）、`noexcept` 直接定案移除（K49-19）、补 GDI 零 alpha 早退（C49-11）、T49-2 补叠乘判据 / T49-5 补夹具硬约束。新增事实行 K49-17..20。
- **v1.0（2026-11-27）**：初版落盘。完成 HEAD `f80cbb8` 的 K49-1..16 源码勘察；登记 R49-A/B/C 三项主问题与 R49-D 同根边界；给出图片 Color 调制、视觉-only 滑移、焦点视觉变更钩子的建议案，以及双后端像素、稳定命中、动画重入和负对照验收蓝图。
