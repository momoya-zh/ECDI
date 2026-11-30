# Phase 49 · 浮层过渡与焦点视觉运行时一致性 · 详细设计

> 状态：**v1.1（2026-11-30）：吸收详设审核 R4-1..8（P0/P1/P2 清零），放行进入 Batch 1 → Batch 4 实施**。
> 上游 = [phase49-overlay-focus-animation-correctness-requirements.md](phase49-overlay-focus-animation-correctness-requirements.md)（v1.3）+ [phase49-overlay-focus-animation-correctness-preliminary-design.md](phase49-overlay-focus-animation-correctness-preliminary-design.md)（v1.3）· 审核 = [phase49-overlay-focus-animation-correctness-design-review.md](phase49-overlay-focus-animation-correctness-design-review.md)（v1.3）。
> ★ 基线：HEAD `f80cbb8`；用例 **653 → 664（+11：`T49-1..10`，其中 `T49-3` 按 R4-2 拆为 `T49-3a` / `T49-3b`）**、公共头 **102**（不变）、设计文档 **232 → 233**（含本稿）。

---

## §1 逐文件实施规格

### 1.1 `ECDI/include/ECDI/Render/RenderCommand.h`（`:72-76`）

在 `DrawImageCommand` 结构体**末尾**追加 `color` 字段：

```cpp
struct DrawImageCommand
{
	Rect dest;                    ///< 目标矩形（整个源图像映射到此矩形，尺寸不同则拉伸）
	Image image;                  ///< 像素数据值拷贝（32bpp premultiplied BGRA）
	Color color = Color::White(); ///< 非预乘（straight）RGBA 调制色；White 为恒等值
};
```

- **顺序与兼容性**：追加在末尾保留既有两字段聚合初始化（`RendererTests.cpp:112`、`:588`）零改动编译通过；`DrawImageCommand` 尺寸由 56B 增至 72B（`RenderCommand` 最大分支为 `DrawTextCommand` = 104B，故 variant 总尺寸维持 `112 → 112B` 不变）；因 `DrawImageCommand` 分支布局变化（叠加 `RenderingBackend::DrawImage` 纯虚签名与 `Widget` 新增虚函数），仍属 **ABI 不兼容**变更，本仓静态库与外部消费工程（`ECDI_fake_harness`）须整体重编。

---

### 1.2 `ECDI/include/ECDI/Render/PaintContext.h`（`:71`）& `ECDI/src/Render/PaintContext.cpp`（`:66-71`）

1. **`PaintContext.h:69-71`**：
   ```cpp
   /// @brief 绘制图像（Phase 8：Image 值拷贝进命令；Phase 49：可选 straight RGBA 调制色，默认 White）
   /// @param dest  目标矩形（整图映射到 dest，尺寸不同则拉伸）
   /// @param image 像素数据（32bpp premultiplied BGRA）
   /// @param color 调制色（straight RGBA；默认 Color::White() 与原路径等价）
   void DrawImage(const Rect& dest, const Image& image,
                  const Color& color = Color::White());
   ```

2. **`PaintContext.cpp:66-71`**：
   ```cpp
   void PaintContext::DrawImage(const Rect& dest, const Image& image, const Color& color){

   	// Image 值拷贝进命令：命令持有独立副本，调用方随后修改/释放不影响绘制；
   	// color 原样入命令（不在构造侧 Clamp），越界分量由后端消费前 Clamp（Color.h 契约）
   	m_commands.emplace_back(DrawImageCommand{ dest, image, color });

   }
   ```

---

### 1.3 `ECDI/include/ECDI/Render/RenderingBackend.h`（`:124`）& `ECDI/src/Render/Renderer.cpp`（`:103-108`）

1. **`RenderingBackend.h:121-124`**：纯虚接口追加第三参，**不放默认实参**（① 沿 `:66` 的「单一默认值来源」原则——默认 `Color::White()` 只归 `PaintContext::DrawImage` 承载；② 规避 C++ 虚函数默认实参按声明处静态绑定的陷阱）：
   ```cpp
   /// @brief 绘制图像（Phase 8，详细设计 §8.3；Phase 49 追加 straight RGBA 调制色）
   /// @param dest  目标矩形（整图映射到 dest，尺寸不同则拉伸——值语义，仅读取）
   /// @param image 像素数据（32bpp premultiplied BGRA；空图像不绘制）
   /// @param color straight RGBA 调制色（消费前须逐分量 Clamp 到 [0,1] 并作用于预乘像素）
   virtual void DrawImage(const Rect& dest, const Image& image,
                          const Color& color) = 0;
   ```

2. **`Renderer.cpp:103-108`**：
   ```cpp
   void Renderer::ExecuteCommand(const DrawImageCommand& cmd, float scale)
   {
   	// 展开转发：Image 值语义，仅读取；★ 只折 dest——源图像 payload 与 color 一律不随 DPI 缩放
   	m_backend.DrawImage(ScaleRect(cmd.dest, scale), cmd.image, cmd.color);
   }
   ```

---

### 1.4 `ECDI/src/Render/GDIBackend.h`（`:53`）& `ECDI/src/Render/GDIBackend.cpp`（`:1275-1357`）

