#include "ECDI/Widget/TextBox.h"

#include "ECDI/Animation/AnimationManager.h"
#include "ECDI/Animation/Easing.h"
#include "ECDI/Core/ECDIAssert.h"
#include "ECDI/Core/UTF8.h"
#include "ECDI/Window/Window.h"
#include "ECDI/EventSystem/Input/KeyBoard/KeyCode.h"
#include "ECDI/EventSystem/Input/KeyBoard/KeyDownEvent.h"
#include "ECDI/EventSystem/Input/KeyBoard/CharInputEvent.h"
#include "ECDI/EventSystem/Input/Mouse/MouseButtonDownEvent.h"
#include "ECDI/EventSystem/Input/Mouse/MouseMoveEvent.h"
#include "ECDI/EventSystem/Input/Mouse/MouseButtonUpEvent.h"
#include "ECDI/EventSystem/Input/Mouse/MouseWheelEvent.h"
#include "ECDI/EventSystem/Window/TimerEvent.h"
#include "ECDI/Platform/PlatformWindow.h"
#include "ECDI/Theme/DefaultTheme.h"
#include "ECDI/Widget/ScrollBar.h"

#include <algorithm>
#include <chrono>
#include <cmath>     // std::ceil（多行 preferred 的取整——见 MultilinePreferred）
#include <memory>
#include <utility>

namespace ECDI{

namespace{   // 匿名 namespace：TextBox 内部常量（不暴露）

	/// @brief 滚轮单行滚动量（8.5.2；WHEEL_DELTA=120 滚一行——16px ≈ 一行行高）
	constexpr float kScrollLinePx = 16.0f;

	/// @brief 条的最小内缩（scrollbar-placement-and-appearance v1.5）——padding = 0 时也不贴边、不压 TextBox 的边框环
	constexpr float kScrollBarMinInset = 2.0f;

