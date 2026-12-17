#pragma once

#ifdef DrawText
#undef DrawText   // 防御性 undef（2026-11-11）：本头声明 PaintContext::DrawText（绘制门面）——
// 与 RenderingBackend.h 同款，位置也一致（#pragma once 之后、includes 之前）。
// ★ 必须有这一处：本头不 include RenderingBackend.h ⇒ 那处的防护到不了这里。只包
// PaintContext.h（写自绘控件的典型姿势）时，先 include Windows.h 的 TU 里 DrawText 宏会把
// 本方法改写成 DrawTextA/DrawTextW —— 单 TU 内改写一致所以能编过，但库导出的是
// PaintContext::DrawText ⇒ 链接期 undefined reference（静默、难查）。
// #ifdef 包裹 = 宏未定义则无副作用，已定义则自动免疫。
#endif

#include "ECDI/Core/Rect.h"
#include "ECDI/Core/Point.h"
#include "ECDI/Core/Color.h"
#include "ECDI/Core/Font.h"
#include "ECDI/Core/Image.h"
#include "ECDI/Core/Path.h"
#include "ECDI/Render/RenderCommand.h"
#include "ECDI/Render/TextMeasurer.h"

#include <string>
#include <cstddef>
#include <vector>

namespace ECDI {

	/// @brief 绘制收集门面（决策 5/7/8/42，路线 X 扩展）
	/// @details 每次 Paint 在栈上创建（一次一帧，用完即毁）；
	/// 完全不认识 Widget/Renderer（纯渲染层类型）；
	/// 完全封装：只暴露绘制方法，不提供 GetCommands()（决策 8）。
	/// 路线 X：构造注入 TextMeasurer&——Widget 在 Paint 阶段可测量（对齐偏移计算）。
	class PaintContext {
	public:
		PaintContext(CommandBuffer& commands, TextMeasurer& measurer);   // 决策 42 + 路线 X

		/// @brief 带初始裁剪的构造（Phase 27 视口剔除——Window::PaintFrame 每帧注入 client 矩形）
		/// @param initialClip 初始累计裁剪（按值拷贝入构建侧交集栈；不发命令）
		/// @param enableCulling 构造期开关（D27-C：构造后不可变；false = IsRectVisible 恒 true——
		///        关闭的是「剪枝决策」而非 clip 机制本身，构建栈照常维护）
		PaintContext(CommandBuffer& commands, TextMeasurer& measurer,
		             const Rect& initialClip, bool enableCulling = true);

		/// @brief 绘制填充矩形（最终坐标，零坐标逻辑：原样进命令，决策 37 emplace_back）
		void DrawRect(const Rect& rect, const Color& color);

		/// @brief 绘制文本（P4：font 可省略，默认字体）
		/// @param pos 文本起点（最终坐标，对齐偏移由控件算好）
		void DrawText(const Point& pos, const std::string& text,
		              const Color& color, const Font& font = Font());

		/// @brief 绘制直线（Phase 8：原样进命令，GDI 端取整属后端细节）
		/// @param width 线宽（框架层 float API；Phase 8 不做亚像素线宽）
		void DrawLine(const Point& start, const Point& end,
		              float width, const Color& color);

		/// @brief 绘制圆弧描边（★ Phase 33：原样进命令——钳制/归一化封在生成器与后端）
		/// @param startAngleDeg 起始角（度；`0°` = 3 点钟）
		/// @param sweepAngleDeg 有向扫角（度；正 = 顺时针；`|sweep| > 360` ⇒ 执行端钳制）
		/// @details ★ **本方法不做任何角度归一化**（C33-9）：`RecordingBackend` 要靠「原样」
		///          才能证明转发正确——若此处悄悄取模，那条断言就失去意义。
		void DrawArc(const Point& center, float radius,
		             float startAngleDeg, float sweepAngleDeg,
		             float width, const Color& color);

		/// @brief 绘制圆角矩形（Phase 8：实心填充，半径钳制封在后端）
		void DrawRoundedRect(const Rect& rect, float cornerRadius,
		                     const Color& color);