1. **`GDIBackend.h:53`**：
   ```cpp
   void DrawImage(const Rect& dest, const Image& image, const Color& color) override; ///< Phase 8 §8.3 + Phase 49：DIB + 调制 + AlphaBlend
   ```

2. **`GDIBackend.cpp:1275-1357`**：完整实现规约如下：
   ```cpp
   void GDIBackend::DrawImage(const Rect& dest, const Image& image, const Color& color)
   {
   	if (!BackendContract::ImageIsDrawable(image))
   	{
   		return;
   	}

   	// Phase 49（D49-1A）：先逐分量 Clamp 到 [0,1] 再量化，严禁乘后 Clamp
   	const auto ToByte = [](float v) -> BYTE
   	{
   		const float clamped = std::clamp(v, 0.0f, 1.0f);
   		return static_cast<BYTE>(clamped * 255.0f + 0.5f);
   	};
   	const BYTE aByte = ToByte(color.a);
   	// C49-11 语义定义：aByte == 0 时不建临时 DIB、不触碰背景缓冲、也不触发尾部修扫
   	if (aByte == 0)
   	{
   		return;
   	}
   	const BYTE rByte = ToByte(color.r);
   	const BYTE gByte = ToByte(color.g);
   	const BYTE bByte = ToByte(color.b);

   	const int width = image.width;
   	const int height = image.height;

   	// 32bpp 顶向下 DIB：biHeight 取负 → DIB row 0 = 图像顶行
   	BITMAPINFO bmi{};
   	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
   	bmi.bmiHeader.biWidth = width;
   	bmi.bmiHeader.biHeight = -height;
   	bmi.bmiHeader.biPlanes = 1;
   	bmi.bmiHeader.biBitCount = 32;
   	bmi.bmiHeader.biCompression = BI_RGB;

   	HDC dibDC = CreateCompatibleDC(m_memoryDC);
   	if (!dibDC)
   	{
   		return;
   	}
   	void* dibBits = nullptr;
   	HBITMAP dibBitmap = CreateDIBSection(dibDC, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
   	if (!dibBitmap || !dibBits)
   	{
   		if (dibBitmap) DeleteObject(dibBitmap);
   		DeleteDC(dibDC);
   		return;
   	}

   	const int dibStride = width * 4;
   	BYTE* dst = static_cast<BYTE*>(dibBits);
   	const bool isRgbIdentity = (rByte == 255 && gByte == 255 && bByte == 255);
   	if (isRgbIdentity)
   	{
   		// 快路径（默认 White 与浮层纯 alpha 淡入/淡出）：维持逐行 memcpy，零额外像素循环
   		for (int row = 0; row < height; ++row)
   		{
   			memcpy(dst + static_cast<size_t>(row) * dibStride,
   			       image.pixels.data() + static_cast<size_t>(row) * image.stride,
   			       static_cast<size_t>(dibStride));
   		}
   	}
   	else
   	{
   		// RGB 调制路径：仅写临时 DIB（绝不触碰 image.pixels），A 通道原样保留，保预乘合法性
   		const auto ScaleChannel = [](BYTE src, BYTE factor) -> BYTE
   		{
   			return static_cast<BYTE>((static_cast<unsigned>(src) * factor + 127u) / 255u);
   		};
   		for (int row = 0; row < height; ++row)
   		{
   			const BYTE* srcRow = image.pixels.data() + static_cast<size_t>(row) * image.stride;
   			BYTE* dstRow = dst + static_cast<size_t>(row) * dibStride;
   			for (int x = 0; x < width; ++x)
   			{
   				dstRow[x * 4 + 0] = ScaleChannel(srcRow[x * 4 + 0], bByte);
   				dstRow[x * 4 + 1] = ScaleChannel(srcRow[x * 4 + 1], gByte);
   				dstRow[x * 4 + 2] = ScaleChannel(srcRow[x * 4 + 2], rByte);
   				dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
   			}
   		}
   	}

   	HBITMAP oldBitmap = static_cast<HBITMAP>(SelectObject(dibDC, dibBitmap));

   	// AlphaBlend（msimg32）：源 RGB 按 SCA/255 缩放，目标项混合系数为 1 - (srcA / 255) · (SCA / 255)
   	BLENDFUNCTION blend{};
   	blend.BlendOp = AC_SRC_OVER;
   	blend.SourceConstantAlpha = aByte;
   	blend.AlphaFormat = AC_SRC_ALPHA;
   	const PixelBox box = ToPixelBox(dest);
   	AlphaBlend(m_memoryDC,
   	           static_cast<int>(box.left), static_cast<int>(box.top),
   	           box.width, box.height,
   	           dibDC, 0, 0, width, height, blend);

   	SelectObject(dibDC, oldBitmap);
   	DeleteObject(dibBitmap);
   	DeleteDC(dibDC);

   	// 非早退路径末尾的 FixupSentinelFrosted（m_backdropActual != BackdropMode::None）保持不变
   	if (m_backdropActual != BackdropMode::None)
   	{
   		RECT destRect{};
   		destRect.left = box.left;
   		destRect.top = box.top;
   		destRect.right = box.left + box.width;
   		destRect.bottom = box.top + box.height;
   		FixupSentinelFrosted(destRect);
   	}
   }
   ```

---

