#pragma once

#ifdef DrawText
#undef DrawText   // 防御性 undef（2026-08-16）：本头声明 DrawText 方法（公共抽象接口）——
// 用户业务代码若先 include Windows.h（wWinMain 入口），DrawText 宏会污染本头声明 →
// override 不匹配/链接错；#ifdef 包裹 = 用户零负担（宏未定义则无副作用，已定义则自动免疫）
#endif

#include "ECDI/Core/Rect.h"
#include "ECDI/Core/Point.h"
#include "ECDI/Core/Color.h"
#include "ECDI/Core/Font.h"
#include "ECDI/Core/Image.h"
#include "ECDI/Core/Path.h"
#include "ECDI/Window/WindowBackdrop.h"   // Phase 32：SetBackdropSurface 的模式枚举（公共叶子头）

#include <cstdint>
#include <string>

namespace ECDI {

class PlatformRenderContext;   // 前置声明（Initialize 参数 const&——零 include 依赖，7.1.4）

/// @brief 渲染后端抽象接口（操作粒度，决策 11/14）
/// @details
/// 能力提供者，不是命令消费者：只暴露操作（Initialize/BeginFrame/DrawRect/DrawText/EndFrame），
/// 不认识 RenderCommand/variant/Widget/PaintContext——任何系统都能直接用。
/// 替换具体绘制 API 时，上层渲染流程无需修改。

	class RenderingBackend {

	public:

		virtual ~RenderingBackend() = default;

		/// @brief 平台句柄注入（7.1.4：决策 35 代价解决——后端可替换的接入点）
		/// @param context 平台渲染上下文（Win32 后端 static_cast 取句柄——体系内约定，
		/// 非跨层 dynamic_cast；无需平台句柄的后端（如 RecordingBackend）继承默认空实现零改动）
		virtual void Initialize(const PlatformRenderContext& context) {}

		/// @brief 衬底状态下达（Phase 32——带默认实现，详设 D32-R：签名 = 既有公共枚举 + 原语）
		/// @param actual 最近一次应用的衬底模式（平台在 Show()/重应用后经 Window→Renderer 下达；
		///        **帧外调用**，帧内不半途生效——下一帧起整体一致）
		/// @param clearABGR 衬底清屏色，**AABBGGRR**（小端写入 BGRA 缓冲 byte0=B——C32-5 同族；
		///        Acrylic = tintRGB + A=0（材质透出）；Degraded = 预乘白 0.8 = 0xCCCCCCCC；
		///        actual == None 时无语义——后端走既有清屏路径，**逐位同 Phase 18**（A6①））
		/// @details 默认实现 = no-op（S7：GLRenderer / RecordingBackend 零改动）。
		///          提交机制（None/Acrylic → BitBlt 逐字节含 alpha [C32-9]；Degraded → AlphaBlend
		///          预乘源 [P4/P5 形态]）是**后端私有抉择**，不进公共签名（外部评审 P1-1）。
		virtual void SetBackdropSurface(BackdropMode actual, std::uint32_t clearABGR)
		{
			(void)actual;
			(void)clearABGR;
		}

		/// @brief 后端是否就绪（可正常工作）
		/// @details ★ **默认 `true`**：绝大多数后端只要构造即可用（`GDIBackend`），无需覆盖。
		///          ★ **只有「初始化可能失败」的后端才覆盖**——目前 = `GLRenderer`
		///          （WGL context 创建失败 ⇒ `false`，此后全部绘制**静默 no-op**）。
		///          真实消费者：`ModelProbe --gl` 据此**明确报错退出**，**不静默回退 GDI**
		///          （Phase 26 详设 D7——否则性能对照可能实际跑的是 GDI 却看不出来）。
		virtual bool IsReady() const { return true; }

		/// @brief 帧开始（后端建立绘制目标：清屏/拿 HDC/建缓冲）
		/// @param background 本帧客户区**底色**（Phase 18）——**决策层输入**：来源是 `Window`
		///        （唯一默认值来源），能力层**不持有**该状态、也不感知窗口；形参**无默认实参**
		///        （否则默认白就有了第二处来源）。⚠️ alpha **被忽略**（清屏为实色）。
		virtual void BeginFrame(const Color& background) = 0;

		/// @brief 绘制一个填充矩形（最终坐标）
		/// @param rect  矩形区域（Rect(float)，决策 25：转换封闭在后端内）
		/// @param color 填充颜色（决策 21/23：ToByte Clamp 在后端内）
		virtual void DrawRect(const Rect& rect, const Color& color) = 0;

		/// @brief 绘制文本（最终起点，D5 详细设计：展开参数，操作粒度）
		/// @param pos   文本起点（对齐偏移由控件用 Measure 算好，D9）
		/// @param text  UTF-8 文本（编码转换封闭在后端内，D6）
		/// @param color 前景色（背景透明，P8）
		/// @param font  字体描述符（实例化封在后端内，D1/D3）
		virtual void DrawText(const Point& pos, const std::string& text,
		                      const Color& color, const Font& font) = 0;

