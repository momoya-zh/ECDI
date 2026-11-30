#include "ECDI/Widget/Radio.h"

#include "ECDI/Animation/AnimationManager.h"
#include "ECDI/Animation/Easing.h"
#include "ECDI/Render/PaintContext.h"
#include "ECDI/Theme/DefaultTheme.h"
#include "ECDI/Widget/Widget.h"
#include "ECDI/Window/Window.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace ECDI{

Radio::Radio(): StateWidget(){
	// TextWidget 构造已注入 TextStyle；Radio 再注入 RadioStyle
	ApplyTheme(GetDefaultTheme());
}

Radio::Radio(const std::string& text): StateWidget(text){
	ApplyTheme(GetDefaultTheme());
}

// ── 互斥（契约 4/5：同父互斥 + 交互不可取消）──

void Radio::SetChecked(bool checked){

	if (checked)
		UncheckSiblings();   // 先取消兄弟（互斥——先释放旧选择）
	StateWidget::SetChecked(checked);   // 再设自身（相同值 no-op 保持：交互不可取消）

}

void Radio::UncheckSiblings(){

	if (Widget* parent = GetParent()){
		const size_t count = parent->GetChildCount();
		for (size_t i = 0; i < count; ++i){
			if (Radio* sibling = dynamic_cast<Radio*>(parent->GetChildAt(i))){
				if (sibling != this && sibling->IsChecked())
					sibling->StateWidget::SetChecked(false);   // 直接调基类——强制取消，不重入互斥策略
			}
		}
	}

}

void Radio::OnClickToggle(){

	SetChecked(true);   // 非反转（契约 5——已选中再点无变化：SetChecked 相同值 no-op）

}

// ── Phase 9 主题（D7——Apply 只更新未 Override 属性）──

void Radio::ApplyTheme(const Theme& theme){

	TextWidget::ApplyTheme(theme);   // ① 先注入 TextStyle（foreground/font）
	RadioStyle defaults = theme.GetRadioStyle();   // ② 再注入 RadioStyle
	m_style.border.Apply(defaults.border.value);
	m_style.borderWidth.Apply(defaults.borderWidth.value);
	m_style.background.Apply(defaults.background.value);
	m_style.dot.Apply(defaults.dot.value);
	m_style.focusBorder.Apply(defaults.focusBorder.value);
	m_style.circleSize.Apply(defaults.circleSize.value);

	if (Window* window = GetWindow()){
		window->GetAnimationManager().Cancel(m_borderAnimToken);
	}
	m_displayedBorder = GetTargetBorderColor();

	Invalidate();

}

void Radio::SetStyle(RadioStyleOverride override){

	if (override.border)       m_style.border.Set(*override.border);
	if (override.borderWidth)  m_style.borderWidth.Set(*override.borderWidth);
	if (override.background)   m_style.background.Set(*override.background);
	if (override.dot)          m_style.dot.Set(*override.dot);
	if (override.focusBorder)  m_style.focusBorder.Set(*override.focusBorder);
	if (override.circleSize)   m_style.circleSize.Set(*override.circleSize);

	if (Window* window = GetWindow()){
		window->GetAnimationManager().Cancel(m_borderAnimToken);
	}
	m_displayedBorder = GetTargetBorderColor();

	Invalidate();

}

// ── 文本位置（与外圆垂直中心对齐——外圆 16px 在控件顶部，默认控件居中会偏下半个字）──

Point Radio::CalculateTextPosition(int x, int y, float textWidth, float lineHeight) const{

	(void)textWidth;   // 水平左对齐（x 已含圆偏移——DrawTextContent 调用时传 x+circleSize+4）
	const float circleSize = (std::max)(0.0f, m_style.circleSize.value);
	const float offsetY = (std::max)(0.0f, (circleSize - lineHeight) / 2.0f);
	return Point{ static_cast<float>(x), static_cast<float>(y) + offsetY };

}

void Radio::OnFocusGained(){
	AnimateBorderTo(GetTargetBorderColor());
	Invalidate();
}

void Radio::OnFocusLost(){
	AnimateBorderTo(GetTargetBorderColor());
	Invalidate();
}

void Radio::OnShowFocusRectChanged(){
	AnimateBorderTo(GetTargetBorderColor());
}

void Radio::OnCheckedChanged(bool checked){
	AnimateDotTo(checked ? 1.0f : 0.0f);
}

Color Radio::GetTargetBorderColor() const noexcept{
	return (HasFocus() && ShowFocusRect()) ? m_style.focusBorder.value : m_style.border.value;
}

void Radio::AnimateBorderTo(const Color& target){
	Window* window = GetWindow();
	if (target == m_displayedBorder){
		if (window != nullptr){
			window->GetAnimationManager().Cancel(m_borderAnimToken);
		}
		return;
	}
	if (window == nullptr){
		m_displayedBorder = target;
		return;
	}
	window->GetAnimationManager().Start(
		m_borderAnimToken,
		m_displayedBorder,
		target,
		std::chrono::milliseconds(kTransitionMs),
		Easing::EaseOut,
		[this](const Color& c){ m_displayedBorder = c; });
}

void Radio::AnimateDotTo(float target){
	Window* window = GetWindow();
	if (std::fabs(target - m_displayedDotProgress) < 0.001f){
		m_displayedDotProgress = target;
		if (window != nullptr){
			window->GetAnimationManager().Cancel(m_dotAnimToken);
		}
		return;
	}
	if (window == nullptr){
		m_displayedDotProgress = target;
		return;
	}
	window->GetAnimationManager().Start(
		m_dotAnimToken,
		m_displayedDotProgress,
		target,
		std::chrono::milliseconds(kTransitionMs),
		Easing::EaseOut,
		[this](float p){ m_displayedDotProgress = p; });
}

// ── 绘制（外圆 + 圆点——Phase 8 DrawRoundedRect 能力）──

void Radio::OnPaint(PaintContext& ctx, int x, int y){

	// 外圆：DrawRoundedRect(cornerRadius = circleSize/2)（Phase 8 能力——真实圆）
	// 几何输入防御（v1.2）：同 CheckBox——负值/0 尺寸直接跳过
	const float size = (std::max)(0.0f, m_style.circleSize.value);
	if (size <= 0.0f)
		return;
	const float radius = size / 2.0f;
	const float bw = (std::max)(0.0f, m_style.borderWidth.value);
	const Color border = m_displayedBorder;

	ctx.DrawRoundedRect(Rect{ (float)x, (float)y, size, size }, radius, border);
	ctx.DrawRoundedRect(Rect{ (float)x + bw, (float)y + bw, size - 2.0f*bw, size - 2.0f*bw },
		(std::max)(0.0f, radius - bw), m_style.background.value);   // 几何防御（同 Button v1.4）

	// 选中：内圆点（circleSize 的 40% 比例——缩放 + 透明度随 m_displayedDotProgress 过渡）
	if (m_displayedDotProgress > 0.001f){
		const float dot = size * 0.4f * m_displayedDotProgress;
		const float dotOffset = (size - dot) / 2.0f;
		Color dotColor = m_style.dot.value;
		dotColor.a *= m_displayedDotProgress;
		ctx.DrawRoundedRect(Rect{ (float)x + dotOffset, (float)y + dotOffset, dot, dot },
			dot / 2.0f, dotColor);
	}

	// 文本：圆右侧偏移（circleSize + 4px 间距），垂直居中
	DrawTextContent(ctx, x + static_cast<int>(size) + 4, y);

}

}