### 1.5 `ECDI/src/Render/GLRenderer.h`（`:75`）& `ECDI/src/Render/GLRenderer.cpp`（`:639-716`）

1. **`GLRenderer.h:75`**：
   ```cpp
   void DrawImage(const Rect& dest, const Image& image, const Color& color) override;
   ```

2. **`GLRenderer.cpp:639-716`**：
   - 在 `!m_ready || !BackendContract::ImageIsDrawable(image)` 守卫之后、`m_boundTexture = 0;`（`:654`）与缓存查询之前插入先 Clamp 与零 alpha 早退：
     ```cpp
     const float cr = std::clamp(color.r, 0.0f, 1.0f);
     const float cg = std::clamp(color.g, 0.0f, 1.0f);
     const float cb = std::clamp(color.b, 0.0f, 1.0f);
     const float ca = std::clamp(color.a, 0.0f, 1.0f);
     if (ca <= 0.0f)
     {
     	return;   // 早退在纹理绑定与缓存统计之前，零 GL 状态 / 缓存计数污染
     }
     ```
   - `ImageCacheKey{ image.width, image.height, hLo, hHi }`、LRU 淘汰与大图像旁路**完全不变**（缓存纹理永远保存未调制源图，满足 C49-4）。
   - `:700-701` 保持 `glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);`，将固定 `glColor4f(1.0f, 1.0f, 1.0f, 1.0f);` 替换为：
     ```cpp
     // ★ 预乘混合路径必须传 premultiplied 调制色 (cr*ca, cg*ca, cb*ca, ca)；严禁复用 Shade(color)
     glColor4f(cr * ca, cg * ca, cb * ca, ca);
     ```

---

### 1.6 `ECDI/src/Render/RecordingBackend.h`（`:68-72, :116`）& `RecordingBackend.cpp`（`:40-44`）

1. **`RecordingBackend.h:68-72` & `:116`**：
   ```cpp
   struct ImageDraw
   {
   	Rect dest;                    ///< 目标矩形（拉伸语义）
   	Image image;                  ///< 值拷贝（命令持有独立副本——值语义测试用）
   	Color color = Color::White(); ///< 调制色（原样记录——不 Clamp、不预乘）
   };
   ```
   ```cpp
   void DrawImage(const Rect& dest, const Image& image, const Color& color) override; // Phase 8 + 49
   ```

2. **`RecordingBackend.cpp:40-44`**：
   ```cpp
   void RecordingBackend::DrawImage(const Rect& dest, const Image& image, const Color& color)
   {
   	// Image 值拷贝：imageCalls 持有独立副本；color 原样记录供命令流断言
   	imageCalls.emplace_back(ImageDraw{ dest, image, color });
   }
   ```

---

### 1.7 `ECDI/src/Window/Window.cpp`（`:47-59`）

1. **`MultiplyCommandAlpha`（`:47-59`）**：补入 `DrawImageCommand` 分支，沿用 `PaintOverlayTree` 既有 `[cmdStart, m_commands.size())` 区间循环（`:1372-1379`）：
   ```cpp
   void MultiplyCommandAlpha(RenderCommand& cmd, float alpha) noexcept{
   	std::visit([alpha](auto& c){
   		using T = std::decay_t<decltype(c)>;
   		if constexpr (std::is_same_v<T, DrawRectCommand>
   			|| std::is_same_v<T, DrawTextCommand>
   			|| std::is_same_v<T, DrawLineCommand>
   			|| std::is_same_v<T, DrawArcCommand>
   			|| std::is_same_v<T, DrawRoundedRectCommand>
   			|| std::is_same_v<T, DrawImageCommand>
   			|| std::is_same_v<T, DrawFocusRectCommand>){
   			c.color.a *= alpha;
   		}
   	}, cmd);
   }
   ```
2. **R49-B（D49-2A）产品代码零改动**：`HitTestWindow`（`:568-627`）、`ShowOverlay` / `HideOverlay`（`:1177-1300`）与 `PaintOverlayTree`（`:1351-1398`）均保持现状，由 `T49-5` / `T49-6` 冻结契约。

---

### 1.8 `ECDI/include/ECDI/Widget/Widget.h`（`:369` 及 `protected` 区）

1. **Template Method 与移除 `noexcept`**（`:369`）：
   ```cpp
   void SetShowFocusRect(bool show){
   	if (m_showFocusRect == show){
   		return;
   	}
   	m_showFocusRect = show;
   	OnShowFocusRectChanged();
   	Invalidate();
   }
   ```
   - `Widget::Invalidate()` 与 `AnimationManager::Start()` 均非 `noexcept`；全仓 `SetShowFocusRect` 调用点仅 `WidgetTests.cpp:241, 245, 251` 及跨仓构造期两处，无 `noexcept` 上下文或函数指针绑定，移除 `noexcept` 为源码兼容放宽。
2. **`protected` 区新增虚钩子**（紧邻 `:528` `ContainsPoint` 或 `OnPaint` 之前，`protected` 面 **+1**；vtable 布局变更属 ABI 不兼容）：
   ```cpp
   /// @brief ShowFocusRect 真变后的视觉重定目标钩子（Phase 49：基类默认空实现；重绘已由 SetShowFocusRect 结构性保证）
   virtual void OnShowFocusRectChanged() {}
   ```