		/// @brief 绘制图像（Phase 8：Image 值拷贝进命令；Phase 49：可选 straight RGBA 调制色，默认 White）
		/// @param dest  目标矩形（整图映射到 dest，尺寸不同则拉伸）
		/// @param image 像素数据（32bpp premultiplied BGRA）
		/// @param color 调制色（straight RGBA；默认 Color::White() 与原路径等价）
		void DrawImage(const Rect& dest, const Image& image,
		               const Color& color = Color::White());

		/// @brief 裁剪入栈（Phase 8：状态命令，写入缓冲维持与绘制命令的相对顺序）
		void PushClip(const Rect& rect);

		/// @brief 裁剪出栈（Phase 8：状态命令，与 PushClip 成对使用）
		void PopClip();

		/// @brief 透明度入栈（Phase 53 / REQ-26-D：与当前累计透明度相乘）
		void PushOpacity(float opacity);

		/// @brief 透明度出栈（与 PushOpacity 成对使用）
		void PopOpacity();

		/// @brief 当前累计透明度 [0, 1]
		[[nodiscard]] float GetCurrentOpacity() const noexcept { return m_effectiveOpacity; }

		/// @brief 视口剔除判据（Phase 27：rect 与当前累计裁剪的交集宽、高均严格 > 0？）
		/// @details 供 Widget::Paint 在 PushClip 之前判定——false = 整段跳过本子树
		/// （PushClip/OnPaint/children/PopClip 均不发生，C27-2）。
		/// 开关关闭或栈空（无种子且无 push = 无界）恒 true。
		bool IsRectVisible(const Rect& rect) const;

		/// @brief 绘制焦点框（Phase 8：指定颜色点线框，颜色由主题层赋值——Phase 9；9.5 R4 加圆角）
		void DrawFocusRect(const Rect& rect, float cornerRadius, const Color& color);

		/// @brief 绘制矢量路径描边（Phase 52：支持直线/二次与三次贝塞尔曲线，原样入命令）
		void StrokePath(const Path& path, float width, const Color& color);

		/// @brief 绘制矢量路径填充（Phase 52：支持 NonZero / EvenOdd 填充规则，原样入命令）
		void FillPath(const Path& path, const Color& color,
		              FillRule fillRule = FillRule::NonZero);

		/// @brief 测量文本尺寸（转发 m_measurer，D2 帧无关）
		Size MeasureText(const Font& font, const std::string& text);

		/// @brief 获取字体行高（转发 m_measurer；垂直居中对齐用，5.1 P7 定案）
		float LineHeight(const Font& font);

		/// @brief 取本上下文持有的测量器引用（★ Phase 29 批二）
		/// @details ★ **为什么需要**：断行原语 `FitText` **不**由本类转发——本类是绘制命令门面，
		///          只转发「控件自己算对齐偏移」要用的那两样。断行布局引擎（`TextWidget` 的 wrap
		///          路径）需要 `FitText`，且必须与 `MeasureText`/`LineHeight` **同一个测量器实例**
		///          （同源契约——否则「测宽」与「断行宽」分家，表现 = 断行位置与绘制错位）。
		/// @return 构造时注入的那个 `TextMeasurer&`（**非**拥有——生命周期归调用方）
		TextMeasurer& GetTextMeasurer() const;

	private:
		CommandBuffer& m_commands;
		TextMeasurer& m_measurer;

		// Phase 27 视口剔除（构建侧镜像栈——C27-1：栈顶 ≡ 执行端有效裁剪）
		std::vector<Rect> m_cullStack;   ///< 累计裁剪交集栈（名虽为 cull，实存「initial ∩ … ∩ rect」——评审 §13 命名注记）
		std::size_t m_cullBase = 0;      ///< 种子边界：仅守卫本镜像栈（构建侧 pop_back 不得弹出 m_cullBase 以下条目；≠ 命令 Pop 的合法下限）
		bool m_cullingEnabled = true;    ///< 构造期定、不可变（D27-C）

		/// @brief 累计裁剪求交（私有——公共面只有 bool 判交，初设 Q5/YAGNI）
		/// @return 交集矩形（可为零面积——不钳制，求交结果原样入栈）
		Rect Intersection(const Rect& rect) const;

		Color ApplyOpacity(const Color& color) const noexcept;

		std::vector<float> m_opacityStack;
		float m_effectiveOpacity = 1.0f;
	};

}
