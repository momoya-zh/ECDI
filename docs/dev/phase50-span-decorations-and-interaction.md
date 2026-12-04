# Phase 50 · `SpanStyle` 文本装饰与行内 span 交互命中（REQ-25）

> 状态：**✅ 已实施并验证（2026-12-04）**。
> 来源：`ECDI_fake_harness` 能力需求账本 **REQ-25**（`SpanStyle` 文本装饰 `strikethrough` / `underline` 与行内 span 悬停光标切换、点击命中回调）。
> 规模锚点：用例 **664 → 670（+6）** · 公共头 **102**（不变）· 文档 **233 → 234（+1）**。

---

## 1. 背景与需求边界

消费者在 Markdown 转录场景下需要两项行内能力：

1. **文本装饰**：`~~删除线~~` 需要在文本 run 上绘制贯穿线；`[超链接](url)` 需要下划线装饰。
2. **行内 span 交互**：`[超链接](url)` 需要在悬停时切换手形光标（`CursorShape::Hand`），并在点击时触发带标识符（`id` / 码点区间）的回调，同时保持 `TextBox` 只读转录文本的**整块选中与复制一体性**（不在应用层拆分成多控件）。

约束：
- 保持 `Font` 结构体不变，不扰动 HFONT 缓存、FreeType face 解析、`LineBoxGuardActive()` 与既有 `DrawTextCommand` 黄金快照。
- 未开启装饰或纯样式 span（`id` 为空）的既有路径保持零回归。

---

## 2. 公共 API 与契约变更

### 2.1 `ECDI/include/ECDI/Widget/TextSpan.h`

- `SpanStyle` 末尾追加三个字段（保持 MSVC C7560 声明序）：
  - `std::optional<bool> strikethrough = std::nullopt;`
  - `std::optional<bool> underline = std::nullopt;`
  - `std::optional<CursorShape> cursor = std::nullopt;`
- `TextSpan` 末尾追加：
  - `std::string id{};`（非空时参与点击命中回调；空串表示纯样式 span，不触发点击也不消费事件）。
- 新增命中结果结构体 `SpanHit`：
  - `{ std::size_t cpIndex = 0; std::size_t startCp = 0; std::size_t cpCount = 0; std::string id{}; }`。

### 2.2 `ECDI/include/ECDI/Widget/Widget.h` 与 `ECDI/src/Window/Window.cpp`

- `Widget` 新增虚方法 `GetCursorAt(int localX, int localY) const noexcept`，默认转发至 `GetCursor()`。
- `Window::OnQueryCursor(int x, int y)` 将窗口 DIP 坐标转换为命中控件局部坐标（`x - lround(abs.x)`，`y - lround(abs.y)`）后调用 `hit->GetCursorAt(...)`。

### 2.3 `ECDI/include/ECDI/Widget/TextWidget.h` 与 `TextWidget.cpp`

- `RunSlice` 新增 `bool strikethrough = false;` 与 `bool underline = false;`；`BuildRunsForRange` 从 `SpanStyle` 透传。
- 新增 `EmitRunDecorations(...)` 静态辅助，在 `DrawTextContent`（折行与单行两分支）及 `TextBox::OnPaint` 的 `EmitRunTexts(...)` 之后调用。
- `EnsureSingleLineRuns` 补齐 `m_prefRunsFont` 缓存维，避免仅变更字体时命中陈旧单行 runs 缓存；`SetStyledText` 刷新 `m_hasCursorSpans` 剪枝标记。
- 新增公共交互接口：
  - `HitTestCodepoint(Point localPos) const`（virtual，严格判定行框与字形 advance 盒；空白/越界返回 `std::nullopt`）。
  - `HitTestSpan(Point localPos) const`（复用虚方法 `HitTestCodepoint` 与二分查找 `FindSpanAtCodepoint`）。
  - `GetCursorAt(int localX, int localY) const noexcept override`（`!m_hasCursorSpans || !SpansActiveForLayout()` 快路径零开销）。
  - `SetOnSpanClick(SpanClickCallback)` + protected `OnSpanClick(const SpanHit&)` / `RaiseSpanClick(const SpanHit&)`（D4 分离模式；调用前拷贝 `std::function` 防重入失效）。
  - `OnMouseButtonDown` / `OnMouseButtonUp`：左键非双击命中非空 `id` span 时跟踪按下并在抬起命中同一 span 时触发点击；若 `m_onSpanClick` 已注册，按下与匹配抬起均调用 `event.SetHandled()`（`OnMouseButtonUp` 在回调前先消费匹配 Up，防止回调清空自身后向祖先泄漏孤立 Up）。

### 2.4 `ECDI/include/ECDI/Widget/TextBox.h` 与 `TextBox.cpp`