---

### 1.9 四类控件重定目标：`CheckBox` / `Radio` / `Button` / `TextBox`（D49-4 + D49-5a）

1. **`CheckBox.h`（`:38` 旁）& `CheckBox.cpp`（`:94` 旁）**：
   - `protected` 区声明 `void OnShowFocusRectChanged() override;`
   - 定义：
     ```cpp
     void CheckBox::OnShowFocusRectChanged(){
     	AnimateBorderTo(GetTargetBorderColor());
     }
     ```
   - 复用 `AnimateBorderTo`：从当前 `m_displayedBorder` 以 150ms `EaseOut` 重启 `m_borderAnimToken`（若已达目标自动 `Cancel`）；不调用 `Invalidate()`（基类已保底），不动 `m_backgroundAnimToken` / `m_checkAnimToken`。

2. **`Radio.h`（`:45` 旁）& `Radio.cpp`（`:114` 旁）**：
   - `protected` 区声明 `void OnShowFocusRectChanged() override;`
   - 定义：
     ```cpp
     void Radio::OnShowFocusRectChanged(){
     	AnimateBorderTo(GetTargetBorderColor());
     }
     ```
   - 不动 `m_dotAnimToken`。

3. **`Button.h`（`:83` 旁）& `Button.cpp`（`:235` 旁、`:331`）**：
   - `protected` 区声明 `void OnShowFocusRectChanged() override;`
   - 定义：
     ```cpp
     void Button::OnShowFocusRectChanged(){
     	AnimateFocusTo((HasFocus() && ShowFocusRect()) ? 1.0f : 0.0f);
     }
     ```
   - 清理 `Button.cpp:331` 绘制侧冗余硬门控：
     ```cpp
     if (m_displayedFocusAlpha > 0.001f){
     ```

4. **`TextBox.h`（`:195` 旁）& `TextBox.cpp`（`:281` 旁、`:1566`）**：
   - `protected` 区声明 `void OnShowFocusRectChanged() override;`
   - 定义：
     ```cpp
     void TextBox::OnShowFocusRectChanged(){
     	AnimateFocusTo((HasFocus() && ShowFocusRect()) ? 1.0f : 0.0f);
     }
     ```
     （不触碰 `m_showCaret`、光标闪烁定时器、IME Caret 或文本内缩。）
   - 清理 `TextBox.cpp:1566` 绘制侧冗余硬门控：
     ```cpp
     if (m_displayedFocusAlpha > 0.001f){
     ```

- **D49-5a 行为变化与跨仓背书**：
  - 默认路径（`ShowFocusRect() == true`）逐位等价；
  - 跨仓 `ECDI_fake_harness` 仅有的两处 `SetShowFocusRect(false)`（`PromptBar.cpp:65`、`AppTranscript.cpp:2340`）均在构造期 / 挂树前无 Window 时调用，走即时到位分支，零行为变化；
  - 持焦期间运行时切换 `SetShowFocusRect(false)`：① 立即触发 `Invalidate()`（修复改前无 `Invalidate` 等到无关重绘才刷新的问题）；② 统一为 150ms 平滑淡出（消除后台空跑隐形动画）。

---

### 1.10 `ECDI/src/Tests/WindowProbe.h`（`:49-67`）& 既有测试调用点同步

1. **`WindowProbe.h:53-66`**：新增非拥有观测指针 `RecordingBackend* recorder = nullptr;`：
   ```cpp
   RecordingBackend* recorder = nullptr;   ///< 非拥有（所有权归 RenderServices/Window；T49-2 命令观测用）

   explicit WindowProbe(const char* title) {
   	auto recorderOwned = std::make_unique<RecordingBackend>();
   	recorder = recorderOwned.get();
   	RenderServices services{
   		std::move(recorderOwned),
   		std::make_unique<RecordingBackend>()
   	};
   	window = &app.Create(title, 400, 300, std::move(services));
   }
   ```

2. **既有直接调后端 `DrawImage` 的 12 处测试点同步补第三参 `Color::White()`**：
   - `ECDI/src/Tests/GLBackendTests.cpp`（11 处）：`:130`、`:422`、`:459`、`:486`、`:494`、`:507`、`:508`、`:518`、`:519`、`:788`、`:789`。
   - `ECDI/src/Tests/RendererTests.cpp`（1 处）：`:260`。
   - 其余 4 处经 `PaintContext::DrawImage`（`RendererTests.cpp:167, 200`、`IconDecodeTests.cpp:394`、`ImageDecodeTests.cpp:195`）、2 处聚合初始化（`RendererTests.cpp:112, 588`）及 1 处示例（`examples/VisualTest/main.cpp:92`）全部保持零改动。

3. **`ECDI/src/Tests/WidgetTests.cpp`（`:1-36`）补头文件**：该文件当前 include 列表无 `WindowProbe.h`，须补 `#include "WindowProbe.h"` 供 `T49-9` 使用（同目录先例：`OverlayTests.cpp:3`）。

---

### 1.11 跨仓 P0 交付项（R49-1）：`D:\Project\ECDI_fake_harness\gui\src\PaintProbe.h/.cpp`