		/// @brief 绘制直线（Phase 8，详细设计 §8.1）
		/// @param start 起点（最终坐标）
		/// @param end   终点（最终坐标）
		/// @param width 线宽（框架层 API 为 float；GDI 端 lround 取整 + 下限 1px
		///             属后端实现细节——Phase 8 不做亚像素线宽）
		/// @param color 线色
		virtual void DrawLine(const Point& start, const Point& end,
		                      float width, const Color& color) = 0;


		/// @brief 绘制圆弧描边（★ Phase 33——框架**首个曲线原语**；D5 裁决 = **纯虚**）
		/// @param center        圆心（最终坐标）
		/// @param radius        半径（**<= 0 ⇒ 不绘制**）
		/// @param startAngleDeg 起始角（**度**；`0°` = **3 点钟方向**）
		/// @param sweepAngleDeg 有向扫角（**度**；正 = **顺时针**、负 = 逆时针；`0 ⇒ 不绘制`；
		///                      `|sweepAngleDeg| > 360 ⇒ 钳制到 ±360`）
		/// @param width         线宽（**<= 0 ⇒ 不绘制**；后端 `lround` + 下限 1px）
		/// @param color         线色
		/// @details 绘制区域 = **到「有限弧段」的距离 <= hw** 的点集（C33-1 的单一式子）：
		///          · **端点固定圆头**（该定义的自然推论——不是两个额外特性）；
		///          · `|sweep| = 360°` ⇒ 完整圆环（同一式子自然给出，接缝**不重不漏**）；
		///          · `radius <= width/2` ⇒ `hw` 钳制为 `radius` ⇒ **几何退化为扇形**
		///            （C33-4 的**已知语义**——钳制的几何后果，不是「宽度 0 = 实心」的后门）。
		///          ★ 单位后缀 `Deg` 是**有意的**：全库首个角度 API，让单位在**调用点**可见（条 95①）。
		///          ★★ **为什么取纯虚**（D5）：与 6 个既有绘制原语**同形**——后端是能力提供者，
		///          接口不含默认实现即不可能出现「某后端悄悄不画」的静默分歧。
		/// @note ★ **参数不被裁剪/归一化**：`PaintContext` 原样入命令（C33-9），
		///       钳制与退化判定一律在**执行端**（生成器内 `NormalizeArc`）。
		virtual void DrawArc(const Point& center, float radius,
		                     float startAngleDeg, float sweepAngleDeg,
		                     float width, const Color& color) = 0;

		/// @brief 绘制圆角矩形（Phase 8，详细设计 §8.2）
		/// @param rect         边界矩形（最终坐标）
		/// @param cornerRadius 圆角半径（后端钳制到 [0, min(w,h)/2]，保证 GDI 行为确定）
		/// @param color        填充色（实心填充，无边框）
		virtual void DrawRoundedRect(const Rect& rect, float cornerRadius,
		                             const Color& color) = 0;

		/// @brief 绘制图像（Phase 8，详细设计 §8.3；Phase 49 追加 straight RGBA 调制色）
		/// @param dest  目标矩形（整图映射到 dest，尺寸不同则拉伸——值语义，仅读取）
		/// @param image 像素数据（32bpp premultiplied BGRA；空图像不绘制）
		/// @param color straight RGBA 调制色（消费前须逐分量 Clamp 到 [0,1] 并作用于预乘像素）
		virtual void DrawImage(const Rect& dest, const Image& image,
		                       const Color& color) = 0;

		/// @brief 裁剪入栈（Phase 8，状态命令——无像素输出）
		/// @param rect 裁剪矩形（与当前裁剪区求交；后续绘制命令受其约束）
		virtual void PushClip(const Rect& rect) = 0;

		/// @brief 裁剪出栈（Phase 8，状态命令）
		/// @details 恢复上一层裁剪区；栈为空时跳过（防御，契约层允许无损）。
		virtual void PopClip() = 0;

		/// @brief 绘制焦点框（Phase 8，详细设计 §8.4；9.5 R4 加圆角）
		/// @param rect         焦点框边界（最终坐标）
		/// @param cornerRadius 圆角半径（0 = 直角；>0 = 圆角点线框——Button 圆角焦点消费）
		/// @param color        点线颜色（主题层赋值——Phase 9）
		virtual void DrawFocusRect(const Rect& rect, float cornerRadius, const Color& color) = 0;

		/// @brief 绘制矢量路径描边（Phase 52）
		virtual void StrokePath(const Path& path, float width, const Color& color) = 0;

		/// @brief 绘制矢量路径填充（Phase 52）
		virtual void FillPath(const Path& path, const Color& color, FillRule fillRule) = 0;

		/// @brief 帧结束（后端提交绘制结果：BitBlt/换缓冲）
		virtual void EndFrame() = 0;

	};



}