	/// @brief 条的内缩量 = max(padding, 最小内缩)——★ 摆位与「文本区让位」共用此处，防两处漂移
	float ScrollBarInset(float padding) noexcept{
		return (std::max)(padding, kScrollBarMinInset);
	}

}

// ── 垂直滚动条（scrollbar-placement-and-appearance △2；两个构造共用一段组合逻辑——避免 10 行重复）──

void TextBox::CreateVerticalScrollBar(){

	// **最后 AddChild** ⇒ HitTest 逆序时条优先命中（同 ScrollView.cpp:21 的②）
	auto vbar = std::make_unique<ScrollBar>(ScrollBar::Orientation::Vertical);
	m_vBar = vbar.get();   // ★ C-3：非拥有缓存指针（生命周期归 Widget 子树——不 delete、不在析构解绑）
	AddChild(std::move(vbar));
	// 条 → 容器：仅**用户操作**（拖拽 / 轨道翻页）驱动的偏移变化——
	// ScrollBar::SetOffset 不回触发自身回调 ⇒ 无递归环（K10）
	m_vBar->SetOnOffsetChanged([this](int offset){
		if (Window* window = GetWindow()){
			window->GetAnimationManager().Cancel(m_scrollAnimTokenY);
		}
		m_scrollOffsetY = static_cast<float>(offset);
		m_targetScrollOffsetY = m_scrollOffsetY;
		Invalidate();
		SyncTextInputCaret();   // 5.6 债务兑现：候选窗位置与滚动联动（同 OnMouseWheel:454-455）
	});

}

TextBox::TextBox(): TextWidget(){
	// scrollbar-placement-and-appearance：**先**组合条，使紧随其后的 ApplyTheme 一次把主题下传到条（△7）
	CreateVerticalScrollBar();
	// TextWidget 构造已注入 TextStyle；TextBox 再注入 TextBoxStyle
	// （基类构造期虚函数静态派发——必须在此重新调用以覆盖 TextBox::ApplyTheme）
	ApplyTheme(GetDefaultTheme());
}

TextBox::TextBox(const std::string& text): TextWidget(text){
	// scrollbar-placement-and-appearance：（同上）
	CreateVerticalScrollBar();
	// TextWidget 构造已注入 TextStyle；TextBox 再注入 TextBoxStyle
	ApplyTheme(GetDefaultTheme());
}

// ── Phase 9：主题应用与样式覆盖（D7——Apply 只更新未 Override 属性）────────

void TextBox::ApplyTheme(const Theme& theme){

	TextWidget::ApplyTheme(theme);   // ① 先注入 TextStyle（foreground/font）
	TextBoxStyle defaults = theme.GetTextBoxStyle();   // ② 再注入 TextBoxStyle
	m_style.background.Apply(defaults.background.value);
	m_style.border.Apply(defaults.border.value);
	m_style.selection.Apply(defaults.selection.value);
	m_style.composition.Apply(defaults.composition.value);
	m_style.caretWidth.Apply(defaults.caretWidth.value);
	m_style.caretColor.Apply(defaults.caretColor.value);   // ★ Phase 30 △5（C30-1）：缺省 Black——与硬编码期逐位一致
	m_style.padding.Apply(defaults.padding.value);
	m_style.cornerRadius.Apply(defaults.cornerRadius.value);
	m_style.borderWidth.Apply(defaults.borderWidth.value);
	m_style.borderColor.Apply(defaults.borderColor.value);
	m_style.verticalAlign.Apply(defaults.verticalAlign.value);   // ★ Phase 37 △10：对齐缺省随主题（D7：不覆盖已 Set 的 override）
	// scrollbar-placement-and-appearance △7 / C-4：主题**下传条自身**（条有自己的 ApplyTheme / ScrollBarStyle）——
	// ★ 不在此复制 ScrollBarStyle 的各字段，否则 ScrollBarStyle 一演变就会长出平行的主题逻辑
	if (m_vBar != nullptr){
		m_vBar->ApplyTheme(theme);
		LayoutScrollBar();   // v1.5：主题可能改了 padding ⇒ 条的内缩随之重算（内缩 = max(padding, 2)）
	}
	Invalidate();

}

void TextBox::SetStyle(TextBoxStyleOverride override){

	if (override.background)    m_style.background.Set(*override.background);
	if (override.border)        m_style.border.Set(*override.border);
	if (override.selection)     m_style.selection.Set(*override.selection);
	if (override.composition)   m_style.composition.Set(*override.composition);
	if (override.caretWidth)    m_style.caretWidth.Set(*override.caretWidth);
	if (override.caretColor)    m_style.caretColor.Set(*override.caretColor);   // ★ Phase 30 △5
	if (override.padding)       m_style.padding.Set(*override.padding);
	if (override.cornerRadius)  m_style.cornerRadius.Set(*override.cornerRadius);
	if (override.borderWidth)   m_style.borderWidth.Set(*override.borderWidth);
	if (override.borderColor)   m_style.borderColor.Set(*override.borderColor);
	if (override.verticalAlign) m_style.verticalAlign.Set(*override.verticalAlign);   // ★ Phase 37 △11
	// v1.5：padding 是**条内缩的输入** ⇒ 摆位必须重算。★ 调用方常用「先 SetSize 后 SetStyle」的次序
	// （ModelProbe 即是）——只在 SetSize 里算摆位会漏掉这次样式变更，条会停在旧内缩上。
	LayoutScrollBar();
	Invalidate();

}

// ── P1：echo 掩码 / 只读（显示层打点、数据层不变——GetText 永远真实值）──

void TextBox::SetEchoMode(EchoMode mode){
	if (m_echoMode == mode)
		return;
	m_echoMode = mode;
	Invalidate();
}

void TextBox::SetReadOnly(bool readOnly){
	if (m_readOnly == readOnly)
		return;
	m_readOnly = readOnly;
	Invalidate();
}

void TextBox::SetSingleLine(bool singleLine){
	if (m_singleLine == singleLine)
		return;
	m_singleLine = singleLine;
	// ★★ Phase 38（C38-9）：本开关现在是 `WrapRequested()` 的一个分量 ⇒ 切换后行表、内容高、
	//   条显隐全变。键只保证「被调用时算得对」，**不保证「该算时被调用」** ⇒ 必须 Invalidate()。
	//   （原文「键盘语义开关（Enter 不换行）——无需重绘」的判断在本 Phase 作废。）
	//   ★ 条的重同步免费：OnPaint 起始处每帧 SyncScrollBar()。
	Invalidate();
}

Size TextBox::GetPreferredSize() const{
	// ★★ 2026-10-21：**多行高度语义订正**（K4 挂账关闭——此前「多行 → 当前尺寸」）。
	//
	// 【为什么改】修复前的多行分支 `return Widget::GetPreferredSize()`（= 当前尺寸）
	//   让 `AutoSize()` 在多行输入框上是**结构性 no-op**，而**同一条虚函数**在
	//   `TextWidget` 的 wrap 分支返回 `{GetWidth(), 行数 × 行高}`（D29-B）。
	//   ⇒ 同一框架对「内容需要多大」给出两个答案：wrap 的 `Label` 能长高、多行 `TextBox` 不能。
	//   这不是两类控件的分野，是**一个缺陷**。harness 侧曾用组合实现绕过（手抄
	//   「行数 = `\n` 数 + 1」「行高 = `LineHeight`」两条规则），本轮把债还回框架。
	//
	// 【为什么是"订正"而不是"新增查询"】`GetPreferredSize` 的语义本来就是
	//   「内容需要多大」。另加一个 `GetContentHeight()` 会让不一致继续存在——下一个
	//   消费者先伸手拿的一定是 `GetPreferredSize`（所有控件的统一入口），然后掉进同一个坑。
	//
	// 【多行高度 = 行数 × 行高 + padding×2】
	//   · 行数 = `\n` 数 + 1（与 `RecalculateLines` **同一口径**，`TextBox.cpp:390-403`）
	//   · 行高 = `TextMeasurer::LineHeight`（与 `GetLineHeight`/绘制/光标**同源**）
	//   · 宽 = **当前宽**（与 wrap 分支 D29-B 同构：wrap 不凭空制造宽度约束）
	//
	// ★★ 取整：**本函数负责 `ceil`，不把取整留给 `AutoSize`**。
	//   `Widget::AutoSize` 是 `static_cast<int>`（向零截断），而行高是 float
	//   （如 19.2）。若这里返回 69.6、由 AutoSize 截成 69，则
	//   `GetMaxScrollOffset()` = 内容高 − 视口高 = 0.6 > 0 ⇒ **内容恰好装得下时
	//   反而冒出一条内部滚动条，最后一行被切掉零点几像素**。
	//   ⇒ 返回**向上取整后的整数**（float 表达），使「preferred == 内容高 ≥ 行数×行高」
	//   在 AutoSize 截断下仍然成立。此条由 harness 的 `--grow-probe` `exact-fit` 相盯防。
	// ★★ Phase 38（D38-D）：折行**生效**即走多行支——**与宽度无关**。
	//   若这里再加「折行宽 > 0」的合取项，`0 < W ≤ 2p+14` 的窄带会落回下面的基类 wrap 支
	//   （基类 wrap 宽 = `GetWidth()`，不扣条槽）⇒ preferred 宽 = 当前宽、内容高按不扣槽的行数算
	//   ⇒ `AutoSize` 逐轮变窄又重排 = 宽度棘轮。判据与 `IsWrapActive()` 同源，不留第二处口径。
	if (m_text.find('\n') != std::string::npos || IsWrapActive())
		return MultilinePreferred();

	// 单行 → TextWidget 内容测量（显式限定——防多态递归回本 override）→ padding×2 修正
	const Size measured = TextWidget::GetPreferredSize();
	const float pad = m_style.padding.value;
	return Size{ measured.width + pad * 2.0f, measured.height + pad * 2.0f };
}

Size TextBox::MultilinePreferred() const{
	// ★ 细节②：**无测量器 / 无窗口 ⇒ 退回当前尺寸**。
	//   与 wrap 分支「无有限宽 ⇒ 退化单行」（`IsWrapLayoutActive` 三条件）**同构**：
	//   没有测量能力就没有内容高可言，此时返回当前尺寸是**唯一诚实**的答案，
	//   而不是编造一个数字。★ 这条同时保住了无头测试（Phase 7.2 无污染契约）：
	//   无窗口的 `TextBox` 调用 `GetPreferredSize()` 仍得到当前尺寸，行为与改前逐位一致。
	TextMeasurer* measurer = ResolveMeasurer();
	if (measurer == nullptr)
		return Widget::GetPreferredSize();

	// ★★ Phase 38：行数取**行表**（唯一真相源）——非折行态恰 = `\n` 数 + 1（与改前逐位相等），
	//   折行态 = 引擎产出的视觉行数（含尾部空行）。原先在此自数一遍 `\n` 是第二条口径，
	//   折行落地后它会与行表**必然分叉**（折行行数 > `\n` 数 + 1）⇒ 删。
	//   ★ `RecalculateLines()` 带键守卫：preferred 每帧被 `AutoSize`/布局问，命中即零测量。
	const_cast<TextBox*>(this)->RecalculateLines();
	const size_t lines = m_lines.size();

	const float lineH = measurer->LineHeight(EffectiveLineBoxFont(*measurer));
	const float overhang = EffectiveBottomOverhang(*measurer);
	const float pad = m_style.padding.value;
	const float contentH = static_cast<float>(lines) * lineH + overhang + pad * 2.0f;

	// ★ `ceil`（见声明处注释：取整是本函数的责任，不是 AutoSize 的）
	//   ★ 宽仍取**当前宽**：本函数不制造宽度约束（与 wrap 分支同一条纪律）。
	return Size{ static_cast<float>(GetWidth()), static_cast<float>(std::ceil(contentH)) };
}

std::string TextBox::BuildDisplayText() const{
	if (m_echoMode == EchoMode::Normal)
		return m_text;   // 常态直通（零开销）
	const std::string mask = EncodeUTF8(U'\u2022');   // •（U+2022，UTF-8 3 字节）
	std::string display;
	display.reserve(m_text.size());
	size_t byte = 0;
	size_t codepointIndex = 0;
	while (byte < m_text.size()){
		// 组合区间显示原文（IME 组合期用户需看到自己在输入什么——初设 4.2 决策）
		const bool inComposition = m_isComposing &&
			codepointIndex >= m_compositionStart &&
			codepointIndex < m_compositionStart + m_compositionLength;
		// 前导字节定 UTF-8 序列长（与 DecodeFirstCodepoint 同语义）
		const unsigned char lead = static_cast<unsigned char>(m_text[byte]);
		const size_t sequenceLen = (lead & 0x80) == 0 ? 1
			: (lead & 0xE0) == 0xC0 ? 2
			: (lead & 0xF0) == 0xE0 ? 3 : 4;
		display += inComposition ? m_text.substr(byte, sequenceLen) : mask;
		byte += sequenceLen;
		++codepointIndex;
	}
	return display;
}

void TextBox::SetSize(int w, int h){

	// 9.5 R1 §4.8：基类改几何 → 重新保证光标可见（缩窗后光标越出可视区立即滚回，垂直/水平同时受益）
	Widget::SetSize(w, h);          // ★ Phase 41：基类已发「重绘 + 布局」两条通道
	EnsureCaretVisible();
	// scrollbar-placement-and-appearance △3：条摆位（视口空间，不受偏移）——★ v1.5 起四边**内缩**，见 LayoutScrollBar()
	LayoutScrollBar();
	SyncScrollBar();
	// ★ Phase 41（D41-F）：**删除原先这里的 Invalidate()**——基类已发，重复发会**逃过结算期抑制**
	//   （`Arrange` 期间每个 TextBox 一次无意义 InvalidateRect，违反 I41-3）。

}

// ── 焦点可见性 ──

void TextBox::OnFocusGained(){
	m_showCaret = true;
	AnimateFocusTo(ShowFocusRect() ? 1.0f : 0.0f);
	Invalidate();
	SyncTextInputCaret();   // 5.6 v1.0.3：获焦 → 懒创建系统 caret + 初始位置（双通道）
	// 8.5.1：获焦 → 启动光标闪烁定时器（平台层产生——TextBox 只提供 id/周期，不碰平台细节）
	if (Window* window = GetWindow()){
		window->GetPlatformWindow().StartTimer(kCaretBlinkTimer, kCaretBlinkMs);
	}
}

void TextBox::OnFocusLost(){
	m_showCaret = false;
	AnimateFocusTo(0.0f);
	Invalidate();
	// 5.6 v1.0.3：失焦 → 销毁系统 caret（IME 候选窗回默认——fail-safe）
	if (Window* window = GetWindow()){
		window->DestroyTextInputCaret();
		// 8.5.1：失焦 → 停止光标闪烁定时器（顺序 = 旧 OnFocusLost → 新 OnFocusGained，已核实 Window.cpp）
		window->GetPlatformWindow().StopTimer(kCaretBlinkTimer);
	}
}

void TextBox::OnShowFocusRectChanged(){
	AnimateFocusTo((HasFocus() && ShowFocusRect()) ? 1.0f : 0.0f);
}

void TextBox::AnimateFocusTo(float target){
	Window* window = GetWindow();
	if (std::fabs(target - m_displayedFocusAlpha) < 0.001f){
		m_displayedFocusAlpha = target;
		if (window != nullptr){
			window->GetAnimationManager().Cancel(m_focusAnimToken);
		}
		return;
	}
	if (window == nullptr){
		m_displayedFocusAlpha = target;
		return;
	}
	window->GetAnimationManager().Start(
		m_focusAnimToken,
		m_displayedFocusAlpha,
		target,
		std::chrono::milliseconds(kFocusTransitionMs),
		Easing::EaseOut,
		[this](float a){ m_displayedFocusAlpha = a; });
}

// ── 编辑操作（5.5.1.3：码点级编辑——UTF-8 变长不切字）──
// Invalidate 内嵌 = 职责契约：修改了可见状态 → 自身负责请求重绘（防职责泄漏；
// 不依赖平台重绘合并；批量编辑解耦归 Phase 7 两层结构）

void TextBox::InsertCodepoint(char32_t codepoint){
	if (m_readOnly)
		return;   // P1 只读门禁（JSON 预览防误改——编辑键/字符输入/程序调用全拦）
	PushUndoSnapshot();   // 8.5.3（C4）：一次用户可感知编辑 = 一次 Push（操作前完整状态）
	// 5.5.2：编辑操作自包含——有 Selection 先删选中区（IME 上屏/Ctrl+V/程序/脚本 全走这里）
	if (HasSelection())
		m_caret = DeleteSelection();   // DeleteSelection 内部已同步 m_caret + anchor
	const size_t byte = CodepointIndexToByteOffset(m_text, m_caret);
	m_text.insert(byte, EncodeUTF8(codepoint));
	++m_caret;
	ClearSelection();   // 5.5.2：插入后同步 anchor——否则产生幽灵选择（anchor=插入前caret, caret=+1）
	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5——TextBox 编辑/组合/Undo 直接改 m_text，不经 SetText）
	Invalidate();
	SyncTextInputCaret();   // 5.6 v1.0.3：光标位置变化 → 更新插入点
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动
	RaiseTextChanged();     // 7.5：编辑操作实际改文本 → 通知回调（D7：仅编辑操作触发）
}

// ── 8.5.1：多码点插入（粘贴/IME Commit/程序调用共用——正式编辑语义）──

void TextBox::InsertText(const std::string& text){
	if (m_readOnly)
		return;   // P1 只读门禁
	if (text.empty())
		return;   // 空串粘贴 = 空操作（不触发回调——D7 边界语义；也不产生 Undo 快照）
	PushUndoSnapshot();   // 8.5.3（C4）：粘贴/Enter 换行/程序插入——操作前状态
	// 有 Selection 先删选中区（与 InsertCodepoint 同构——粘贴覆盖选中区）
	const size_t insertAt = HasSelection() ? GetSelectionMin() : m_caret;
	if (HasSelection())
		DeleteSelection();   // 内部已同步 m_caret + anchor（min 处）
	m_caret = ReplaceTextRange(insertAt, insertAt, text);   // 纯模型操作（无副作用）
	ClearSelection();
	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5——TextBox 编辑/组合/Undo 直接改 m_text，不经 SetText）
	Invalidate();
	SyncTextInputCaret();
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动
	RaiseTextChanged();
}

// ── 8.5.1：纯文本模型区间替换（C8——InsertText 与 UpdateComposition 共享的底层操作）──

size_t TextBox::ReplaceTextRange(size_t startCp, size_t endCp, const std::string& replacement){
	// 无副作用：不 Invalidate/不 Sync/不 RaiseTextChanged——副作用由调用方按语义添加
	const size_t startByte = CodepointIndexToByteOffset(m_text, startCp);
	const size_t endByte   = CodepointIndexToByteOffset(m_text, endCp);
	m_text.erase(startByte, endByte - startByte);
	if (!replacement.empty())
		m_text.insert(startByte, replacement);
	return startCp + ByteOffsetToCodepointIndex(replacement, replacement.size());
}

void TextBox::DeleteBackward(){
	if (m_readOnly)
		return;   // P1 只读门禁
	// 8.5.3 重构（C4/D7）：空操作检查**前置**——无选区且头边界 = no-op（不产生无意义快照）
	if (!HasSelection() && m_caret == 0)
		return;
	PushUndoSnapshot();   // 8.5.3（C4）：删选中区或单字符——操作前状态
	// 5.5.2：有 Selection 删整个选中区（一次，非单字符）
	if (HasSelection()){
		m_caret = DeleteSelection();
		MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5）＋ Phase 38：行表键维 1
		Invalidate();
		SyncTextInputCaret();   // 5.6 v1.0.3：光标位置变化 → 更新插入点
		EnsureCaretVisible();   // 8.5.2：光标跟随滚动
		RaiseTextChanged();     // 7.5：删选中区 → 文本变化 → 通知
		return;
	}
	const size_t cur = CodepointIndexToByteOffset(m_text, m_caret);
	const size_t prev = CodepointIndexToByteOffset(m_text, m_caret - 1);
	m_text.erase(prev, cur - prev);               // 删前一个码点的字节区间
	--m_caret;
	ClearSelection();   // 5.5.2：删除后同步 anchor（防之前残留幽灵选择）
	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5——TextBox 编辑/组合/Undo 直接改 m_text，不经 SetText）
	Invalidate();
	SyncTextInputCaret();   // 5.6 v1.0.3：光标位置变化 → 更新插入点
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动
	RaiseTextChanged();     // 7.5：实际删字符 → 通知
}

void TextBox::DeleteForward(){
	if (m_readOnly)
		return;   // P1 只读门禁
	// 8.5.3 重构（C4/D7）：空操作检查**前置**——无选区且尾边界 = no-op（不产生无意义快照）
	if (!HasSelection() && m_caret >= GetCodepointCount())
		return;
	PushUndoSnapshot();   // 8.5.3（C4）：删选中区或单字符——操作前状态
	// 5.5.2：有 Selection 删整个选中区
	if (HasSelection()){
		m_caret = DeleteSelection();
		MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5）＋ Phase 38：行表键维 1
		Invalidate();
		SyncTextInputCaret();   // 5.6 v1.0.3：光标位置变化 → 更新插入点
		EnsureCaretVisible();   // 8.5.2：光标跟随滚动
		RaiseTextChanged();     // 7.5：删选中区 → 通知
		return;
	}
	const size_t cur = CodepointIndexToByteOffset(m_text, m_caret);
	const size_t next = CodepointIndexToByteOffset(m_text, m_caret + 1);
	m_text.erase(cur, next - cur);
	ClearSelection();   // 5.5.2：DeleteForward 光标不动但同步 anchor（防之前残留）
	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5——TextBox 编辑/组合/Undo 直接改 m_text，不经 SetText）
	Invalidate();
	SyncTextInputCaret();   // 5.6 v1.0.3：文本变化（光标可能越界）→ 更新插入点
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动
	RaiseTextChanged();     // 7.5：实际删字符 → 通知
}

void TextBox::MoveCaret(CaretDirection direction){
	const size_t count = GetCodepointCount();
	if (direction == CaretDirection::Left){
		if (m_caret > 0) --m_caret;
	}
	else{
		if (m_caret < count) ++m_caret;
	}
	ClearSelection();   // 5.5.2：先动 caret 再同步 anchor——顺序反了会产生"幽灵选择"（anchor=旧caret）
	Invalidate();
	SyncTextInputCaret();   // 5.6 v1.0.3：光标移动 → 更新插入点
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动（跨行移动）
}

void TextBox::MoveCaretToStart(){
	m_caret = 0;
	ClearSelection();   // 5.5.2：同上（先动后清）
	Invalidate();
	SyncTextInputCaret();   // 5.6 v1.0.3：光标移动 → 更新插入点
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动
}

void TextBox::MoveCaretToEnd(){
	m_caret = GetCodepointCount();
	ClearSelection();   // 5.5.2：同上（先动后清）
	Invalidate();
	SyncTextInputCaret();   // 5.6 v1.0.3：光标移动 → 更新插入点
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动（跳到末尾可能超出可视区）
}

size_t TextBox::GetCodepointCount() const{
	return ByteOffsetToCodepointIndex(m_text, m_text.size());
}

// ── 多行与滚动辅助（8.5.2；B4/B5——行缓存 + 滚动偏移 + 坐标定位）──

void TextBox::RecalculateLines(){

	// ★★ 键的动态三分量**一次采集**，命中判定与存键共用同一份
	//    （不得各算一次——折行宽依赖条显隐、条显隐依赖内容高、内容高依赖行数：两次采集之间可能变）
	TextMeasurer* measurer    = ResolveMeasurer();
	const bool    wrap        = WrapRequested() && measurer != nullptr;   // = IsWrapActive()，但不二次虚调用
	const bool    hasMeasurer = (measurer != nullptr);
	const float   wrapWidth   = wrap ? GetTextAreaWidth() : 0.0f;

	// ★ C29-10 手法：**入口每次判定**——不依赖任何 setter「记得清」（D38-E）
	if (m_linesValid && LineKeyMatches(wrapWidth, hasMeasurer))
		return;   // ★ 命中 ⇒ 零 FitText / 零 MeasureText / 零分配（T38-15 的反断言面）

	m_lines.clear();

	if (wrap){
		// ── 折行支：复用 Phase 29 引擎（D38-A ⓐ——复用而非重写：禁则/ kinsoku / 尾部空白裁剪
		//    三条语义在基类只有一份，副本必漂移）──
		// ★ 喂**显示串**（C38-4 / K9）：`EchoMode::Normal` 下 `BuildDisplayText()` 是 `return m_text;`
		//   = 一次串拷贝，只发生在**键未命中的重建**；键命中路径零拷贝零测量。
		// ★ 折行宽 = `GetTextAreaWidth()`（含常驻条槽让位）——条槽判据里含 `WrapRequested()`，
		//   而本分支的进入条件也含它 ⇒ 自指环的两端同真同假，唯一不动点（初设 §1.2 独立性证明）。
		m_lines = BuildTextLayout(*measurer, BuildDisplayText(), wrapWidth).lines;

		// ★ v1.1（D38-G 补全 · 写点 3）：折行态水平偏移**恒 0**。落在这里而不是只落在
		//   `EnsureCaretVisible` —— 后者不被 `SetWordWrap` / `SetSingleLine` 触发（全仓 25 个调用点
		//   无一在 setter 之后），从非折行态切过来时旧 offset 会残留 ⇒ 首帧 viewX = textX − 旧 offset
		//   ⇒ 整段折行文本左移且左侧被 clip 吃掉，直到用户敲键/点击才恢复。
		//   判据一变 ⇒ 键必变 ⇒ 必重建 ⇒ 必归零；且本函数在 OnPaint 的 viewX 之前 ⇒ 同帧生效。
		m_scrollOffsetX = 0.0f;
	}
	else{
		// ── 非折行支：单趟推进（Phase 39 R1——`\n` 扫描与码点计数同一趟）──
		// 每码点 O(1)：就地解码 + 按前导**声称**的长度步进 ⇒ 整体 O(N)（原：每码点两次 O(i) 换算 + 一次 substr）。
		// 行表口径与改前**逐位相同**：`\n` 不属任何一行（行末 `ownedEnd` = 该 `\n` 的码点索引）。
		// ★ 命名：`textSize`（全串长）≠ `DecodeCodepointAt` 的 `size`（剩余长度）——不同义，故不共用名字。
		const size_t textSize = m_text.size();
		const char* const data = m_text.data();
		size_t byte  = 0;   // 当前码点首字节偏移（★ 末段截断时**可越过 textSize**——与旧走的换算同形，刻意不钳制）
		size_t cp    = 0;   // 已消费码点数 == 当前码点索引
		size_t start = 0;   // 当前行首码点索引
		while (byte < textSize){
			char32_t ch = 0;
			const size_t len = DecodeCodepointAt(data + byte, textSize - byte, ch);   // 就地解码（不切子串）
			byte += len;
			if (ch == U'\n'){
				m_lines.push_back(TextLine{ start, cp - start, 0.0f, cp });   // `\n` 不属任何一行
				start = cp + 1;
			}
			++cp;
		}
		m_lines.push_back(TextLine{ start, cp - start, 0.0f, cp });           // 末段（可为空 = 尾部空行）
	}

	// ★ 空表兜底**必需**：原实现恒 `push_back(0)`（表永不为空）；漏掉本行则
	//   `LineIndexFromCodepoint` / `CaretIndexFromPosition` / `OnPaint` 的 `size() - 1` **下溢**。
	if (m_lines.empty())
		m_lines.push_back(TextLine{ 0, 0, 0.0f, 0 });

	LineKeySave(wrapWidth, hasMeasurer);
	m_linesValid = true;
}

// ── 10 维自比键（D38-E；C29-10 手法：显式列键、入口每次判定）──

bool TextBox::LineKeyMatches(float wrapWidth, bool hasMeasurer) const{

	// ★ dpi 算式与 `TextWidget.cpp` 的 wrap 指纹**逐字同**（`Widget` 上没有 `GetDpiScale()`）——
	//   两处必须同源，否则同一次 DPI 变更会让两个缓存一个命中一个失效。
	int dpi = 0;
	if (const Window* window = GetWindow())
		dpi = static_cast<int>(std::lround(static_cast<double>(window->GetDpiScale()) * 96.0));

	const Font& f = TextWidget::m_style.font.value;
	const bool activeSpans = SpansActiveForLayout();
	return m_linesRevision      == TextRevision()          // 维 1（取代旧失效布尔位的职责）
	    && m_linesDpi           == dpi                     // 维 5
	    && m_linesWrapWidth     == wrapWidth               // 维 6
	    && m_linesHasMeasurer   == hasMeasurer             // 维 7
	    && m_linesWrapRequested == WrapRequested()          // 维 8（含 `!m_singleLine` 分量）
	    && m_linesEcho          == m_echoMode              // 维 9
	    && m_linesComposing     == m_isComposing           // 维 10（三项：越序点见初设 C38-6）
	    && m_linesCompStart     == m_compositionStart
	    && m_linesCompLen       == m_compositionLength
	    && (!activeSpans || m_linesSpanRevision == StyledTextRevision()) // 维 11（Phase 44：样式版本自检）
	    && m_linesFont.size     == f.size                  // 维 2
	    && m_linesFont.family   == f.family                // 维 3
	    && m_linesFont.weight   == f.weight                // 维 4（Phase 36 K8-④ 同族账：漏加过一次）
	    && m_linesFont.italic   == f.italic;               // Phase 45 批一：斜体维
}

void TextBox::LineKeySave(float wrapWidth, bool hasMeasurer){

	int dpi = 0;
	if (const Window* window = GetWindow())
		dpi = static_cast<int>(std::lround(static_cast<double>(window->GetDpiScale()) * 96.0));

	m_linesRevision      = TextRevision();
	m_linesDpi           = dpi;
	m_linesWrapWidth     = wrapWidth;
	m_linesHasMeasurer   = hasMeasurer;
	m_linesWrapRequested = WrapRequested();
	m_linesEcho          = m_echoMode;
	m_linesComposing     = m_isComposing;
	m_linesCompStart     = m_compositionStart;
	m_linesCompLen       = m_compositionLength;
	const bool activeSpans = SpansActiveForLayout();
	if (activeSpans)
	{
		m_linesSpanRevision = StyledTextRevision();
	}
	m_linesFont          = TextWidget::m_style.font.value;
}

// ── Phase 40：表身份（echo + 组合三维，D40-C）────────────────────────────

TextWidget::ByteMapKey TextBox::CurrentByteMapKey() const{

	// ★ `m_echoMode` / `m_isComposing` / `m_composition*` 均为 private（`TextBox.h` 的 private 区）——
	//   本函数是成员函数可直接读；`ByteMapKey` 是基类 protected 嵌套类型，名字在派生类内可见。
	//   ★ 这四项决定**显示串**的字节：echo ⇒ 每码点换成 U+2022（3 字节）；组合区间 ⇒ 保留原文。
	//     font / dpi / 折行宽只影响**宽度**，不进键（D40-C）。
	return ByteMapKey{ TextRevision(),
	                   static_cast<int>(m_echoMode),
	                   m_isComposing, m_compositionStart, m_compositionLength };

}

bool TextBox::IsWrapActive() const{
	// ★ 不含 GetWindow()（无头可折行——正是无头测试能验折行的原因）
	// ★ 不含「折行宽 > 0」（D38-D：含它则窄带内 preferred 落回基类 wrap 支、宽度棘轮照旧）
	return WrapRequested() && ResolveMeasurer() != nullptr;
}

size_t TextBox::LineIndexFromCodepoint(size_t cp) const{
	if (m_lines.empty())
		return 0;
	// 线性/二分：找最后一个 `m_lines[i].startCp <= cp`（行起始 ≤ 光标）
	// ★ 二分前提（startCp 严格递增）不破：软行 `ownedEnd == startCp(i+1)`、硬行 `+1`、空行取自身
	size_t lo = 0;
	size_t hi = m_lines.size() - 1;
	while (lo < hi){
		const size_t mid = lo + (hi - lo + 1) / 2;   // 上取整——偏向右侧
		if (m_lines[mid].startCp <= cp)
			lo = mid;
		else
			hi = mid - 1;
	}
	return lo;
}

std::pair<size_t, size_t> TextBox::LineRange(size_t lineIndex) const{
	// ★ 归属口径（D38-E / A-15）：`ownedEnd` 直取——**不再由下一行起点反推、`−1` 退场**。
	//   四态契约见头文件声明处；软行尾的分隔空格因此**可点、可选、可被 Left/Right 跨过**。
	const TextLine& line = m_lines[lineIndex];
	return { line.startCp, line.ownedEnd };
}

std::pair<size_t, size_t> TextBox::LineDrawRange(size_t lineIndex) const{
	// ★ 裁剪口径：本行**实际发射**的文本（软断点行尾空格不进命令——与 `Label` 侧同口径）。
	//   唯一消费者 = OnPaint 的行文本 DrawText（C38-1）；把它与 LineRange 分开，是「画什么」
	//   与「谁的可达区间」两件事本来就不同，而不是为了省一次裁剪。
	const TextLine& line = m_lines[lineIndex];
	return { line.startCp, line.startCp + line.cpCount };
}

float TextBox::GetLineHeight() const{
	// 全系统唯一行高来源（8.5.2 固定行高契约——不支持逐行字体，Y/lineH 成立）
	// 空文本兜底：MeasureText("") 返回 {0,0}，LineHeight 提供精确行高
	// const 方法内 GetWindow() 返回 const Window*——GetTextMeasurer 非 const，只读测量经 const_cast
	if (Window* window = const_cast<Window*>(GetWindow())) {
		TextMeasurer& measurer = window->GetTextMeasurer();
		return measurer.LineHeight(EffectiveLineBoxFont(measurer));
	}
	return 16.0f;   // 无窗口（测试环境）兜底固定行高
}

float TextBox::GetBottomOverhang() const{
	if (Window* window = const_cast<Window*>(GetWindow())) {
		return EffectiveBottomOverhang(window->GetTextMeasurer());
	}
	return 0.0f;
}

float TextBox::GetTextLeftInset() const{
	// 文本实际绘制起点 X（单一来源——OnPaint textX / CaretIndexFromPosition innerX 同源防漂移）
	// 9.6 收尾方案 B：padding = 样式内边距（常驻布局属性，默认 0）——**不再随焦点变化**
	//（旧语义「焦点内缩」会让焦点切换时文本/可视区/滚动上限/点击定位整体位移 2px）
	return m_style.padding.value;
}

float TextBox::GetTextTopInset() const{

	// ★★ Top 快路径：**不碰行表** —— A1「逐位不变」的结构性保证（D37-C）。
	//    不是「算出来恰好相等」，而是根本没有计算；同时使行数时序风险在默认路径上归零。
	if (m_style.verticalAlign.value == VerticalAlignment::Top)
		return m_style.padding.value;

	// Center：行缓存自查（兜底——正常路径三个调用点均已在重算之后，见 OnPaint/CalculateCaretPosition/CaretIndexFromPosition）
	const_cast<TextBox*>(this)->RecalculateLines();   // 键守卫在体内：命中 ⇒ 零测量返回

	const float lineH = GetLineHeight();
	// 内容高的唯一真相源 = 行缓存 × 行高 + 下伸溢出余量（与 GetMaxScrollOffset 同源）
	const float contentH = static_cast<float>(m_lines.size()) * lineH + GetBottomOverhang();
	// ★ max(0, ·)：内容超屏（含 A < 0 的负文本区）⇒ 偏移归零 ⇒ 与改前逐位同（C37-1 不变量 2）
	const float offset = (std::max)(0.0f, (GetTextAreaHeight() - contentH) / 2.0f);
	return m_style.padding.value + offset;

}

float TextBox::GetTextAreaHeight() const{
	// 垂直可视文本区 = 控件高 − 内边距×2（与 GetTextAreaWidth 对称；内边距常驻不随焦点变化）
	return static_cast<float>(GetHeight()) - m_style.padding.value * 2.0f;
}

float TextBox::GetMaxScrollOffset() const{
	// 内容总高 = 行数 × 固定行高 + 末行下伸溢出余量（含最后一行完整字形下伸部）
	const float contentHeight = static_cast<float>(m_lines.size()) * GetLineHeight() + GetBottomOverhang();
	const float viewportHeight = GetTextAreaHeight();
	return (std::max)(0.0f, contentHeight - viewportHeight);
}

void TextBox::EnsureCaretVisible(){
	// 行表重建（键守卫：命中即返回）。★ Phase 38 起**无条件**调用——旧失效布尔位已退役，
	// 「该不该重建」由 10 维键回答；漏一次不会读到旧表（键会强制重建），代价只是一次键比对。
	RecalculateLines();   // 键守卫在体内：命中 ⇒ 零测量返回
	// ★★ 单行语义 = 无纵向滚动（同 OnMouseWheel 的单行闸——C-VIS 同族问题：GL 模式 MSYH 行盒
	//    高于单行视口时，光标跟随会把 scrollOffsetY 推到 > 0 ⇒ 文字"莫名其妙下偏"）。
	//    单行的光标恒在 line 0 ⇒ 纵向偏移恒 0；横向（宽文本）滚动语义保留。
	if (m_singleLine){
		m_scrollOffsetY = 0.0f;
	}
	else{
		// 光标跟随滚动（上/下边界语义——8.5.2 基础设施，编辑/光标移动统一调用）
		const float lineH = GetLineHeight();
		const float caretTop = static_cast<float>(LineIndexFromCodepoint(m_caret)) * lineH;
		const float caretBottom = caretTop + lineH;
		const float viewportTop = m_scrollOffsetY;
		const float viewportBottom = m_scrollOffsetY + GetTextAreaHeight();
		if (caretTop < viewportTop)
			m_scrollOffsetY = caretTop;   // 上边界：滚到光标顶
		else if (caretBottom > viewportBottom)
			m_scrollOffsetY = caretBottom - GetTextAreaHeight();   // 下边界：滚到光标底
		m_scrollOffsetY = (std::clamp)(m_scrollOffsetY, 0.0f, GetMaxScrollOffset());
	}
	m_targetScrollOffsetY = m_scrollOffsetY;
	if (Window* window = GetWindow()){
		window->GetAnimationManager().Cancel(m_scrollAnimTokenY);
	}

	// 9.5 R1 横向（跟手模式——光标驱动，无上限；与垂直边界同构）
	// caretX = 行内前缀宽（逻辑 x，相对文本起点——与 CalculateCaretPosition 同源测量）
	// P1 echo：掩码时按显示串测宽（光标对齐 `•`）——码点索引 1:1 映射安全
	// ★★ Phase 38（D38-G 写点 2）：折行期**恒 0**——横向滚动与折行互斥（折行后每行都在可视宽内，
	//   而「悬挂闭标点」是唯一例外；给悬挂尾开横向滚动会让整段文本漂移，代价远大于收益）。
	//   四个读点（光标 clamp / 点击 innerX / 重置目标列 / OnPaint viewX）零改动——它们读的是同一个字段。
	if (IsWrapActive()){
		m_scrollOffsetX = 0.0f;
	}
	else if (Window* window = GetWindow()){
		const size_t lineIndex = LineIndexFromCodepoint(m_caret);
		const std::string display = BuildDisplayText();
		const size_t startByte = CodepointIndexToByteOffset(display, m_lines[lineIndex].startCp);
		const size_t caretByte = CodepointIndexToByteOffset(display, m_caret);
		const float prefixWidth = window->GetTextMeasurer().MeasureText(
			TextWidget::m_style.font.value, display.substr(startByte, caretByte - startByte)).width;
		m_scrollOffsetX = ClampScrollOffsetX(m_scrollOffsetX, prefixWidth, GetTextAreaWidth());
	}

	// scrollbar-placement-and-appearance：光标跟随滚动改了 offset → 条即刻跟随（T7；守卫在 SyncScrollBar 内）
	SyncScrollBar();
}

float TextBox::ClampScrollOffsetX(float current, float caretX, float viewWidth){

	// 跟手模式偏移规则（纯数学——S7/S8 无窗口直测）：
	// 光标越右缘 → 滚到光标右；越左缘 → 滚到光标左；否则保持；clamp ≥ 0（右界由光标驱动天然受限）
	if (caretX < current)
		return (std::max)(0.0f, caretX);
	if (caretX > current + viewWidth)
		return caretX - viewWidth;
	return current;
}

// ── 垂直滚动条摆位（scrollbar-placement-and-appearance △3；★ v1.5 起四边内缩）──

void TextBox::LayoutScrollBar(){

	if (m_vBar == nullptr){
		return;   // 防御：条未就位（构造期 / 异常路径）
	}

	// 内缩 = max(padding, 2px)：既与文本区的 padding **对称**，又保证 padding = 0 时也不贴边、
	// 不压 TextBox 的 1px 边框环与圆角（v1.5 用户反馈：条贴右 + 满高会把右边和上下的框遮住）
	const int inset = static_cast<int>(ScrollBarInset(m_style.padding.value));
	const int barH  = (std::max)(0, GetHeight() - inset * 2);   // 退化保护：控件过矮时高度钳 0（0 高不参与命中）
	m_vBar->SetSize(m_vBar->GetThickness(), barH);
	m_vBar->SetPosition(GetWidth() - m_vBar->GetThickness() - inset, inset);

}

void TextBox::SyncScrollBar(){

	if (m_vBar == nullptr)
		return;   // 防御：条未就位（构造期/异常路径）

	// 行表重建（键守卫）——GetMaxScrollOffset 依赖 m_lines；与 OnMouseWheel/EnsureCaretVisible 同契约
	RecalculateLines();   // 键守卫在体内：命中 ⇒ 零测量返回

	// 判据（D2/D3）：多行 且 内容高 > 视口高——与 ScrollView::SyncBars（:289）同一口径
	const bool  need          = !m_singleLine && GetMaxScrollOffset() > 0.0f;
	const int   contentExtent = static_cast<int>(GetMaxScrollOffset() + GetTextAreaHeight());   // R3：内容**总高**
	const int   viewportExtent = static_cast<int>(GetTextAreaHeight());
	const int   offset        = static_cast<int>(m_scrollOffsetY);   // D6：int 化仅限 UI 层，TextBox 内部精度不变

	// ★★ C-2 值变化守卫——**这是正确性要求、不是优化**：
	// 本方法在 OnPaint 起始被每帧调用，而 ScrollBar::SetRange 无同值守卫且无条件 Invalidate()
	// ⇒ 无守卫将每帧请求重绘（自激励重绘循环）。四项全同 ⇒ 直接返回。
	if (m_barSyncValid
		&& m_barSyncNeed == need
		&& m_barSyncContentExtent == contentExtent
		&& m_barSyncViewportExtent == viewportExtent
		&& m_barSyncOffset == offset){
		return;
	}

	m_barSyncValid         = true;
	m_barSyncNeed          = need;
	m_barSyncContentExtent = contentExtent;
	m_barSyncViewportExtent = viewportExtent;
	m_barSyncOffset        = offset;

	m_vBar->SetVisible(need);                        // 不可见 ⇒ 不参与 HitTest（Widget.cpp:117 既有语义）
	m_vBar->SetRange(contentExtent, viewportExtent);
	m_vBar->SetOffset(offset);                       // 外部驱动入口（不回调——K10）

}

void TextBox::OnMouseWheel(const MouseWheelEvent& event){
	// ★★ 单行语义 = **无纵向滚动**（Phase 26 用户实测：GL 模式下行盒高于视口时单行框可被滚轮
	//    滚动——单行输入没有"第二行"可滚，纵向滚动语义不成立）⇒ 直接吞掉滚轮事件。
	if (m_singleLine)
		return;

	// 行表重建（键守卫）——GetMaxScrollOffset 依赖 m_lines，同 EnsureCaretVisible 契约
	RecalculateLines();   // 键守卫在体内：命中 ⇒ 零测量返回
	// 滚轮：向上（delta>0）内容上移（scrollOffsetY 减小）——自然方向
	const float nextTarget = (std::clamp)(
		m_targetScrollOffsetY - static_cast<float>(event.GetDelta()) / 120.0f * kScrollLinePx,
		0.0f,
		GetMaxScrollOffset());
	AnimateScrollYTo(nextTarget);
}

void TextBox::AnimateScrollYTo(float targetY){
	m_targetScrollOffsetY = (std::clamp)(targetY, 0.0f, GetMaxScrollOffset());

	Window* window = GetWindow();
	if (window == nullptr){
		m_scrollOffsetY = m_targetScrollOffsetY;
		Invalidate();
		SyncTextInputCaret();   // 5.6 债务兑现：候选窗位置与滚动联动
		SyncScrollBar();        // scrollbar-placement-and-appearance：滚轮改 offset → 条即刻跟随（T5）
		return;
	}

	if (std::fabs(m_targetScrollOffsetY - m_scrollOffsetY) < 0.01f){
		m_scrollOffsetY = m_targetScrollOffsetY;
		window->GetAnimationManager().Cancel(m_scrollAnimTokenY);
		return;
	}

	window->GetAnimationManager().Start(
		m_scrollAnimTokenY,
		m_scrollOffsetY,
		m_targetScrollOffsetY,
		std::chrono::milliseconds(kSmoothScrollDurationMs),
		Easing::EaseOut,
		[this](float v){
			m_scrollOffsetY = (std::clamp)(v, 0.0f, GetMaxScrollOffset());
			SyncTextInputCaret();
			SyncScrollBar();
		});
}

// ── 光标几何（5.6 提取：与点击定位同源——CalculateTextPosition 单一入口）──

float TextBox::GetTextAreaWidth() const noexcept{
	// 可视宽度 = 控件宽 − 内边距×2（提取为共享辅助：文本裁切/Selection 高亮/光标 三处共用，
	// 改一处不漂移）——9.6 收尾方案 B：内边距常驻，不再随焦点变化
	float width = static_cast<float>(GetWidth()) - m_style.padding.value * 2.0f;
	// scrollbar-placement-and-appearance △5：条**可见**时文本区让位（单点改动 ⇒ 绘制裁切 / 光标 / 点击 / 拖选自动跟随）。
	// ★ v1.5：让位量 = 条厚 **+ 条的内缩**——条不再贴边，内缩那一段也必须让出来。
	// ★★ Phase 38（D38-C）：折行**请求**态即常驻留槽（不看 IsVisible）——自指环由此摘除：
	//   本表达式的输入集 = {GetWidth, padding, barThickness, WrapRequested()}，
	//   **不含 barVisible、不含行数 n** ⇒ 「折行宽依赖内容高、内容高依赖行数、行数依赖折行宽」
	//   这条环被切断，唯一平凡不动点（初设 §1.2 独立性证明）。
	// ★ 让位量约束的是**布局宽**（折行宽 / 光标 clamp 宽），**不是 clip**——悬挂尾进槽是
	//   D38-I 的**有意**行为；且默认主题轨道 alpha = 0 ⇒ 条盖不住文本，只有滑块会压住与之重叠的一段。
	if (m_vBar != nullptr && (m_vBar->IsVisible() || WrapRequested())){
		width -= static_cast<float>(m_vBar->GetThickness()) + ScrollBarInset(m_style.padding.value);
	}
	return width;
}

Point TextBox::CalculateCaretPosition(TextMeasurer& measurer) const{
	// 8.5.2 多行版：行号定 y（- scrollOffsetY），行内前缀定 x——与绘制/点击定位同源
	// 全系统统一 GetLineHeight()（不用整段文本 MeasureText 高度——那是多行总高非行高，GPT 修正）
	const_cast<TextBox*>(this)->RecalculateLines();   // 键守卫在体内（const_cast 先例：中心对齐路径需重排）
	// P1 echo：掩码时按显示串测宽（光标/IME 锚点对齐 `•`——码点索引 1:1 映射安全）
	const std::string display = BuildDisplayText();
	const size_t lineIndex = LineIndexFromCodepoint(m_caret);
	const size_t startByte = CodepointIndexToByteOffset(display, m_lines[lineIndex].startCp);
	const size_t caretByte = CodepointIndexToByteOffset(display, m_caret);
	const float lineH = GetLineHeight();
	const Size prefixSize = measurer.MeasureText(TextWidget::m_style.font.value, display.substr(startByte, caretByte - startByte));
	// 9.5 R1 横向：逻辑 x − 滚动偏移（不再 min clamp 钉右缘——超长行光标可滚出可视区，
	// 由 EnsureCaretVisible 跟手滚动维护可见性；IME 候选窗经 GetCaretClientGeometry 自动联动）
	// 双界防御（2026-08-27 重做合并）：
	// ① 下界 max(0, ...)——scrollOffsetX > prefixWidth 失配时不画进左聚焦框/控件外
	// ② 上界 clamp(可视宽 − 光标宽)——光标右边缘 ≤ 背景区右缘，不压聚焦框右边框环（原上界=可视宽会压环）
	const float maxCaretX = (std::max)(0.0f, GetTextAreaWidth() - m_style.caretWidth.value);
	const float caretX = (std::clamp)(prefixSize.width - m_scrollOffsetX, 0.0f, maxCaretX);
	const float caretY = static_cast<float>(lineIndex) * lineH - m_scrollOffsetY;
	// 返回光标顶部（系统 caret 语义 = caret 左上角）；float 直传（Point 成员 float——narrowing 隐患）
	// Y 与 X **各自**单一来源：X 恒 GetTextLeftInset（= padding），Y 恒 GetTextTopInset（含居中）——★ Phase 37 △8
	// ★ 禁止把两者合并回一个函数——那正是 Phase 37 前「padding 三耦合」的根因（N1）
	return Point{ GetTextLeftInset() + caretX, GetTextTopInset() + caretY };
}

CaretGeometry TextBox::GetCaretClientGeometry(){
	// 客户区绝对坐标 = 控件绝对位置 + 光标相对控件位置（同一 CalculateCaretPosition 变换链）
	const Point abs = GetAbsolutePosition();
	TextMeasurer& measurer = GetWindow()->GetTextMeasurer();
	const Point local = CalculateCaretPosition(measurer);
	// 光标尺寸：宽 m_style.caretWidth.value（与 OnPaint 竖线同源）+ 高 GetLineHeight()（8.5.2 统一行高来源）
	return CaretGeometry{
		Rect{ abs.x + local.x, abs.y + local.y, m_style.caretWidth.value, GetLineHeight() },
		m_showCaret   // 逻辑可见性：焦点显示 / 失焦隐藏（false → 平台层 HideCaret）
	};
}

void TextBox::SyncTextInputCaret(){
	// 5.6 v1.0.3：光标变动 → 更新系统 caret + ImmSetCompositionWindow 双通道
	// （测量经 Window——GetCaretClientGeometry 与点击定位同源；失焦走 DestroyTextInputCaret）
	if (Window* window = GetWindow()){
		window->UpdateTextInputCaret(GetCaretClientGeometry());
	}
}

// ── Selection 辅助（5.5.2；anchor + caret 模型——Selection 扩张/收缩的核心）──

bool TextBox::HasSelection() const noexcept{
	return m_selectionAnchor != m_caret;
}

size_t TextBox::GetSelectionMin() const noexcept{
	return (std::min)(m_selectionAnchor, m_caret);
}

size_t TextBox::GetSelectionMax() const noexcept{
	return (std::max)(m_selectionAnchor, m_caret);
}

size_t TextBox::DeleteSelection(){
	const size_t minCp = GetSelectionMin();
	const size_t maxCp = GetSelectionMax();
	const size_t minByte = CodepointIndexToByteOffset(m_text, minCp);
	const size_t maxByte = CodepointIndexToByteOffset(m_text, maxCp);
	m_text.erase(minByte, maxByte - minByte);
	// 5.5.2 时序修复：内部直接设好新光标并同步 anchor——返回前 caret 已是最终值，
	// 调用方 `m_caret = DeleteSelection()` 冗余但无害；避免"调用方赋值后 anchor 仍是删前值"产生幽灵选择
	m_caret = minCp;
	m_selectionAnchor = m_caret;
	return minCp;   // 新光标 = 删除起始处
}

void TextBox::ClearSelection() noexcept{
	m_selectionAnchor = m_caret;   // 锚点无效化（anchor == caret = 无选择）
}

// ── 选择查询（7.2 新增）──────────────────────────────

std::optional<TextBox::SelectionRange> TextBox::GetSelection() const {
	if (m_selectionAnchor == m_caret) {
		return std::nullopt;
	}
	return SelectionRange{
		(std::min)(m_selectionAnchor, m_caret),
		(std::max)(m_selectionAnchor, m_caret)
	};
}

// ── 点击定位算法（8.5.2 多行版：替代 5.5.1.4 单行 CaretIndexFromX——B9）──

size_t TextBox::CaretIndexFromPosition(Point localPos){
	if (m_text.empty())
		return 0;
	RecalculateLines();   // 键守卫在体内：命中 ⇒ 零测量返回
	// 1. Y 定行：可视 Y − **Y 原点**（含居中） + scrollOffsetY → 逻辑 Y → 行号——★ Phase 37 △9
	//（Y 映射契约：任意 Y → 最近有效文本行；与 X 的 innerX = localPos.x − inset 同源对称）
	// ★ 必须与绘制/光标用同一个 Y 原点，否则「画居中了、点还算顶部」（A4-2/A4-3 的判别对象）
	const float lineH = GetLineHeight();
	const int logicalLine = (std::max)(0,
		static_cast<int>((localPos.y - GetTextTopInset() + m_scrollOffsetY) / lineH));
	const size_t lineIndex = (std::min)(static_cast<size_t>(logicalLine), m_lines.size() - 1);
	// 2. X 定行内（提取的辅助——CaretIndexFromLineX 与 Up/Down 跨行共用，防漂移）
	// 9.5 R1：点击可视位置 → 逻辑 x = 可视 x + 滚动偏移（横向滚动后点击定位跟手）
	const float innerX = localPos.x - GetTextLeftInset() + m_scrollOffsetX;
	return CaretIndexFromLineX(lineIndex, innerX);
}

size_t TextBox::CaretIndexFromLineX(size_t lineIndex, float innerX) const{
	// 行内线性扫描 + 前缀测量（O(行长) 次测量——★ Phase 40 后换算不再乘 O(行长)，见下）
	// P1 echo：掩码时按显示串测量（点击定位对齐 `•`——码点索引 1:1 映射安全）
	const std::string display = BuildDisplayText();
	// ★ Phase 40（K9）：按显示串建/复用偏移表——原先本函数是 O(行长²)：
	//   循环里每次 `CodepointIndexToByteOffset(lineText, i)` 都从头数一遍。
	EnsureCpByteOffsets(display);
	const auto [lineStartCp, lineEndCp] = LineRange(lineIndex);
	const size_t startByte = ByteOffsetAt(lineStartCp);
	const size_t endByte   = ByteOffsetAt(lineEndCp);
	const std::string lineText = display.substr(startByte, endByte - startByte);
	size_t lineInnerCp = 0;
	// ★ O(1) 码点数（原为 `ByteOffsetToCodepointIndex(lineText, lineText.size())`，O(行内)）：
	//   切片边界 [startByte, endByte) 恰是表项边界 ⇒ 码点数 = 钳制后的索引差。
	//   钳制是必要的：末段截断时 `endByte` 越过 `display.size()`、`substr` 会被截短，
	//   此时末项对应的索引就是表的码点上限（`offsetLastCp`），做差才与旧式逐位等价。
	const size_t offsetLastCp = m_cpByteOffsets.empty() ? 0 : m_cpByteOffsets.size() - 1;
	const size_t lineCpCount  = (std::min)(lineEndCp, offsetLastCp) - (std::min)(lineStartCp, offsetLastCp);
	// 无窗口（测试环境）跳过测量 → 返回行起始（行内 X 定位需最小窗口集成测试——同 F19b/F20b 债务）
	if (!lineText.empty() && GetWindow() != nullptr){
		// const 方法内 GetWindow() 返回 const Window*——GetTextMeasurer 非 const，只读测量经 const_cast（同 GetLineHeight）
		TextMeasurer& measurer = const_cast<Window*>(GetWindow())->GetTextMeasurer();
		for (size_t i = 0; i < lineCpCount; ++i){
			// ★ Phase 40：表项差 = 相对 `lineText` 的字节偏移（O(1)；`ByteOffsetAt` 内含钳制）
			const size_t byte = ByteOffsetAt(lineStartCp + i + 1) - startByte;
			const Size prefix = measurer.MeasureText(TextWidget::m_style.font.value, lineText.substr(0, byte));
			if (innerX <= prefix.width){
				// 落在第 i 个码点区间：中点判断四舍五入（左半 → i，右半 → i+1）
				const Size prevPrefix = (i == 0) ? Size{}
					: measurer.MeasureText(TextWidget::m_style.font.value, lineText.substr(0, ByteOffsetAt(lineStartCp + i) - startByte));
				const float charWidth = prefix.width - prevPrefix.width;
				lineInnerCp = (innerX >= prevPrefix.width + charWidth / 2.0f) ? i + 1 : i;
				break;
			}
			lineInnerCp = i + 1;   // 未 break → 点在行尾
		}
	}
	return lineStartCp + lineInnerCp;   // 全局码点索引 = 行起始 + 行内
}

void TextBox::ResetPreferredColumn(){
	// 目标列 = 当前光标行内前缀宽（逻辑 x，相对文本起点——§4.6 坐标契约）
	// CaretIndexFromLineX 输入语义 = 相对文本起点的 X：可视 x − inset + scrollOffsetX = 逻辑前缀宽
	// （横向滚动后 Up/Down 跨行保持列不随滚动漂移；顺带修正既有 inset 小偏差）
	if (Window* window = GetWindow())
		m_preferredColumn = CalculateCaretPosition(window->GetTextMeasurer()).x
			- GetTextLeftInset() + m_scrollOffsetX;
	else
		m_preferredColumn = 0.0f;   // 无窗口（测试）兜底
}

// ── 双击选词（8.5.2；B7/C5——code point 级：word 整词 / non-word 单码点）──

std::pair<size_t, size_t> TextBox::GetWordBounds(size_t clickIndex) const{
	const size_t count = GetCodepointCount();
	if (count == 0)
		return { 0, 0 };
	if (clickIndex >= count)
		clickIndex = count - 1;   // 点击末尾 → clamp 到最后一个字符
	const auto IsWordChar = [](char32_t cp){
		// 英文词字符 = ASCII 字母/数字；其余（空格/标点/中文/Emoji/\n）→ non-word
		return (cp >= U'a' && cp <= U'z') || (cp >= U'A' && cp <= U'Z') || (cp >= U'0' && cp <= U'9');
	};
	// 点击字符本身是否 word——决定扩展方向（non-word → 单码点，行为锁死 GPT）
	const size_t clickByte = CodepointIndexToByteOffset(m_text, clickIndex);
	const size_t clickNextByte = CodepointIndexToByteOffset(m_text, clickIndex + 1);
	const char32_t clickCp = DecodeFirstCodepoint(m_text.substr(clickByte, clickNextByte - clickByte));
	if (!IsWordChar(clickCp))
		return { clickIndex, clickIndex + 1 };   // non-word → 选中该单个 code point
	// word 字符：向前/向后扩展到 word 边界
	size_t start = clickIndex;
	while (start > 0){
		const size_t prevByte = CodepointIndexToByteOffset(m_text, start - 1);
		const size_t curByte  = CodepointIndexToByteOffset(m_text, start);
		const char32_t prevCp = DecodeFirstCodepoint(m_text.substr(prevByte, curByte - prevByte));
		if (!IsWordChar(prevCp)) break;
		--start;
	}
	size_t end = clickIndex;
	while (end < count){
		const size_t curByte  = CodepointIndexToByteOffset(m_text, end);
		const size_t nextByte = CodepointIndexToByteOffset(m_text, end + 1);
		const char32_t curCp = DecodeFirstCodepoint(m_text.substr(curByte, nextByte - curByte));
		if (!IsWordChar(curCp)) break;
		++end;
	}
	return { start, end };
}

// ── 纯数据访问 ──

size_t TextBox::GetCaret() const noexcept{
	return m_caret;
}

// ── 回调通知（7.5：D4 三段式——RaiseTextChanged 内部先虚方法后回调，彼此独立）──

void TextBox::RaiseTextChanged(){

	OnTextChanged(m_text);            // ① 虚方法（子类可 override 扩展）

	if (m_onTextChanged)              // ② 回调（独立通道，override 无法吞掉）

		m_onTextChanged(m_text);

}

void TextBox::OnTextChanged(const std::string& /*text*/){}

void TextBox::SetOnTextChanged(TextChangedCallback callback){

	m_onTextChanged = std::move(callback);

}

// ── 8.5.1：IME Composition（模型 B——覆盖 m_text 临时区间；C7：Update ≠ Commit）──

void TextBox::UpdateComposition(const std::string& compositionText){
	if (m_readOnly)
		return;   // P1 只读门禁（只读框不参与 IME 组合）
	if (!m_isComposing){
		// 首次：组合开始——标记起点 + Push 一次快照（C3：一次组合 = 一次 Undo 单元）
		m_isComposing = true;
		m_compositionStart = m_caret;
		if (!compositionText.empty()){
			PushUndoSnapshot();   // 组合开始前状态（Ctrl+Z 一次撤销整个组合；Commit 不再 Push）
			m_compositionPushedUndo = true;
		}
	}
	// 替换组合区间（模型 B：m_text 含组合串；ReplaceTextRange 无副作用——不触发 TextChanged）
	m_caret = ReplaceTextRange(
		m_compositionStart, m_compositionStart + m_compositionLength, compositionText);
	m_compositionLength = ByteOffsetToCodepointIndex(compositionText, compositionText.size());
	m_compositionText = compositionText;
	m_compositionCaret = m_compositionLength;   // C9：8.5.1 固定组合末尾
	ClearSelection();
	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5——TextBox 编辑/组合/Undo 直接改 m_text，不经 SetText）
	Invalidate();              // 视觉更新（临时编辑也需重绘）
	SyncTextInputCaret();
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动
	// ⚠️ 不 RaiseTextChanged（C8：Composition Update ≠ 正式编辑；空串 = 组合中无内容，组合仍在）
}

void TextBox::CommitComposition(const std::string& resultText){
	if (m_readOnly)
		return;   // P1 只读门禁（只读框不参与 IME——组合已被 UpdateComposition 拒绝，此处防御）
	if (!m_isComposing){
		// ★ #86：IME「无组合直插」——结果文本没有任何组合区间可以替换。
		// 典型形态 = 中文模式下的全角标点（，。）与部分输入法的「直出」：不进组合、直接出结果。
		// 修复前按 F8「无组合 ⇒ no-op」的 fail-safe 整体丢弃 ⇒ 字符静默消失（可用性阻断）。
		// 判据收窄为「**无组合 ∧ 结果为空** ⇒ no-op」：空结果 + 无组合 = 确实没有内容（fail-safe 本意）；
		// 有结果 + 无组合 = 一段正式输入 ⇒ 与字符输入同语义（进 Undo、RaiseTextChanged、光标跟随）。
		if (resultText.empty())
			return;
		InsertText(resultText);
		return;
	}
	// 组合区间 → resultText（正式文本）；清组合标记（C12：空串 = 合法空结果提交）
	m_caret = ReplaceTextRange(
		m_compositionStart, m_compositionStart + m_compositionLength, resultText);
	m_isComposing = false;
	m_compositionText.clear();
	m_compositionLength = 0;
	m_compositionStart = m_caret;   // 组合结束光标 = 结果末尾
	m_compositionCaret = 0;
	ClearSelection();
	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5——TextBox 编辑/组合/Undo 直接改 m_text，不经 SetText）
	Invalidate();
	SyncTextInputCaret();
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动
	RaiseTextChanged();   // ✅ Commit = 正式编辑（C3：进 Undo 历史——快照在组合开始时已 Push）
	// ⚠️ 不 PushUndoSnapshot——组合开始前已 Push（Ctrl+Z 一次撤销整个组合，C3）
}

void TextBox::CancelComposition(){

	if (!m_isComposing)
		return;
	if (m_compositionPushedUndo && !m_undoStack.empty()){
		// 🔴 v1.1（GPT）：组合串已内嵌 m_text（模型 B）——仅弹栈会残留拼音占位。
		// 正确语义 = 恢复组合开始前快照（正文/光标/选区/滚动整体回滚），且不产生 redo 条目。
		// Cancel vs Undo：恢复✅ / 移除快照✅ / 进 Redo❌（取消不是编辑操作）。
		const UndoSnapshot snapshot = m_undoStack.back();
		m_undoStack.pop_back();
		RestoreSnapshot(snapshot);
		m_compositionPushedUndo = false;
		m_isComposing = false;
		m_compositionText.clear();
		m_compositionLength = 0;
		m_compositionCaret = 0;
		return;   // 状态已完全恢复——跳过原擦除逻辑
	}
	// 未 Push 过的组合（首帧即空串组合——无实际文本变化）：走原擦除占位兜底
	m_caret = m_compositionStart;
	ReplaceTextRange(m_compositionStart, m_compositionStart + m_compositionLength, {});
	m_isComposing = false;
	m_compositionText.clear();
	m_compositionLength = 0;
	m_compositionCaret = 0;
	ClearSelection();
	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5——TextBox 编辑/组合/Undo 直接改 m_text，不经 SetText）
	Invalidate();
	SyncTextInputCaret();
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动
}

// ── 8.5.1：剪贴板（C1——Ctrl 组合是 KeyDown 语义动作，剪贴板是 Platform capability）──

void TextBox::CopySelectionToClipboard(){

	if (!HasSelection())
		return;   // 无选区 = 空操作（不写剪贴板——避免误清，C10 语义闭合）
	Window* window = GetWindow();
	if (window == nullptr)
		return;   // 无窗口（测试环境）→ 静默跳过（不崩）
	const size_t minByte = CodepointIndexToByteOffset(m_text, GetSelectionMin());
	const size_t maxByte = CodepointIndexToByteOffset(m_text, GetSelectionMax());
	window->GetPlatformWindow().SetClipboardText(m_text.substr(minByte, maxByte - minByte));
}

void TextBox::CutSelectionToClipboard(){

	if (!HasSelection())
		return;   // 无选区 = 空操作（D7——不 Push）
	PushUndoSnapshot();   // 8.5.3（C4）：剪切 = 复制 + 删选中区（一次编辑，一次快照）
	CopySelectionToClipboard();
	// 删选中区（正式编辑语义——DeleteSelection 内部同步 caret/anchor）
	m_caret = DeleteSelection();
	ClearSelection();
	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5——TextBox 编辑/组合/Undo 直接改 m_text，不经 SetText）
	Invalidate();
	SyncTextInputCaret();
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动
	RaiseTextChanged();
}

void TextBox::PasteFromClipboard(){

	Window* window = GetWindow();
	if (window == nullptr)
		return;   // 无窗口（测试环境）→ 静默跳过
	InsertText(window->GetPlatformWindow().GetClipboardText());
}

void TextBox::SelectAll(){

	m_caret = GetCodepointCount();
	m_selectionAnchor = 0;
	Invalidate();
	SyncTextInputCaret();
	EnsureCaretVisible();   // 8.5.2：光标跳到末尾（可能超出可视区）
}

// ── 8.5.3：Undo/Redo（快照模式 B6——编辑前 Push，C4 契约；GPT 评审整合 v1.1）──

void TextBox::Undo(){
	if (m_readOnly)
		return;   // P1 只读门禁（只读框无撤销语义）
	// C3b（GPT 🟡）：组合态忽略——IME 占用输入通道，键盘撤销不中断组合（fail-safe 不崩）
	if (m_isComposing)
		return;
	if (m_undoStack.empty())
		return;   // 空栈 no-op（F38）
	m_redoStack.push_back(CaptureCurrentState());   // C4：当前状态 → redo 栈（Undo 可逆）
	RestoreSnapshot(m_undoStack.back());
	m_undoStack.pop_back();
}

void TextBox::Redo(){
	if (m_readOnly)
		return;   // P1 只读门禁
	if (m_isComposing)
		return;   // C3b
	if (m_redoStack.empty())
		return;   // 空栈 no-op
	m_undoStack.push_back(CaptureCurrentState());   // 对称：当前状态 → undo 栈
	RestoreSnapshot(m_redoStack.back());
	m_redoStack.pop_back();
}

void TextBox::PushUndoSnapshot(){

	m_undoStack.push_back(CaptureCurrentState());   // 编辑前状态
	if (m_undoStack.size() > kMaxUndoDepth)
		m_undoStack.erase(m_undoStack.begin());     // 超限丢最旧（深度契约）
	m_redoStack.clear();                            // C4b：新编辑作废旧分支
}

TextBox::UndoSnapshot TextBox::CaptureCurrentState() const{

	UndoSnapshot snapshot;
	snapshot.text = m_text;
	snapshot.caret = m_caret;
	if (HasSelection()){
		// D9：存 {min, max} 固定正向——恢复时 anchor=start、caret=end（方向信息 MVP 不存）
		snapshot.selection = SelectionRange{ GetSelectionMin(), GetSelectionMax() };
	}
	snapshot.scrollOffsetY = m_scrollOffsetY;
	return snapshot;
}

void TextBox::RestoreSnapshot(const UndoSnapshot& snapshot){

	m_text = snapshot.text;
	m_caret = snapshot.caret;
	if (snapshot.selection.has_value()){
		m_selectionAnchor = snapshot.selection->start;   // D9：anchor=min
		m_caret = snapshot.selection->end;               // caret=max
	}
	else{
		ClearSelection();
	}
	m_scrollOffsetY = snapshot.scrollOffsetY;
	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5——TextBox 编辑/组合/Undo 直接改 m_text，不经 SetText）
	// 顺序（GPT 第 7 点）：恢复文本 → 修正滚动 → 更新视觉 → 更新 IME caret → 通知外部
	EnsureCaretVisible();          // 文本高度变化后的 scroll clamp（依赖新行结构）
	Invalidate();
	SyncTextInputCaret();
	RaiseTextChanged();            // D4：文本实际变化 → 外部观察者感知
}

// ── 8.5.1：光标闪烁（C2——平台产生 Timer，TextBox 消费事实）──

void TextBox::OnTimer(const TimerEvent& event){

	if (event.GetTimerId() == kCaretBlinkTimer){
		// 焦点防御（GPT 检查点 2）：失焦→获焦切换瞬间，旧控件可能收到排队中的
		// 最后一次 TimerEvent（SetFocusedWidget 顺序 = 旧 OnFocusLost → 新 OnFocusGained）。
		// 仅"有窗口且无焦点"时忽略（防排队消息翻转头像）；无窗口（测试环境）允许验证翻转逻辑。
		if (GetWindow() != nullptr && !HasFocus())
			return;   // 已失焦 → 忽略（不闪）
		m_showCaret = !m_showCaret;   // 切换可见性（视觉闪烁）
		Invalidate();
	}
}

// ── 事件映射（事件 → 编辑操作，薄薄一层；逻辑集中在上面）──

void TextBox::OnMouseButtonDown(const MouseButtonDownEvent& event){
	// 焦点获取由 Application 前置处理（5.4.2：CanFocus → SetFocusedWidget）
	// 坐标系：事件 GetMouseX = 窗口客户区绝对；GetAbsolutePosition = 客户区绝对

	// ★★ 手势隔离（scrollbar-placement-and-appearance 缺陷修复 v1.4）：本控件是**复合控件**（组合了滚动条子节点），
	// 而 Application 的鼠标派发在 `HitTest` 命中后**沿父链冒泡**（`Application.cpp:294-302`）
	// ⇒ 按在**条**上时本方法照样被调用。若不设防，这次按下会被当成"文本点击"（置 m_selectionAnchor
	// 与 m_mouseDown）⇒ **拖条时文字被拖选**（蓝底白字）、**单击条时移动光标**（并可能连带光标跟随滚动）。
	// 判据：沿 Parent 链回到**根**，用**根空间**（= 窗口客户区，与事件坐标同系）做一次 `HitTest`——
	// 真正命中的不是自己 ⇒ 该手势属于子控件，本控件直接忽略（子控件自己会处理它）。
	// ★ 无父 / 无窗口（无头测试）时 root == this，判据依然成立 ⇒ 可无头验证。
	{
		Widget* root = this;
		while (root->GetParent() != nullptr){
			root = root->GetParent();
		}
		if (root->HitTest(event.GetMouseX(), event.GetMouseY()) != this){
			return;
		}
	}
	const Point abs = GetAbsolutePosition();
	const Point localPos{
		static_cast<float>(event.GetMouseX()) - abs.x,
		static_cast<float>(event.GetMouseY()) - abs.y
	};
	// 8.5.2：双击（平台层系统判定——WM_LBUTTONDBLCLK）→ 选词（GetWordBounds）
	if (event.IsDoubleClick()){
		ResetSpanPress();
		const size_t clickIndex = CaretIndexFromPosition(localPos);
		const auto [startCp, endCp] = GetWordBounds(clickIndex);
		m_selectionAnchor = startCp;
		m_caret = endCp;
		m_mouseDown = false;   // 双击选词后不进入拖选（拖选由后续单 Down 重新触发）
		Invalidate();
		SyncTextInputCaret();
		ResetPreferredColumn();   // 8.5.2 补全：双击定位后重置目标列（点击类操作）
		EnsureCaretVisible();   // 9.5 R1 修复：鼠标路径补跟手滚动（词尾可能在可视区外）
		return;
	}
	// 8.5.2：多行坐标定位（CaretIndexFromPosition——Y 定行 + X 定行内 + 全局索引；替代单行 CaretIndexFromX）
	m_caret = CaretIndexFromPosition(localPos);
	m_selectionAnchor = m_caret;   // 5.5.2：锚点 = 点击处（准备拖选）
	m_mouseDown = true;            // 5.5.2：拖选进行中（Capture ≠ 拖选中，TextBox 内部状态）
	if (event.GetButton() == MouseButton::Left){
		BeginSpanPress(localPos);
	}
	else{
		ResetSpanPress();
	}
	Invalidate();
	SyncTextInputCaret();   // 5.6 v1.0.3：点击定位 → 更新插入点
	ResetPreferredColumn();   // 8.5.2 补全：点击定位后重置目标列（Up/Down 的基准 = 点击处）
	EnsureCaretVisible();   // 9.5 R1 修复：鼠标路径补跟手滚动（点击行首/左侧 → scrollOffsetX 回卷）
}

void TextBox::OnMouseMove(const MouseMoveEvent& event){
	if (!m_mouseDown)
		return;   // 非拖选中：普通移动忽略（避免误扩展选择）
	// ★ 无需再判"手势是不是我的"：m_mouseDown 只由 OnMouseButtonDown 置位，
	//   而那里已有手势隔离守卫（v1.4）⇒ 落在子控件上的按下不会开启拖选
	// 拖选：同源定位（与 OnMouseButtonDown 同款——8.5.2 多行坐标）——active 端跟随鼠标
	const Point abs = GetAbsolutePosition();
	m_caret = CaretIndexFromPosition(
		Point{ static_cast<float>(event.GetMouseX()) - abs.x,
		       static_cast<float>(event.GetMouseY()) - abs.y });
	Invalidate();
	SyncTextInputCaret();   // 5.6 v1.0.3：拖选中 active 端跟随 → 更新插入点
	EnsureCaretVisible();   // 9.5 R1 修复：拖选跟手滚动（拖出右缘视口跟滚——"往右选中时滚动"）
}

void TextBox::OnMouseButtonUp(const MouseButtonUpEvent& event){
	m_mouseDown = false;   // 结束拖选（保留选择）
	if (event.GetButton() == MouseButton::Left){
		const Point abs = GetAbsolutePosition();
		const Point localPos{
			static_cast<float>(event.GetMouseX()) - abs.x,
			static_cast<float>(event.GetMouseY()) - abs.y
		};
		CompleteSpanPress(localPos, /*allowFire=*/!HasSelection(), /*checkDragThreshold=*/true);
	}
	else{
		ResetSpanPress();
	}
}

void TextBox::OnKeyDown(const KeyDownEvent& event){
	// 8.5.1：Ctrl 组合优先（剪贴板/全选）——KeyDown 是事实，Copy/Paste 是 TextBox 的语义解释（C1）；
	// 无 Ctrl 时继续原有编辑键映射（8.5.3 加 Ctrl+Z/Y）
	if (event.IsCtrlDown()){
		// Ctrl 组合 = KeyDown 语义（C1）——break 走公共尾部（SyncTextInputCaret/EnsureCaretVisible/
		// ResetPreferredColumn 统一执行：Ctrl+V 粘贴多行后光标需滚动可见，Ctrl+X/V 编辑后需重置目标列）
		switch (event.GetKeyCode()){
		case KeyCode::C:    CopySelectionToClipboard(); break;
		case KeyCode::V:    PasteFromClipboard();        break;
		case KeyCode::X:    CutSelectionToClipboard();   break;
		case KeyCode::A:    SelectAll();                 break;
		case KeyCode::Z:    Undo();                      break;   // 8.5.3
		case KeyCode::Y:    Redo();                      break;   // 8.5.3
		default: break;   // 其余 Ctrl 组合交默认（无动作）
		}
		SyncTextInputCaret();
		EnsureCaretVisible();
		if (!(event.GetKeyCode() == KeyCode::Up || event.GetKeyCode() == KeyCode::Down))
			ResetPreferredColumn();
		return;
	}
	switch (event.GetKeyCode()){
	case KeyCode::Backspace: DeleteBackward(); break;
	case KeyCode::Delete:    DeleteForward();  break;
	case KeyCode::Enter:     if (!m_singleLine) InsertText("\n"); break;   // 8.5.2：显式换行（多行）；P1 单行 no-op
	case KeyCode::Left:
		// 5.5.2：Shift+← 扩展选择（anchor 固定、active=caret 移动）；无 Shift 清选择再移动
		if (event.IsShiftDown()){
			if (m_caret > 0) --m_caret;
		}
		else{
			if (m_caret > 0) --m_caret;
			ClearSelection();   // 先动后清——顺序反了产生幽灵选择（anchor=旧caret）
		}
		Invalidate();
		break;
	case KeyCode::Right:
		if (event.IsShiftDown()){
			if (m_caret < GetCodepointCount()) ++m_caret;
		}
		else{
			if (m_caret < GetCodepointCount()) ++m_caret;
			ClearSelection();
		}
		Invalidate();
		break;
	case KeyCode::Home:
		if (event.IsShiftDown()){
			m_caret = 0;
		}
		else{
			m_caret = 0;
			ClearSelection();
		}
		Invalidate();
		break;
	case KeyCode::End:
		if (event.IsShiftDown()){
			m_caret = GetCodepointCount();
		}
		else{
			m_caret = GetCodepointCount();
			ClearSelection();
		}
		Invalidate();
		break;
	case KeyCode::Up:
	case KeyCode::Down: {
		// 8.5.2 补全：上下跨行（m_preferredColumn 保持目标列——标准编辑器行为）
		RecalculateLines();   // 键守卫在体内：命中 ⇒ 零测量返回
		const size_t curLine = LineIndexFromCodepoint(m_caret);
		const bool goingUp = (event.GetKeyCode() == KeyCode::Up);
		// 边界：第一行 Up / 最后一行 Down → 不移动（no-op）
		if ((goingUp && curLine == 0) || (!goingUp && curLine + 1 >= m_lines.size()))
			break;
		const size_t targetLine = goingUp ? curLine - 1 : curLine + 1;
		// 行内 X 定位（preferred column——跨行保持列；目标行较短自动 clamp 行尾）
		m_caret = CaretIndexFromLineX(targetLine, m_preferredColumn);
		// Shift+↑/↓ 扩展选择（anchor 固定、active=caret 移动——同 Left/Right 模式）
		if (!event.IsShiftDown())
			ClearSelection();
		Invalidate();
		break;
	}
	default: break;   // 其他键（含 Tab——被 Window::HandleKeyDown 拦截，到不了这里）
	}

	// 8.5.2 补全：非跨行键 → 重置目标列 = 当前光标 X（Up/Down 不重置——保持列跨行）
	if (!(event.GetKeyCode() == KeyCode::Up || event.GetKeyCode() == KeyCode::Down))
		ResetPreferredColumn();

	// 5.6 v1.0.3：方向键/Home/End 分支都改过 caret——switch 后统一同步插入点
	SyncTextInputCaret();
	EnsureCaretVisible();   // 8.5.2：光标跟随滚动（跨行移动/Home/End 可能超出可视区）
}

void TextBox::OnCharInput(const CharInputEvent& event){
	const char32_t cp = event.GetCodepoint();
	// 过滤控制字符（Event 原则"语义判断推迟给消费者"——TextBox 就是消费者）：
	// Backspace(0x08)/Delete(0x7F) 的 WM_CHAR 通道丢弃（编辑走 OnKeyDown 的 KeyCode 路径）
	if (cp < 0x20 || cp == 0x7F)
		return;
	InsertCodepoint(cp);
}

// ── 绘制（5.5.1.4 完整版：白底 + 焦点框 + 文本 + 光标同源）──

float TextBox::MeasureCpOffsetInLine(
    TextMeasurer& measurer, const std::string& textSource,
    const std::vector<RunSlice>& lineRuns,
    std::size_t startCp, std::size_t drawEndCp,
    const Font& baseFont, std::size_t targetCp) const {
	if (targetCp <= startCp) {
		return 0.0f;
	}
	float x = 0.0f;
	const std::size_t cappedCp = (std::min)(targetCp, drawEndCp);
	for (const auto& run : lineRuns) {
		if (run.cpCount == 0) continue;
		const std::size_t runEnd = run.startCp + run.cpCount;
		if (cappedCp >= runEnd) {
			x += run.width;
		}
		else if (cappedCp > run.startCp) {
			const std::size_t b0 = ByteOffsetAt(run.startCp);
			const std::size_t b1 = ByteOffsetAt(cappedCp);
			x += measurer.MeasureText(run.font, textSource.substr(b0, b1 - b0)).width;
			break;
		}
		else {
			break;
		}
	}
	// 折行归属尾部（如行尾分隔空格，ownEndCp > drawEndCp）：该段不发射文本，
	// 用基字体补测与旧实现整段基字体测量取值一致，勿改为 span 字体。
	if (targetCp > drawEndCp) {
		const std::size_t bDraw   = ByteOffsetAt(drawEndCp);
		const std::size_t bTarget = ByteOffsetAt(targetCp);
		x += measurer.MeasureText(baseFont, textSource.substr(bDraw, bTarget - bDraw)).width;
	}
	return x;
}

void TextBox::OnPaint(PaintContext& ctx, int x, int y){

	// scrollbar-placement-and-appearance △6 / D10：**起始处同步**条（先例 = 同函数内的 RecalculateLines 键守卫重建）。
	// ★ 一处覆盖全部同步路径——尤其**字体路径**：GetLineHeight 实时读 m_style.font，而
	// TextWidget::SetFont / SetStyle 非虚且只 Invalidate ⇒ TextBox 无从挂钩（R1）。守卫在 SyncScrollBar 内。
	SyncScrollBar();

	const float fx = static_cast<float>(x);
	const float fy = static_cast<float>(y);
	const float fw = static_cast<float>(GetWidth());
	const float fh = static_cast<float>(GetHeight());

	// 1. 背景（Phase 9：颜色来自 TextBoxStyle）
	// 9.6 收尾方案 B：padding 语义回归「样式内边距」（常驻布局属性，默认 0——不随焦点变化）。
	// 焦点视觉不再用「内缩露边框环」手法（旧：聚焦时画 border 全块 + 内缩背景），
	// 改为 DrawFocusRect 点线框（与 Button 同构——焦点 = 纯视觉层，零布局副作用）。
	// 收益：文本起点 / 可视区 / 滚动上限 / 点击定位全程恒定，焦点切换不再整体位移 2px。
	// P1 形态（modelprobe-p1-detailed-design §3.3）：
	//   cornerRadius>0 → DrawRoundedRect；borderWidth>0 → 双矩形描边环
	//   （外层 borderColor 全尺寸 + 内层背景内缩 borderWidth——几何公式冻结）
	const float radius = m_style.cornerRadius.value;
	const bool drawBorder = m_style.borderWidth.value > 0.0f && m_style.borderColor.value.a > 0.0f;
	if (drawBorder){
		// ① 外层环色（全尺寸）
		if (radius > 0.0f){
			ctx.DrawRoundedRect(Rect{ fx, fy, fw, fh }, radius, m_style.borderColor.value);
		}
		else{
			ctx.DrawRect(Rect{ fx, fy, fw, fh }, m_style.borderColor.value);
		}
		// ② 内层背景（四边内缩 borderWidth；内半径 = max(0, 外半径 - 描边宽)）
		const float bw = m_style.borderWidth.value;
		const float innerRadius = (std::max)(0.0f, radius - bw);
		const float iw = fw - 2.0f * bw;
		const float ih = fh - 2.0f * bw;
		if (iw > 0.0f && ih > 0.0f){   // 退化保护（超窄控件跳过内层）
			if (innerRadius > 0.0f){
				ctx.DrawRoundedRect(Rect{ fx + bw, fy + bw, iw, ih }, innerRadius, m_style.background.value);
			}
			else{
				ctx.DrawRect(Rect{ fx + bw, fy + bw, iw, ih }, m_style.background.value);
			}
		}
	}
	else if (radius > 0.0f){
		ctx.DrawRoundedRect(Rect{ fx, fy, fw, fh }, radius, m_style.background.value);
	}
	else{
		ctx.DrawRect(Rect{ fx, fy, fw, fh }, m_style.background.value);
	}

	// 2. 焦点框（点线——ShowFocusRect 开关默认显示；颜色来自 Style.border 单一真相；
	// 透明度随 m_displayedFocusAlpha 淡入/淡出）
	if (m_displayedFocusAlpha > 0.001f){

		Color focusColor = m_style.border.value;
		focusColor.a *= m_displayedFocusAlpha;
		ctx.DrawFocusRect(Rect{ fx, fy, fw, fh }, radius, focusColor);

	}

	// 2. 文本（8.5.2 多行逐行版：行缓存 → 可视行裁剪 → 每行 Selection 求交 + 绘制 + 组合串下划线）
	if (m_text.empty() && !m_showCaret)
		return;   // 空文本且无光标：省测量（光杆背景已画）

	// P1 echo：掩码时用显示串（码点 1:1 仅字节不同；组合区间保留原文）——
	// 下方 lineText/Selection/下划线全部基于 textSource（显示层打点、数据层不变）
	std::string displayStorage;   // 仅 Password 时填充（常态零拷贝——不调 BuildDisplayText）
	const std::string& textSource = m_echoMode == EchoMode::Normal
		? m_text
		: (displayStorage = BuildDisplayText());

	RecalculateLines();   // 键守卫在体内：命中 ⇒ 零测量返回（绘制首次触发）
	const float lineH = GetLineHeight();
	// 文本区原点 = 控件客户区绝对位置 + 内缩（焦点态 2px / 非焦点 0）——与 8.5.1 单行版
	// CalculateTextPosition(x, y, ...) 同构（控件位置 + 相对偏移），多行改为顶部对齐
	const float insetX = GetTextLeftInset();   // X：恒 padding（textX / viewX / clip 用）
	const float insetY = GetTextTopInset();    // Y：含居中（textY / lineY 用）——★ Phase 37 △7
	const float textX = fx + insetX;   // 客户区绝对 X（绘制/Selection/下划线同源）
	const float textY = fy + insetY;   // 客户区绝对 Y（含垂直居中外缩量——Top 时 == padding 逐位同）
	const float areaTop = fy + insetX; // ★ clip 的 y = 文本区顶，不随居中外缩量变化（C37-3 / D37-D）
	// 9.5 R1 横向滚动：绘制统一可视 X = 文本区原点 − 滚动偏移（logical → viewport；§4.6 坐标契约）
	const float viewX = textX - m_scrollOffsetX;
	// 9.5 R1 修复：文本区 Clip = 背景区（控件内缩 inset）——超宽文本/Selection/下划线/光标
	// 全部限制在背景区内，不压聚焦框环（聚焦框环在 [inset 外，fw-inset 内] 之外；2026-08-27）
	// ★★ Phase 38（D38-I）：折行态 clip 取**控件内边界**，不取 `GetTextAreaWidth()`——
	//   行首禁则（`TextWidget.cpp` 的禁则上提）会把闭标点推到下一行行首，该行宽可 > 折行宽，
	//   而折行期 `scrollOffsetX ≡ 0` ⇒ 若 clip 也取折行宽，悬挂字符**整字永久不可见**。
	//   clip 是**发射期**参数、不是任何布局输入 ⇒ 折行宽的独立性证明不受影响。
	//   非折行态走 `GetTextAreaWidth()`：原式逐位不变（红线①）。
	const float clipW = IsWrapActive()
		? static_cast<float>(GetWidth()) - m_style.padding.value * 2.0f
		: GetTextAreaWidth();
	ctx.PushClip(Rect{ textX, areaTop, clipW, GetTextAreaHeight() });
	const size_t lineCount = m_lines.size();
	// 可视行范围（滚动裁剪——不画屏幕外的行）
	const int firstVisible = (std::max)(0, static_cast<int>(m_scrollOffsetY / lineH));
	const int lastVisible  = (std::min)(static_cast<int>(lineCount) - 1,
		static_cast<int>((m_scrollOffsetY + fh) / lineH) + 1);

	// ★ Phase 40（K7）：按**本帧的显示串**建/复用码点→字节偏移表（一次，0 分配命中）；
	//   供下面六处换算查表。表建在 `textSource` 上——Normal = `m_text`、echo = 掩码串，
	//   两者字节长可差数倍，故这里**必须**喂 `textSource` 而非 `m_text`。
	EnsureCpByteOffsets(textSource);
	const bool activeSpans = SpansActiveForLayout();
	TextMeasurer& measurer = ctx.GetTextMeasurer();
	const bool lineBoxActive = activeSpans && LineBoxGuardActive();
	const float boxA = lineBoxActive ? measurer.Ascent(EffectiveLineBoxFont(measurer)) : 0.0f;

	for (int li = firstVisible; li <= lastVisible; ++li){
		const size_t lineIndex = static_cast<size_t>(li);
		// ★★ Phase 38（C38-1）：绘制吃**裁剪**口径、选区/下划线求交吃**归属**口径。
		//   两口径的 startCp 同值 ⇒ startByte 共用一份；只有终点分两个。
		//   非折行态两者逐位相等（`cpCount == ownedEnd − startCp`）⇒ 命令流与改前同（红线①）。
		const auto [startCp, drawEndCp] = LineDrawRange(lineIndex);
		const size_t ownEndCp = LineRange(lineIndex).second;
		const size_t startByte   = ByteOffsetAt(startCp);       // ★ Phase 40：查表（含钳制）
		const size_t drawEndByte = ByteOffsetAt(drawEndCp);
		const float lineY = textY + static_cast<float>(li) * lineH - m_scrollOffsetY;

		std::vector<RunSlice> lineRuns;
		if (activeSpans) {
			lineRuns = BuildRunsForRange(measurer, textSource, m_cpByteOffsets, startCp, drawEndCp);
			// Layer 1：Span 底色块（超宽/滚动裁剪由循环外 PushClip 保证）
			EmitRunBackgrounds(ctx, lineRuns, viewX, lineY, lineH);
		}

		// Layer 2：行内 Selection 高亮（[selMin, selMax] ∩ [startCp, ownEndCp) 求交——逐行）
		// ★ 用**归属**口径：软断点行尾的分隔空格可以高亮（它属本行）；裁剪口径会让它「可选不可见」
		if (HasSelection()){
			const size_t selMin = GetSelectionMin();
			const size_t selMax = GetSelectionMax();
			if (selMin < ownEndCp && selMax > startCp){   // 有交集
				const size_t hlStartCp = (std::max)(selMin, startCp);
				const size_t hlEndCp   = (std::min)(selMax, ownEndCp);
				float hlMin = 0.0f;
				float hlMax = 0.0f;
				if (activeSpans) {
					hlMin = MeasureCpOffsetInLine(measurer, textSource, lineRuns, startCp, drawEndCp,
					                              TextWidget::m_style.font.value, hlStartCp);
					hlMax = MeasureCpOffsetInLine(measurer, textSource, lineRuns, startCp, drawEndCp,
					                              TextWidget::m_style.font.value, hlEndCp);
				}
				else {
					const size_t hlStartByte = ByteOffsetAt(hlStartCp);   // ★ Phase 40：查表
					const size_t hlEndByte   = ByteOffsetAt(hlEndCp);
					hlMin = ctx.MeasureText(TextWidget::m_style.font.value, textSource.substr(startByte, hlStartByte - startByte)).width;
					hlMax = ctx.MeasureText(TextWidget::m_style.font.value, textSource.substr(startByte, hlEndByte - startByte)).width;
				}
				// 9.5 R1：不再 clamp 到可视宽——高亮保持完整逻辑几何，超宽部分由 Clip 裁（视觉等价）
				ctx.DrawRect(Rect{ viewX + hlMin, lineY, hlMax - hlMin, lineH }, m_style.selection.value);
			}
		}

		// Layer 3：行文本绘制（9.5 R1：删逐码点截断测量——单次完整 DrawText，超宽/滚动由 Clip + viewX 处理）
		if (activeSpans)
		{
			EmitRunTexts(ctx, measurer, textSource, lineRuns, viewX, lineY,
			             TextWidget::m_style.foreground.value, lineBoxActive, boxA);
			EmitRunDecorations(ctx, measurer, lineRuns, viewX, lineY, lineH,
			                   TextWidget::m_style.foreground.value, lineBoxActive, boxA);
		}
		else
		{
			const std::string lineText = textSource.substr(startByte, drawEndByte - startByte);
			if (!lineText.empty()){
				ctx.DrawText(Point{ viewX, lineY }, lineText,
					TextWidget::m_style.foreground.value, TextWidget::m_style.font.value);
			}
		}

		// ③ 组合串下划线（8.5.1 设计承诺 §4.4 补欠账——组合区间在本行时画底线）
		if (m_isComposing && m_compositionLength > 0){
			const size_t compStartCp = m_compositionStart;
			const size_t compEndCp = m_compositionStart + m_compositionLength;
			if (compStartCp < ownEndCp && compEndCp > startCp){   // 组合区间 ∩ 本行（**归属**口径，同 ①）
				const size_t ulStartCp = (std::max)(compStartCp, startCp);
				const size_t ulEndCp   = (std::min)(compEndCp, ownEndCp);
				const size_t ulStartByte = ByteOffsetAt(ulStartCp);   // ★ Phase 40：查表
				const size_t ulEndByte   = ByteOffsetAt(ulEndCp);
				const Size ulStartSize = ctx.MeasureText(TextWidget::m_style.font.value, textSource.substr(startByte, ulStartByte - startByte));
				const Size ulEndSize   = ctx.MeasureText(TextWidget::m_style.font.value, textSource.substr(startByte, ulEndByte - startByte));
				// 9.5 R1：x 用 viewX（跟随横向滚动）；宽度本无 clamp——超宽由 Clip 兜底
				ctx.DrawRect(Rect{ viewX + ulStartSize.width, lineY + lineH - 1.0f,
					ulEndSize.width - ulStartSize.width, 1.0f }, m_style.composition.value);
			}
		}
	}

	// 3. 光标竖线（8.5.2 多行 CalculateCaretPosition——行号定 y + scrollOffsetY + GetTextLeftInset）
	if (m_showCaret){
		// 测量经 Window：PaintContext 封装不暴露 measurer（决策 8）——结果一致
		// CalculateCaretPosition 返回相对控件原点（含 GetTextLeftInset + scrollOffsetY）
		const Point caretLocal = CalculateCaretPosition(GetWindow()->GetTextMeasurer());
		// 7.1.3：宽度用 m_style.caretWidth.value（与 CaretGeometry 输出同源——F2，不散落魔法数字）
		// ★ Phase 30 △5（C30-1）：颜色样式化——`Color::Black()` 硬编码退场（主题缺省 Black ⇒ 默认态逐位一致）
		ctx.DrawRect(Rect{ fx + caretLocal.x, fy + caretLocal.y, m_style.caretWidth.value, lineH }, m_style.caretColor.value);
	}

	ctx.PopClip();   // 9.5 R1 修复：背景区 Clip 出栈（与 OnPaint 内 PushClip 严格配对）
}

CursorShape TextBox::GetCursorAt(int localX, int localY) const noexcept{
	if (m_mouseDown){
		return GetCursor();
	}
	return TextWidget::GetCursorAt(localX, localY);
}

std::optional<std::size_t> TextBox::HitTestCodepoint(Point localPos) const{
	if (m_text.empty()){
		return std::nullopt;
	}
	TextMeasurer* measurer = ResolveMeasurer();
	if (measurer == nullptr){
		return std::nullopt;
	}

	if (m_vBar != nullptr && m_vBar->IsVisible()){
		const Rect& barGeo = m_vBar->GetGeometry();
		if (localPos.x >= barGeo.x && localPos.x < barGeo.x + barGeo.width
		    && localPos.y >= barGeo.y && localPos.y < barGeo.y + barGeo.height){
			return std::nullopt;
		}
	}

	const_cast<TextBox*>(this)->RecalculateLines();
	if (m_lines.empty()){
		return std::nullopt;
	}

	const float insetX  = GetTextLeftInset();
	const float areaTop = insetX;
	const float clipW   = IsWrapActive()
		? static_cast<float>(GetWidth()) - m_style.padding.value * 2.0f
		: GetTextAreaWidth();
	const float areaH   = GetTextAreaHeight();
	if (clipW <= 0.0f || areaH <= 0.0f){
		return std::nullopt;
	}
	if (localPos.x < insetX || localPos.x >= insetX + clipW
	    || localPos.y < areaTop || localPos.y >= areaTop + areaH){
		return std::nullopt;
	}

	const float lineH = GetLineHeight();
	if (lineH <= 0.0f){
		return std::nullopt;
	}
	const float logicalY = localPos.y - GetTextTopInset() + m_scrollOffsetY;
	if (logicalY < 0.0f){
		return std::nullopt;
	}
	const std::size_t lineIndex = static_cast<std::size_t>(logicalY / lineH);
	if (lineIndex >= m_lines.size()){
		return std::nullopt;
	}

	const float innerX = localPos.x - insetX + m_scrollOffsetX;
	if (innerX < 0.0f){
		return std::nullopt;
	}

	const auto [startCp, drawEndCp] = LineDrawRange(lineIndex);
	if (startCp >= drawEndCp){
		return std::nullopt;
	}

	std::string displayStorage;
	const std::string& textSource = (m_echoMode == EchoMode::Normal)
		? m_text
		: (displayStorage = BuildDisplayText());
	EnsureCpByteOffsets(textSource);

	if (SpansActiveForLayout()){
		const std::vector<RunSlice>& cachedRuns = m_lines[lineIndex].runs;
		if (!cachedRuns.empty()){
			return HitTestRunsX(*measurer, textSource, cachedRuns, innerX);
		}
		const std::vector<RunSlice> lineRuns = BuildRunsForRange(
		    *measurer, textSource, m_cpByteOffsets, startCp, drawEndCp);
		return HitTestRunsX(*measurer, textSource, lineRuns, innerX);
	}

	return HitTestPlainRangeX(*measurer, textSource, TextWidget::m_style.font.value,
	                          startCp, drawEndCp, innerX);
}

}