- **`PaintProbe.h:38`**：
  ```cpp
  void DrawImage(const Rect& dest, const Image& image, const Color& color) override;
  ```
- **`PaintProbe.cpp:59-62`**：
  ```cpp
  void PaintProbe::DrawImage(const Rect& dest, const Image& image, const Color& color) {
      ++m_images;
      OnCommand();
      m_inner->DrawImage(dest, image, color); // ★ 逐参透传，不得传 Color::White()
  }
  ```
- **验收要求**：ECDI 静态库重编安装后，同步重编 `ECDI_fake_harness`，运行 `--cull-probe` 核对 `TotalCommands` / `ImageCommands` / 每帧命令数与耗时读数不回归。

---

### 1.12 文档同步与落地锚点续订

1. **`docs/usage.md`**：
   - `:152` 更新 `SetShowFocusRect(bool)` 说明：四类控件（Button / CheckBox / Radio / TextBox）均由目标动画驱动，运行时切换立即重绘并 150ms 平滑过渡（不再由绘制侧硬门控截断）。
   - `:553` 与 `:615` 补充 `DrawImage(dest, image, color = Color::White())` 的 straight RGBA 调制色参数说明。
2. **`docs/dev/README.md`（`:23-25` 及阶段表）& 根 `README.md`**：
   - 在阶段表正式立项并收口登记 Phase 49；
   - 收口时同步续订规模锚点：**测试 `664` 用例 · 公共头文件 `102` · `docs/` `233` 篇文档**（随实际新增文档数核定），确保 `doc_lint.py` L13 绿。

---

## §2 验收测试详细规约（`653 → 664`，+11 用例）

### 2.1 挂载位置与注册名（`RunAllTests.h/.cpp` 零改动）

| 编号 | 测试名 | 归属文件 & 注册函数 |
|---|---|---|
| **T49-1** | `Renderer.DrawImageModulationDefaultAndForward` | `RendererTests.cpp` → `RegisterRendererTests()` |
| **T49-2** | `Overlay.ImageFadeSyncAndIsolation` | `OverlayTests.cpp` → `RegisterOverlayTests()` |
| **T49-3a** | `Renderer.GDIBackendDrawImageModulation` | `RendererTests.cpp` → `RegisterRendererTests()` |
| **T49-3b** | `WindowBackdrop.DrawImageZeroAlphaSemantics` | `WindowBackdropTests.cpp` → `RegisterWindowBackdropTests()` |
| **T49-4** | `GLBackend.DrawImageModulationAndCacheOrthogonality` | `GLBackendTests.cpp` → `RegisterGLBackendTests()` |
| **T49-5** | `Overlay.SlideStableHitContract` | `OverlayTests.cpp` → `RegisterOverlayTests()` |
| **T49-6** | `Overlay.ClosingImmediateInputLoss` | `OverlayTests.cpp` → `RegisterOverlayTests()` |
| **T49-7** | `CheckBox.ShowFocusRectRetarget` | `CheckBoxTests.cpp` → `RegisterCheckBoxTests()` |
| **T49-8** | `Radio.ShowFocusRectRetarget` | `CheckBoxTests.cpp` → `RegisterCheckBoxTests()` |
| **T49-9** | `Widget.ShowFocusRectSetterContract` | `WidgetTests.cpp` → `RegisterWidgetTests()` |
| **T49-10** | `Widget.ButtonAndTextBoxFocusRectToggle` | `WidgetTests.cpp` → `RegisterWidgetTests()` |

### 2.2 各用例精确夹具与数值断言

- **T49-1（`Renderer.DrawImageModulationDefaultAndForward`）**：
  - 构造 `2×1` `Image` 与 `RecordingBackend`，经 `PaintContext` 先发两参 `DrawImage(Rect{10, 20, 30, 40}, img)`、再发三参 `DrawImage(Rect{50, 60, 10, 10}, img, Color{0.5f, 0.25f, 0.75f, 0.4f})`；修改调用方 `img.pixels[0]` 后经 `Renderer::Execute(cmds, 1.5f)` 提交。
  - 断言 `imageCalls.size() == 2`；`imageCalls[0].color == Color::White()` 且 `dest == Rect{15, 30, 45, 60}` 且 `image.pixels[0]` 为原值；`imageCalls[1].color == Color{0.5f, 0.25f, 0.75f, 0.4f}`。

- **T49-2（`Overlay.ImageFadeSyncAndIsolation`）**：
  - 使用 `WindowProbe probe("ECDI_T49_2")`，先 `probe.ShowAndSettle()`；**硬约束**：`ShowOverlay` 必须在 `ShowAndSettle` 之后。
  - 主树挂自定义绘制控件在 `destMain = Rect{10, 10, 20, 20}` 发两参 `DrawImage`；Normal 浮层（`animate = true`）挂自定义绘制控件在同帧发 `DrawRect(Rect{100, 50, 80, 40}, Color::White())` + `DrawImage(destOverlay1 = Rect{105, 55, 16, 16}, img)` + `DrawImage(destOverlay2 = Rect{125, 55, 16, 16}, img, Color{1.0f, 1.0f, 1.0f, 0.5f})`。
  - `ShowOverlay` 后立即 `anim.Tick(std::chrono::milliseconds(75))`（**`Tick` 与出帧之间不额外泵消息**），清缓冲 `probe.recorder->draws.clear(); probe.recorder->imageCalls.clear();` 后调用 `probe.PumpOneFrame()`。
  - 断言：① `destMain` / `destOverlay1` / `destOverlay2` 在 `imageCalls` 中**各自恰好有 1 条记录**（R2-4，防 `PumpOneFrame` 多出帧）；② 从浮层 `DrawRect` 提取实测 `rectAlpha`，**前置断言 `rectAlpha > 0.001f && rectAlpha < 0.999f`**；③ 断言 `overlay1.color.a` 等于 `rectAlpha`（`EXPECT_NEAR(..., 1e-4f)`）、`overlay2.color.a` 等于 `0.5f * rectAlpha`（叠乘 C49-10）、`main.color == Color::White()`（区间隔离 C49-2）。