- `TextBox::OnPaint` 在 `EmitRunTexts` 之后调用 `EmitRunDecorations`，保持 `Background → Selection → Text → Decorations → IME/Caret` 绘制层级。
- `TextBox::HitTestCodepoint` 与 `OnPaint` 几何严格同源：扣除可见滚动条区域、遵守内边距与文本裁剪矩形、计入 `GetTextTopInset()` / `m_scrollOffsetY` / `m_scrollOffsetX` 与 `LineDrawRange`，并在 `EchoMode::Password` / IME 组合态下随 `SpansActiveForLayout()` 自动关闭 span 覆盖。
- `TextBox::GetCursorAt` 在拖选进行中（`m_mouseDown == true`）保持返回 `CursorShape::IBeam`。
- `TextBox::OnMouseButtonDown` / `OnMouseButtonUp` 保留原有光标定位、双击选词与拖选逻辑；仅当左键抬起时 `!HasSelection()` 且位移未超过 `4.0f` DIP 拖拽阈值，且仍命中同一交互 span 时才触发 `SetOnSpanClick`。

---

## 3. 关键设计决策

1. **装饰线走 `DrawRect` 而非 `DrawLine` 或 `Font`**：
   - `GDIBackend::DrawRect`（`ToPixelRect`）与 `GLRenderer::DrawRect`（`TexturedQuad`）均采用 `floor` 量化，无 `DrawLine` 的圆帽外探，也不增加 FreeType 图集纹理分配。
   - 线厚与位置（DIP）：
     - `thickness = max(1.0f, floor(run.font.size / 14.0f + 0.5f))`
     - `baselineY = runY + runAscent`（与 `EmitRunTexts` 混排基线对齐同源）
     - 删除线：`strikeY = floor(baselineY - runAscent * 0.34f)`
     - 下划线：`rawUnderlineY = floor(baselineY + max(1.0f, floor(run.font.size * 0.1f + 0.5f)))`，并钳制在 `[lineY, lineY + lineHeight - thickness]` 内，避免溢出裁剪框。
2. **零回归红线**：
   - `strikethrough` 与 `underline` 均未开启（`nullopt` 或 `false`）时，`EmitRunDecorations` 不发射任何 `DrawRectCommand`。
   - 纯样式 span（`id.empty()`）不触发点击回调，也不消费鼠标事件。

---

## 4. 验收测试（`664 → 670`，+6 用例）

| 用例名 | 挂载文件 | 覆盖范围 |
|---|---|---|
| `TextWidget.SpanDecorationsAlignAndWrap`（`T50-1`） | `ECDI/src/Tests/WidgetTests.cpp` | 单行混排、`DrawText` 先于装饰 `DrawRect`、软折行跨行对齐、混字号线厚 |
| `TextWidget.SpanDecorationsNegativeControl`（`T50-2`） | `ECDI/src/Tests/WidgetTests.cpp` | 未开启或显式 `false` 零 `DrawRectCommand`、仅变更装饰位刷新单行缓存 |
| `TextWidget.SpanHitTestCursorAndClick`（`T50-3`） | `ECDI/src/Tests/WidgetTests.cpp` | 单行/折行 CJK 命中、`GetCursorAt` / `Window::OnQueryCursor`、点击触发与拖出取消、回调重入安全 |
| `TextBox.SpanDecorationsMixedAndWrap`（`T50-4`） | `ECDI/src/Tests/TextBoxTests.cpp` | `Background < Selection < Text < Decoration` 层级序、软折行跨行、`Password` 门控 |
| `TextBox.SpanInteractionPreservesSelection`（`T50-5`） | `ECDI/src/Tests/TextBoxTests.cpp` | `Hand`/`IBeam` 切换、点击链接 vs 拖选/双击保留选区、滚动偏移、`Password` 抑制 |
| `GLBackend.SpanDecorationsDualBackendParityAndNegControl`（`T50-6`） | `ECDI/src/Tests/GLBackendTests.cpp` | GL 与 GDI 双后端真实光栅像素读回：连续删除线/下划线与未装饰对照区逐像素一致 |

构建与测试结果（2026-12-03 验证）：
- **MinGW（`cmake-build-debug-mingw`）**：`ecdi_tests` 编译 0 错误 0 警告；运行 `666 passed, 4 failed, 670 total`（新增 6 项全绿；4 项失败为沙盒环境既有的 `DesktopLayer.*` ×3 与 `ChildProcess.TerminateTimeout`）。
- **Clang（`cmake-build-debug-clang`）**：`ecdi_tests` 编译 0 错误 0 警告；运行 `666 passed, 4 failed, 670 total`（新增 6 项全绿）。

---

## 5. 修订记录

- **v1.0（2026-12-04）**：初版落盘并随 Phase 50 提交入库。
