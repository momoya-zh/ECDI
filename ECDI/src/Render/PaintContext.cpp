// PaintContext.cpp

#include "ECDI/Render/PaintContext.h"

#include <algorithm>   // (std::min)/(std::max)——括号防御 Windows min/max 宏
#include <cmath>

namespace ECDI {

	PaintContext::PaintContext(CommandBuffer& commands, TextMeasurer& measurer)
		: m_commands(commands)
		, m_measurer(measurer)
	{
	}

	PaintContext::PaintContext(CommandBuffer& commands, TextMeasurer& measurer,
	                           const Rect& initialClip, bool enableCulling)
		: m_commands(commands)
		, m_measurer(measurer)
		, m_cullStack{ initialClip }   // 种子按值拷贝（PaintContext 为每帧栈对象——无悬垂面，D27-A）
		, m_cullBase(1)                // 种子永不被 PopClip 弹出（守卫下限）
		, m_cullingEnabled(enableCulling)
	{
	}

	void PaintContext::DrawRect(const Rect& rect, const Color& color){

		m_commands.emplace_back(DrawRectCommand{ rect, ApplyOpacity(color) });

	}

	void PaintContext::DrawText(const Point& pos, const std::string& text,
	                            const Color& color, const Font& font){

		// 命令顺序 = 绘制顺序（控件先 DrawRect 背景再 DrawText 文本 → 文本叠背景）
		m_commands.emplace_back(DrawTextCommand{ pos, text, ApplyOpacity(color), font });

	}

	void PaintContext::DrawLine(const Point& start, const Point& end,
	                            float width, const Color& color){

		// 原样进命令：宽度 float 契约层数据，GDI 端 lround 取整（后端实现细节）
		m_commands.emplace_back(DrawLineCommand{ start, end, width, ApplyOpacity(color) });

	}

	void PaintContext::DrawArc(const Point& center, float radius,
	                          float startAngleDeg, float sweepAngleDeg,
	                          float width, const Color& color){

		// ★ 原样进命令：钳制/归一化封在生成器（`NormalizeArc`）与后端；
		//   契约层只保证「参数被传递」——与 DrawLine 的 width 同族（C33-9）
		m_commands.emplace_back(DrawArcCommand{ center, radius, startAngleDeg,
		                                        sweepAngleDeg, width, ApplyOpacity(color) });

	}

	void PaintContext::DrawRoundedRect(const Rect& rect, float cornerRadius,
	                                   const Color& color){

		// 半径钳制封在后端（[0, min(w,h)/2]）——契约层只保证 cornerRadius >= 0
		m_commands.emplace_back(DrawRoundedRectCommand{ rect, cornerRadius, ApplyOpacity(color) });

	}

	void PaintContext::DrawImage(const Rect& dest, const Image& image, const Color& color){

		// Image 值拷贝进命令：命令持有独立副本，调用方随后修改/释放不影响绘制；
		// color 原样入命令（不在构造侧 Clamp），越界分量由后端消费前 Clamp（Color.h 契约）
		m_commands.emplace_back(DrawImageCommand{ dest, image, ApplyOpacity(color) });

	}

	void PaintContext::PushClip(const Rect& rect){

		// 状态命令：缓冲中的位置 = 生效范围起点（与其后绘制命令求交）
		// Phase 27：构建侧镜像栈先更新（栈空 = 无界 ⇒ next = rect 本身）——
		// 命令仍收原 rect：构建层「累计裁剪」与执行层「逐条求交」职责分离（C27-1）
		m_cullStack.push_back(m_cullStack.empty() ? rect : Intersection(rect));
		m_commands.emplace_back(PushClipCommand{ rect });

	}

	void PaintContext::PopClip(){

		// 状态命令：缓冲中的位置 = 裁剪区恢复点
		// Phase 27：构建侧镜像栈同步出栈——守卫仅作用于本镜像栈（种子永不弹出；
		// 即使上层多调一次 PopClip，镜像栈与命令栈也同步失衡而非崩溃，与既有
		// 「栈空跳过」防御同级）。★ m_cullBase 不是命令 Pop 的合法下限——
		// 命令发射照旧、不受守卫门控（评审 §12）
		if (m_cullStack.size() > m_cullBase)
			m_cullStack.pop_back();
		m_commands.emplace_back(PopClipCommand{});

	}

	bool PaintContext::IsRectVisible(const Rect& rect) const
	{
		if (!m_cullingEnabled)
			return true;   // 开关关闭 = 剪枝决策关（镜像栈照常维护——C27-6）
		if (m_cullStack.empty())
			return true;   // 无种子且无 push（双参构造首层前）= 无界
		return Intersects(m_cullStack.back(), rect);
	}

	Rect PaintContext::Intersection(const Rect& rect) const
	{
		const Rect& top = m_cullStack.back();
		const float x0 = (std::max)(top.x, rect.x);
		const float y0 = (std::max)(top.y, rect.y);
		const float x1 = (std::min)(top.x + top.width, rect.x + rect.width);
		const float y1 = (std::min)(top.y + top.height, rect.y + rect.height);
		return Rect{ x0, y0, x1 - x0, y1 - y0 };
	}

	void PaintContext::DrawFocusRect(const Rect& rect, float cornerRadius, const Color& color){

		m_commands.emplace_back(DrawFocusRectCommand{ rect, cornerRadius, ApplyOpacity(color) });

	}

	void PaintContext::StrokePath(const Path& path, float width, const Color& color){

		m_commands.emplace_back(StrokePathCommand{ path, width, ApplyOpacity(color) });

	}

	void PaintContext::FillPath(const Path& path, const Color& color, FillRule fillRule){

		m_commands.emplace_back(FillPathCommand{ path, ApplyOpacity(color), fillRule });

	}

	void PaintContext::PushOpacity(float opacity){
		const float clamped = std::isfinite(opacity)
			? (std::max)(0.0f, (std::min)(1.0f, opacity))
			: 1.0f;
		m_effectiveOpacity *= clamped;
		m_opacityStack.push_back(m_effectiveOpacity);
	}

	void PaintContext::PopOpacity(){
		if (!m_opacityStack.empty()){
			m_opacityStack.pop_back();
		}
		m_effectiveOpacity = m_opacityStack.empty() ? 1.0f : m_opacityStack.back();
	}

	Color PaintContext::ApplyOpacity(const Color& color) const noexcept{
		if (m_effectiveOpacity >= 0.9999f){
			return color;
		}
		return Color{ color.r, color.g, color.b, color.a * m_effectiveOpacity };
	}

	Size PaintContext::MeasureText(const Font& font, const std::string& text){

		// 转发测量器（D2：测量帧无关，任何时刻可测）
		return m_measurer.MeasureText(font, text);

	}

	float PaintContext::LineHeight(const Font& font){

		// 转发测量器（P7：行高与 Measure 同源，垂直居中用）
		return m_measurer.LineHeight(font);

	}

	TextMeasurer& PaintContext::GetTextMeasurer() const{

		// ★ Phase 29 批二：m_measurer 即引用成员——与上面两个转发**同一对象**（同源契约）
		return m_measurer;

	}

}