- **T49-3a（`Renderer.GDIBackendDrawImageModulation`，`RendererTests.cpp`）**：
  - 复用 `RendererTests.cpp:214-280` 真 GDI 窗口 + `GetPixel` 夹具；每轮 `BeginFrame(Color::White())` → `DrawRect(Rect{0,0,200,200}, Color::Blue())`（底色 `(0,0,255)`）→ `DrawImage(Rect{50,50,100,100}, yellowImg, testColor)`（`yellowImg` 为 `32×32` premultiplied 50% 黄：`B=0, G=128, R=128, A=128`）→ `EndFrame()` → `GetPixel(dc, 100, 100)`，容差 ±3 断言：
    - `Color::White()` → `(128, 128, 127)`
    - `Color{1, 1, 1, 0.5f}` → `(64, 64, 191)`
    - `Color{1, 0, 0, 0.5f}` → `(64, 0, 191)`
    - `Color{2, 0, 0, 0.5f}` → `(64, 0, 191)`（验证先 Clamp）
    - `Color{-1, 0, 0, -0.5f}` → `(0, 0, 255)`（验证负数先 Clamp 归零，不负负得正）
    - `Color{1, 1, 1, 0}` → `(0, 0, 255)`
    - 结束后逐字节断言 `yellowImg.pixels == originalPixels`（承接 `N49-4a`）。

- **T49-3b（`WindowBackdrop.DrawImageZeroAlphaSemantics`，`WindowBackdropTests.cpp`）**：
  - 沿 `Test32AcrylicDrawRectSemantics`（`WindowBackdropTests.cpp:399-451`）现成夹具（`TestWindow` + `BitsView`）：设置 `backend.SetBackdropSurface(BackdropMode::Acrylic, 0x00382F2Bu)`；`BeginFrame(Color::White())` 后捕获 `const BYTE* bits = static_cast<const BYTE*>(backend.DebugBackBufferBits());`（须在 `BeginFrame` 后获取）；调用 `backend.DrawRect(Rect{10, 10, 40, 40}, Color{0, 0, 0, 0.0015f})` 构造真实前序 `(0,0,0,0)` 像素，拷贝整块 `beforeSnapshot`；**前置断言** dest `[10, 50)×[10, 50)` 内满足 `A == 0 && !(B == 0x2B && G == 0x2F && R == 0x38)` 的像素数 `> 0`（R3-1）；再调用 `backend.DrawImage(Rect{10, 10, 40, 40}, yellowImg, Color{1, 1, 1, 0})`；断言 `afterSnapshot == beforeSnapshot` 逐字节完全相等，最后 `EndFrame()`。

- **T49-4（`GLBackend.DrawImageModulationAndCacheOrthogonality`）**：
  - `HiddenGLWindow` + `GLRenderer`（`if (!renderer.IsReady())` 守卫同 `GLBackendTests.cpp:397-402`，验收报告必须注明是否实际执行了像素断言）。
  - 复用同款 `32×32` premultiplied 50% 黄 `yellowImg`，每帧清屏 `Color::Blue()`：
    - Frame 1（miss）：`Color{1, 1, 1, 0.5f}` → `(64, 64, 191)`（`N49-5` 必红点）；
    - Frame 2（hit）：`Color::White()` → `(128, 128, 127)`（`N49-4b` 必红点）；
    - Frame 3（hit）：`Color{1, 0, 0, 0.5f}` → `(64, 0, 191)`；
    - Frame 4（hit）：`Color{2, 0, 0, 0.5f}` → `(64, 0, 191)`；
    - Frame 5（负数/零 alpha 早退，不触缓存）：`Color{-1, 0, 0, -0.5f}` → `(0, 0, 255)`，断言 `ImageCacheMissCount() == 1`、`ImageCacheHitCount() == 3`；
    - Frame 6（旁路：`SetImageCacheLimitsForTests(0, 0)`）：`Color{1, 0, 0, 0.5f}` → `(64, 0, 191)`；
  - 校验 `yellowImg.pixels == originalPixels`（`N49-4a`），并保留 `EndFrame()` 后 `CaptureBackbufferRGBA` 返回 `false` 的既有负对照。

- **T49-5（`Overlay.SlideStableHitContract`）**：
  - 带 `anchorWidget`（位于 `(50, 50, 100, 30)`）的 `OverlayLayer::Normal` 浮层（`AnchorPlacement::Below`，`animate = true`，尺寸 `120×40`，稳定位置为 `y = 80`）。
  - `ShowOverlay` 后直接 `anim.Tick(std::chrono::milliseconds(75))`（**不泵消息**），立即探测 `HitTestWindow`（无需访问私有 `slideOffsetY`）：
    - 调用 `window.HitTestWindow(x + 60, y + 39)`（仅稳定区域覆盖条带）必须命中浮层内目标；
    - 调用 `window.HitTestWindow(x + 60, y - 1)`（仅瞬时滑移覆盖条带：瞬时矩形 `[y + dy, y + h + dy)` 对**任意** `dy ∈ [-6, -1]` 均包含 `y - 1`，而稳定矩形 `[y, y + h)` 恒不含 `y - 1`；在 `y = 80` 时 `y - 1 = 79` 落在锚点 `[50, 80)` 内）必须**不命中浮层且精确等于 `anchorRaw`**；
    - 全程断言浮层 `GetX/GetY/GetWidth/GetHeight` 与 `NeedsLayout() == false`。

- **T49-6（`Overlay.ClosingImmediateInputLoss`）**：
  - 在主树 `(100, 100, 80, 30)` 放置可命中控件 `Button* mainBtn`；先后叠加两组浮层（均位于 `(80, 80, 160, 80)` 完全覆盖 `mainBtn`，`animate = true`，各带 `onClosed` 回调），`Tick(200ms)` 进入稳态后分别做「关闭前对照 + 关闭中即时失活」验证：
    - **Normal 浮层**：浮层内含可命中子控件 `overlayBtn` 覆盖 `(140, 115)` → **关闭前** `HitTestWindow(140, 115) == overlayBtn`；调用 `HideOverlay` 后动画完成前 `HasActiveOverlay() == false`、`HitTestWindow(140, 115) == mainBtn`、`closed == false`；`Tick(200ms)` 后 `closed == true`。
    - **Modal 浮层**：使用纯 `Panel`（恒不命中，检验 `hasActiveModal` 全局兜底阻断）覆盖主树 → **关闭前** `HitTestWindow(140, 115) == nullptr`；调用 `HideOverlay` 后动画完成前 `HasActiveOverlay() == false`、`HitTestWindow(140, 115) == mainBtn`、`closed == false`；`Tick(200ms)` 后 `closed == true`。

- **T49-7（`CheckBox.ShowFocusRectRetarget`）& T49-8（`Radio.ShowFocusRectRetarget`）**：
  - 沿 `CheckBoxTests.cpp:275-360` 夹具，持焦并同步调用 `SetChecked(true)`，在动画中途交错切换：`Tick(50ms)` → `SetShowFocusRect(false)` → `Tick(50ms)` 记录中点边框色并 `SetShowFocusRect(true)` → `Tick(50ms)` 记录中点边框色并 `SetShowFocusRect(false)` → `Tick(200ms)`。
  - 断言每次切换都从当前显示边框色平滑向最新目标过渡（无跳变回旧起点），最终 `m_displayedBorder` 精确等于非聚焦边框色，且并行的 CheckBox 背景 / 对勾 alpha 或 Radio 圆点进度不受干扰收敛到 `1.0f`。

- **T49-9（`Widget.ShowFocusRectSetterContract`）**：
  - ① 无窗口：同值 `SetShowFocusRect(true)` 后再 `false` → `false`，`HasFocus()` / 选中态不变；
  - ② 真窗口（`WindowProbe` + `FindWindowW` + `ShowAndSettle()` + `ClearRegion()`）：对持焦控件调用同值 `SetShowFocusRect(true)` → 断言 `RegionDirty() == false`、`anim.HasActive() == false`；调用真变 `SetShowFocusRect(false)` → 断言 `RegionDirty() == true` 且 `NeedsLayout() == false`。

- **T49-10（`Widget.ButtonAndTextBoxFocusRectToggle`）**：
  - 分别对持焦 `Button` 与 `TextBox`（各配独立 `Window` 与 `paintCmds`）：
    - `SetShowFocusRect(false)` → `Tick(75ms)`：断言中间帧仍发射 `DrawFocusRectCommand` 且 `0 < cmd.color.a < border.a`（钉死 D49-5a 移除绘制侧硬门控）；`Tick(150ms)` 后不再发射 `DrawFocusRectCommand`；
    - `SetShowFocusRect(true)` → `Tick(75ms)`：重新发射半透明 `DrawFocusRectCommand`；`Tick(150ms)` 后恢复满 alpha；
    - 交错 `false → Tick(50ms) → true → Tick(200ms)` 无旧目标回写，且 `HasFocus()` 与 `TextBox` 文本起点 `pos.x` 全程不变。

### 2.3 负对照执行规程（逐条红→绿留证）

| 编号 | 临时破坏点 | 必红用例 | 恢复验证 |
|---|---|---|---|
| **N49-1** | 注释 `Window.cpp` `MultiplyCommandAlpha` 的 `DrawImageCommand` 分支 | `T49-2` | 恢复后 `T49-2` 转绿 |
| **N49-2** | `Window::HitTestWindow` 减去 `slideOffset` | `T49-5`（`y - 1` 探针 + 不泵消息约束） | 恢复后 `T49-5` 转绿 |
| **N49-3** | 清空 `CheckBox/Radio::OnShowFocusRectChanged` 函数体 | `T49-7 / T49-8` | 恢复后全绿 |
| **N49-4a** | 在真实后端（GDI / GL）写回调用方 `Image::pixels` | `T49-3a / T49-4` | 恢复后全绿 |
| **N49-4b** | 把首次绘制调制烘入 GL 缓存纹理 | `T49-4` | 恢复后 `T49-4` 转绿 |
| **N49-5** | GL `DrawImage` 改用 `Shade(color)`（直送 straight RGBA） | `T49-4` | 恢复后 `T49-4` 转绿 |

---

## §3 分批实施与回滚策略

| 批次 | 范围 | 独立验证点 | 回滚边界 |
|---|---|---|---|
| **Batch 1** | `RenderCommand` / `PaintContext` / `RenderingBackend` / `Renderer` / `GDIBackend` / `GLRenderer` / `RecordingBackend` / `Window::MultiplyCommandAlpha` + 12 处测试调用点 + `WindowProbe::recorder` + `T49-1..4`（含 `WindowBackdropTests.cpp` 的 `T49-3b`）+ `N49-1/4a/4b/5` | MinGW Debug 编过且 `T49-1..4` 与已有 `653` 用例全绿 | 仅渲染签名与 `MultiplyCommandAlpha` 一条分支 |
| **Batch 2** | `T49-5/6` + `N49-2`（浮层命中零产品改动）+ `Widget` / `CheckBox` / `Radio` / `Button` / `TextBox` + `WidgetTests.cpp` 补 `WindowProbe.h` + `T49-7..10` + `N49-3` | `T49-5..10` 与全量 `664` 用例绿 | 控件钩子与绘制门控互相独立，可单独回退 |
| **Batch 3** | 跨仓 P0：`ECDI_fake_harness/gui/src/PaintProbe.h/.cpp` 三参逐参透传 + 重建 + `--cull-probe` 校验 | harness 编译通过，`TotalCommands` / `ImageCommands` / 耗时不回归 | 独立于主仓的跨仓适配提交 |
| **Batch 4** | `docs/usage.md`、`docs/dev/README.md`、根 `README.md` 锚点续订、`doc_lint.py`、四编译器（MSVC / Clang / ClangCL / MinGW）全量终验 | `664/664` 四链全绿 + `doc_lint` 0 新增 defect | 文档与锚点更新 |

---

## §4 多编译器验收与交接标准

1. 过程自检可使用 MinGW Debug，最终交接必须给出 **MSVC / Clang / ClangCL / MinGW** 四编译器全量 `ecdi_tests` **664/664 passed** 实跑结果（注明断言启用状态与测试机显示 DPI 缩放）。
2. `T49-4` 必须报告 `GLRenderer::IsReady() == true` 且像素断言实际执行，不得因无头环境跳过而充当通过。
3. 跨仓 `ECDI_fake_harness` 必须完成静态库重编后的完整构建与 `--cull-probe` 读数比对。
4. `python tools/doc_lint.py --line-refs` 零新增 **defect**（含 L13 规模锚点与实测 `664 / 102 / 233` 一致）；style 项与基线逐条比对（跨仓 `ECDI_fake_harness` 路径在 `--line-refs` 下的既有 `STYLE L12` 与全仓 64 条同构）。

---

## §5 修订记录

- **v1.1（2026-11-30）**：吸收详设审核（v1.3）R4-1..8 全部意见（P0/P1/P2 清零）：① **R4-1（P2）**：`T49-5` 删除无观测面的 `slideOffsetY` 前置断言，探针由 `y - 2` 改为 `y - 1`（对任意 `dy ∈ [-6, -1]` 均有效）；② **R4-2 & R4-7（P2/P3）**：`T49-3` 拆为 `T49-3a`（`Renderer.GDIBackendDrawImageModulation`，`RendererTests.cpp`）与 `T49-3b`（`WindowBackdrop.DrawImageZeroAlphaSemantics`，`WindowBackdropTests.cpp` 复用既有 `TestWindow + BitsView` 夹具），用例总计 `653 → 664（+11）`；③ **R4-3（P2）**：§1.11 `PaintProbe.cpp` 修正为 `++m_images; OnCommand();`；④ **R4-4（P3）**：§1.1 订正 `DrawImageCommand` 56→72B、`RenderCommand` variant 112→112B 不变但分支布局变故 ABI 不兼容；⑤ **R4-5（P3）**：§1.10 补 `WidgetTests.cpp` 需 `#include "WindowProbe.h"`；⑥ **R4-6（P3）**：§4.4 修正 `doc_lint --line-refs` 验收口径为「零新增 defect + style 与基线比对」；⑦ **R4-8（P3）**：`T49-6` 补齐 Normal 与 Modal 的「关闭前对照」断言。
- **v1.0（2026-11-29）**：详设初稿落盘。基于已拍板基线（D49-1A / D49-2A / D49-3 / D49-4 / D49-5a + 跨仓 R49-1）给出逐文件实施代码规格（含 R3-1..3 全部收口）、`T49-1..10` 精确夹具与数值断言、`N49-1..5` 负对照规程，以及 Batch 1→4 实施与四链终验标准。
