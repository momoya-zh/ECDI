#pragma once

#include "ECDI/Animation/AnimationToken.h"
#include "ECDI/Theme/TextBoxStyle.h"
#include "ECDI/Widget/TextWidget.h"
#include "ECDI/Widget/CaretGeometry.h"
#include "ECDI/Widget/TextInputTarget.h"

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ECDI{

class TimerEvent;   // 前置声明（OnTimer override 引用参数）
class ScrollBar;    // 前置声明（scrollbar-placement-and-appearance：组合垂直条——头内只需指针，完整类型在 .cpp）

/// @brief 单行文本框（5.5；第三个文本控件，继承 TextWidget）
/// @details 职责：码点级文本编辑（光标/插入/删除/移动）+ 绘制（白底/文本/光标/焦点框）。
/// 编辑操作与事件解耦：OnKeyDown/OnCharInput 只做"事件 → 操作"映射，
/// 逻辑集中在 InsertCodepoint/DeleteBackward 等——可编程、可测试（main.cpp 断言不依赖窗口）。
class TextBox: public TextWidget, public TextInputTarget{

public:

	TextBox();   // 默认构造——构造体注入 TextBoxStyle（TextStyle 已由 TextWidget 构造注入）

	explicit TextBox(const std::string& text);

	bool CanFocus() const noexcept override { return true; }

	// Phase 13 D9：交互控件消费鼠标输入——命中本控件时 caption 区返回 HTCLIENT（默认 false 见 Widget.h）
	bool ConsumesMouseInput() const noexcept override { return true; }

	// #72-②：文本编辑区悬停 = I 形光标（默认箭头见 Widget.h）
	[[nodiscard]] CursorShape GetCursor() const noexcept override{ return CursorShape::IBeam; }

	/// @brief 按控件局部坐标查询悬停光标形态（Phase 50：拖选态保持 IBeam，否则支持 span 光标覆盖）
	[[nodiscard]] CursorShape GetCursorAt(int localX, int localY) const noexcept override;

	/// @brief 按控件局部坐标命中测试码点索引（Phase 50：与 TextBox::OnPaint 几何同源）
	[[nodiscard]] std::optional<std::size_t> HitTestCodepoint(Point localPos) const override;

	// ── P1：echo 掩码（Key 输入打点；显示层打点、数据层不变——GetText 永远真实值）──

	enum class EchoMode{ Normal, Password };

	/// @brief 设置回显模式（Password = 绘制/测量用掩码串 U+2022 `•`，每码点一个）
	/// @details 显示层打点、数据层不变：m_text/GetText/编辑操作全在真实文本上；
	/// IME 组合期显示原文（组合串不打点），提交后打点。切换后 Invalidate。
	void SetEchoMode(EchoMode mode);

	EchoMode GetEchoMode() const noexcept { return m_echoMode; }

	// ── P1：只读（JSON 预览防误改；只禁编辑、不禁导航/选择/复制/程序 SetText）──

	/// @brief 设置只读（true = 编辑操作/IME 组合 no-op；方向键/选区/Ctrl+A/C/SetText 照常）
	void SetReadOnly(bool readOnly);

	bool IsReadOnly() const noexcept { return m_readOnly; }

	// ── P1：单行模式（BaseURL/API Key 等单行输入——Enter 不再换行）──

	/// @brief 设置单行（true = Enter/NumpadEnter no-op，不插入 `\n`；粘贴含换行仍按多行渲染——单行是键盘语义非数据约束）
	/// @note ★ Phase 38：本开关现在是 `WrapRequested()` 的一个分量 ⇒ `true` 时**折行不生效**
	///   （单行输入没有「第二行」可折）。切换会改变行表 / 内容高 / 条显隐 ⇒ setter 内 `Invalidate()`（C38-9）。
	void SetSingleLine(bool singleLine);

	bool IsSingleLine() const noexcept { return m_singleLine; }

	/// @brief 内容测量 preferred（9.8 override）
	/// @details ★★ 2026-10-21 **多行高度语义订正**（K4 挂账关闭）：
	/// 多行（含 `\n`）→ `{当前宽, ceil(行数 × 行高 + padding×2)}`——与 `TextWidget` 的
	/// wrap 分支（D29-B）**同构**：宽由控件给、高由行数定，`AutoSize()` 因此可用。
	/// 修复前多行分支返回**当前尺寸** ⇒ `AutoSize()` 结构性 no-op，而同一框架里
	/// wrap 的 `Label` 却能长高（同一虚函数两个答案 = 一个缺陷）。
	/// ★ 三条实现契约（均有 harness 探针盯防）：
	///   ① **取整在本函数内做**（`ceil`）——`Widget::AutoSize` 是向零截断，若把 69.6
	///      交给它截成 69，则"内容恰好装得下"时 `GetMaxScrollOffset > 0` ⇒ 凭空冒出
	///      一条内部滚动条、末行被切掉零点几像素；
	///   ② **无测量器 / 无窗口 ⇒ 退回当前尺寸**（与 wrap「无有限宽 ⇒ 退化单行」同构，
	///      保住无头测试）；
	///   ③ 行数口径 = **`m_lines.size()`**（视觉行数）。非折行态恰 = `\n` 数 + 1（与改前逐位相等）；
	///      折行态 = 引擎产出的视觉行数。★ **唯一真相源 = 行表**——`MultilinePreferred` 不再自数 `\n`。
	/// 单行 → TextWidget 内容测量 + padding×2（§3.6 验证项：height = lineH + padding×2 → 自然垂直居中）
	[[nodiscard]] Size GetPreferredSize() const override;

	// ── Phase 9：主题与样式（using 防名字隐藏——保留基类 SetStyle(TextStyleOverride)，可分别设置两 Style）──

	using TextWidget::SetStyle;

	void ApplyTheme(const Theme& theme) override;   // 扩展：先 TextStyle（基类）再 TextBoxStyle

	/// @brief TextBox 专属样式覆盖（文字颜色/字体经 TextWidget::SetStyle(TextStyleOverride)）
	void SetStyle(TextBoxStyleOverride override);

	/// @brief 设置宽高（9.5 R1 override：基类改几何后 EnsureCaretVisible——缩窗后光标越出可视区立即滚回；Layout 只 SetPosition 不碰尺寸，SetSize 是尺寸唯一入口）
	/// @details ★ Phase 41：**`Invalidate` 归基类** `Widget::SetSize`（重绘 + 布局双通道）——本 override 只保留「光标可见 + 条摆位/同步」两件**复合**副作用，**不得**再自行 `Invalidate`（会逃过结算期抑制）
	void SetSize(int w, int h) override;

	// ── 回调注册（7.5 新增：表单/数据绑定核心需求）──────────

	using TextChangedCallback = std::function<void(const std::string&)>;   ///< 文本变化回调类型

	/// @brief 注册文本变化回调（覆盖式：传空 = 解除注册）
	/// @details 触发点 = 编辑操作（InsertCodepoint/DeleteBackward/DeleteForward）
	/// 实际改变文本时（D7：SetText 不触发——避免初始化误报）。
	/// 回调在 RaiseTextChanged() 内、OnTextChanged() 虚方法之后调用——
	/// 子类 override OnTextChanged 不影响回调触发（D4 RaiseXxx 分离模式）。
	/// @param callback 参数 = 新文本（UTF-8）
	void SetOnTextChanged(TextChangedCallback callback);

	// ── 光标方向（类型即文档：MoveCaret(-1) 的 -1 是什么？——可读性）──
	enum class CaretDirection{ Left, Right };

	// ── 编辑操作（⚠️ 临时 public：5.5.1 阶段为可测试；Phase 7 API 审查重新定可见性，
	//    届时可能是"公开高层 API（InsertText/Clear/SetCaret）+ protected 底层原语"两层结构）──
	void InsertCodepoint(char32_t codepoint);   // 光标处插入（5.5.2：有 Selection 先删选中区）
	void DeleteBackward();                      // Backspace：删光标前一码点
	void DeleteForward();                       // Delete：删光标后一码点
	void MoveCaret(CaretDirection direction);   // ←→（边界钳制）
	void MoveCaretToStart();                    // Home
	void MoveCaretToEnd();                      // End
	size_t GetCaret() const noexcept;           // 码点索引

	/// @brief 在光标处插入一段文本（8.5.1；UTF-8——粘贴/IME Commit/程序调用共用）
	/// @details 与 InsertCodepoint 同构：有 Selection 先删选中区 → 插入 → 光标后移（码点数）→
	/// 清 Selection → Invalidate + SyncTextInputCaret + RaiseTextChanged（正式编辑语义）
	void InsertText(const std::string& text);

	// ── Undo/Redo（8.5.3；快照模式 B6——编辑前 Push，C4 契约）──

	/// @brief 撤销（Ctrl+Z）：栈空 no-op；当前状态 → redo 栈 → 恢复栈顶快照 → 弹栈
	/// @details C3b：组合态（IME Composition 进行中）直接忽略（不中断组合）
	void Undo();

	/// @brief 重做（Ctrl+Y）：栈空 no-op；当前状态 → undo 栈 → 恢复栈顶快照 → 弹栈
	/// @details C3b：组合态直接忽略
	void Redo();

	// ── 光标闪烁常量 + 只读查询（8.5.1；C2——TextBox 拥有 TimerId 语义，平台不知道"Caret Blink"）──

	static constexpr int kCaretBlinkTimer = 1;             ///< 光标闪烁定时器 ID（Window 级唯一）
	static constexpr unsigned int kCaretBlinkMs = 500;     ///< 闪烁周期（毫秒）

	/// @brief 光标是否可见（8.5.1；只读查询，无副作用——测试/调试用，同 GetSelection 先例）
	bool IsCaretVisible() const noexcept{ return m_showCaret; }

	/// @brief 垂直滚动偏移（8.5.2；只读查询，无副作用——测试/调试用，同 GetSelection 先例）
	float GetScrollOffsetY() const noexcept{ return m_scrollOffsetY; }

	/// @brief 水平滚动偏移（9.5 R1；只读查询，无副作用——测试/调试用，同 GetScrollOffsetY 先例）
	float GetScrollOffsetX() const noexcept{ return m_scrollOffsetX; }

	/// @brief 垂直滚动条（scrollbar-placement-and-appearance v1.1 D9——★ **访问内部组成控件的只读观察入口**，
	/// 不是第二套滚动控制权：滚动权威始终是 m_scrollOffsetY，条自身 SetOffset 不回调）
	/// @details 自动显隐（多行且内容溢出）+ 主题经条自身下发（C-4）⇒ 无公开显隐 / 样式开关（D8）。
	/// 用途 = 状态观察 · 测试断言 · 用户自写验收（先例 ScrollView::GetVerticalScrollBar）。
	[[nodiscard]] ScrollBar* GetVerticalScrollBar() noexcept{ return m_vBar; }

	// ── 选择查询（7.2 新增：只读，无副作用——Phase 10 集成测试前置）──────────

	/// @brief 选择区间（start <= end；码点索引，非字节偏移）
	struct SelectionRange {
		size_t start;
		size_t end;
	};

	/// @brief 获取当前选中区（如果存在）
	/// @return 无选中区 → nullopt；有选中区 → SelectionRange{min, anchor}
	/// @details 只读查询——不修改内部状态；供调试/测试/序列化使用。
	std::optional<SelectionRange> GetSelection() const;

	// ── Undo/Redo 快照（8.5.3；B6——Selection 依赖上方 SelectionRange 定义）──

	/// @brief 编辑状态快照（B6：快照 = 文本 + 光标 + 选区 + 滚动偏移——C4 编辑前 Push）
	/// @details Selection 存 {min, max}——恢复固定正向（D9：方向信息 MVP 不存）
	struct UndoSnapshot{
		std::string text;                          ///< 文本（UTF-8）
		size_t caret = 0;                          ///< 光标（码点索引）
		std::optional<SelectionRange> selection;   ///< 选区（nullopt = 无选择）
		float scrollOffsetY = 0.0f;                ///< 垂直滚动偏移（像素）
	};

	// ── IME 位置（5.6；7.1.3 升级 CaretGeometry）────────────────
	/// @brief 光标客户区几何（文本输入插入点——系统 caret/IME 候选窗锚点）
	/// @details 纯几何查询：GetAbsolutePosition + CalculateCaretPosition（与光标绘制同源）。
	/// 返回值 = 窗口客户区坐标（与 GetAbsolutePosition/事件 GetMouseX 同一坐标系——
	/// 非屏幕坐标、非控件相对坐标；命名保留决议 2026-08-14：项目内 Client == 窗口客户区已统一）。
	/// 7.1.3 改名（GPT 二轮）：返回值已是 CaretGeometry（rect + 逻辑可见性），Position 名不副实。
	/// 平台转换是平台职责（TextBox 零平台依赖，只输出客户区几何）。
	/// 非 const：测量需经 GetWindow()->GetTextMeasurer()（Window 接口非 const，与 OnMouseButtonDown 同性质）。
	CaretGeometry GetCaretClientGeometry() override;

	[[nodiscard]] TextInputTarget* AsTextInputTarget() noexcept override { return this; }

	void OnIMECompositionUpdate(const std::string& compositionText) override {
		UpdateComposition(compositionText);
	}

	void OnIMECompositionCommit(const std::string& resultText) override {
		CommitComposition(resultText);
	}

protected:

	void OnFocusGained() override;              // 显示光标
	void OnFocusLost() override;                // 隐藏光标
	void OnShowFocusRectChanged() override;     // 焦点框视觉开关重定目标（Phase 49）
	void OnMouseButtonDown(const MouseButtonDownEvent&) override;   // 点击定位 + 拖选锚点（5.5.1.4/5.5.2）+ 双击选词（8.5.2）
	void OnMouseMove(const MouseMoveEvent&) override;               // 拖选扩展 active 端（5.5.2）
	void OnMouseWheel(const MouseWheelEvent&) override;             // 垂直滚动（8.5.2）
	void OnMouseButtonUp(const MouseButtonUpEvent&) override;       // 结束拖选（5.5.2）
	void OnKeyDown(const KeyDownEvent&) override;    // 编辑键映射（5.5.1.3）+ Shift+方向键（5.5.2）+ Ctrl 组合（8.5.1）+ Enter 换行（8.5.2）
	void OnCharInput(const CharInputEvent&) override; // 字符插入（5.5.1.3）
	void OnTimer(const TimerEvent&) override;         // 周期定时器（8.5.1：光标闪烁）
	void OnPaint(PaintContext& ctx, int x, int y) override;

	/// @brief 表身份 override（★ Phase 40 / D40-C：在基类 revision 之上补 echo + composing 三维）
	/// @details 这三项决定「**显示串**的字节」——`BuildDisplayText` 的掩码替换（每码点 → U+2022，
	///          3 字节）与组合区间保留原文；而 font / dpi / 折行宽**不影响字节** ⇒ 不进键。
	///          ★ 基类只给 revision（`TextWidget::CurrentByteMapKey`），因为 Label / Button 无 echo/组合。
	[[nodiscard]] ByteMapKey CurrentByteMapKey() const override;

	/// @brief 布局/绘制 span 激活判据（Phase 45 J3：密码态与组合态不激活 span）
	[[nodiscard]] bool SpansActiveForLayout() const override {
		return HasActiveSpans() && m_echoMode == EchoMode::Normal && !m_isComposing;
	}

private:
	/// @brief 计算目标码点在当前行内相对于行首的逻辑水平偏移（Phase 48，与 lineRuns 绘制严格同源）
	[[nodiscard]] float MeasureCpOffsetInLine(
	    TextMeasurer& measurer, const std::string& textSource,
	    const std::vector<RunSlice>& lineRuns,
	    std::size_t startCp, std::size_t drawEndCp,
	    const Font& baseFont, std::size_t targetCp) const;

protected:

	/// @brief TextBox 专属样式（protected——测试派生类可访问；不含 foreground——TextStyle 是文字唯一来源）
	/// @details 注意：隐藏 TextWidget::m_style（TextStyle）——本类内访问文字样式需显式 `TextWidget::m_style`
	TextBoxStyle m_style;

	/// @brief 文本变化虚方法（子类可 override 扩展行为；空实现）
	/// @details 调用链：编辑操作 → RaiseTextChanged → OnTextChanged() + m_onTextChanged()
	/// 保护可见性：仅子类/自身可调（D3 GPT 修订）
	virtual void OnTextChanged(const std::string& text);

	// ── IME Composition（8.5.1；模型 B——覆盖 m_text 临时区间；C7：Update ≠ Commit）──
	// protected 可见性（非 private）：Window::NotifyIMECompositionUpdate/Commit 外部调用 +
	// 测试经 TestableTextBox using 暴露（同 OnKeyDown 先例）；外部 API 面不变（protected 外部不可见）

	/// @brief 组合串内容更新（Window::NotifyIMECompositionUpdate 转发；GCS_COMPSTR 来源）
	/// @param compositionText 新组合串（UTF-8；空串 = 组合中无内容——组合仍在，非 Commit）
	/// @details 模型 B 状态机：首次（m_isComposing=false）→ 标记区间；更新 → 替换区间。
	/// ⚠️ 临时编辑语义：不触发 RaiseTextChanged、不产生新 Undo（C3/C8 契约）。
	void UpdateComposition(const std::string& compositionText);

	/// @brief 组合提交（Window::NotifyIMECompositionCommit 转发；GCS_RESULTSTR 来源）
	/// @param resultText 最终结果文本（UTF-8）
	/// @details 组合区间转正式文本（C7）：区间替换为 resultText → 清组合标记 →
	/// Invalidate + SyncTextInputCaret + RaiseTextChanged（正式编辑语义）。
	/// Undo：组合开始前已 Push 一次快照——Commit 不再 Push（Ctrl+Z 一次撤销整个组合，C3）。
	/// C12：CommitComposition("") 是合法 Commit（空结果提交）；取消必须走 CancelComposition。
	void CommitComposition(const std::string& resultText);

	/// @brief 组合取消（8.5.1 预留接口——ESC 取消组合；组合区间擦除 + 无正式编辑副作用）
	void CancelComposition();

	/// @brief 纯文本模型区间替换（C8：InsertText 与 UpdateComposition 共享的底层操作）
	/// @param startCp 起始码点索引（含）
	/// @param endCp   结束码点索引（不含）
	/// @param replacement 替换文本（UTF-8；空串 = 删除区间）
	/// @return 替换后光标应处码点索引（= startCp + replacement 码点数）
	/// @details 无副作用（不 Invalidate/不 Sync/不 RaiseTextChanged）——副作用由调用方按语义添加。
	size_t ReplaceTextRange(size_t startCp, size_t endCp, const std::string& replacement);

	// ── 多行与滚动（8.5.2；B4/B5——测试经 TestableTextBox using 暴露，同 Composition 先例；
	//    外部 API 面不变（protected 外部不可见））──

	/// @brief 文本绘制原点相对控件原点的 **Y**（= padding + 居中外缩量）。
	/// 逻辑上与 `GetTextLeftInset()` 成对（后者 private：**X 恒用 Left**（≡ padding），
	/// **Y 恒用本函数**（含居中））；本函数落 protected 仅为测试可达（T37-2 `using` 暴露），
	/// X/Y 语义对称性由 C37-6（任一函数体内禁引另一个）保证。
	/// ★ 不变量 1（A1 依赖）：`verticalAlign == Top` ⇒ **恒等于** `GetTextLeftInset()`
	///   —— 快路径直接返回 padding，**不读行数**（故无时序依赖、无浮点误差）。
	/// ★ 不变量 2：内容高 > 文本区高 ⇒ **恒等于** padding（超屏退化，与改前逐位同）。
	/// @note 非 const 风险：Center 路径依赖行表（`m_lines.size()`）⇒ **无条件**调一次 `RecalculateLines()`
	///   （键守卫在体内，命中即返回；与 `CalculateCaretPosition` 同手法 `const_cast`）。
	///   ★ Phase 38：旧失效布尔位已退役——行表只在键未命中时重建，「该不该算」由 10 维键回答。
	float GetTextTopInset() const;

	/// @brief 重建视觉行表（**键守卫**：10 维自比命中 ⇒ 直接返回）
	/// @details 折行态（`WrapRequested() && 有测量器`）走基类 `BuildTextLayout`（喂**显示串**）；
	///   非折行态走 `\n` 扫描（码点级解码——B10 索引单位契约），与改前**逐位等价**。
	///   ★ 本函数是**唯一**的重建入口：8 处消费点**无条件**调用，13 处置脏语句已随旧失效位一并退役。
	///   ★ 折行重建分支末尾把 `m_scrollOffsetX` 钉 0（D38-G 写点 3）——切换相首帧即生效。
	void RecalculateLines();

	/// @brief 行号 → 该行**归属**码点区间 `[startCp, ownedEnd)`（可达性 / 选区 / 命中 / 复制 的唯一口径）
	/// @details ★ Phase 38 D38-E / A-15 四态契约（`end` 一律 `ownedEnd`，`−1` 反推已退场）：
	///   · **软行**（软断点换行）：`ownedEnd(i) == startCp(i+1)`——行尾分隔空格归**前行**（可点、可选、可跨）；
	///   · **硬行**（`\n` 换行）：`ownedEnd(i) + 1 == startCp(i+1)`——`\n` 不属任何一行（同改前口径）；
	///   · **末行**：`ownedEnd == GetCodepointCount()`；
	///   · **尾部空行**（`"ab\n"` → line1）：`drawEnd == ownedEnd == segStart`。
	///   ★ 绘制**不用**本函数——行文本发射走 `LineDrawRange`（裁剪口径）。两口径在非折行态逐位相等。
	std::pair<size_t, size_t> LineRange(size_t lineIndex) const;

	/// @brief 文本内位置 → 最近码点索引（多行：Y 定行（含 scrollOffset）→ 行起始 → X 定行内 → 全局；
	/// 替代 8.5.1 单行 CaretIndexFromX——B9）
	/// @param localPos 相对控件原点的坐标（OnMouseButtonDown/OnMouseMove 经 GetAbsolutePosition 换算）
	/// @note 非 const：测量经 GetWindow()->GetTextMeasurer()（非 const 接口——同 GetCaretClientGeometry 性质）
	size_t CaretIndexFromPosition(Point localPos);

	/// @brief 行内 X 定位 → 全局码点索引（CaretIndexFromPosition 与 Up/Down 跨行共用——防漂移）
	/// @param lineIndex 目标行号（调用方保证有效）
	/// @param innerX 相对文本起点的 X（像素；负值/超行尾 → clamp 到行首/行尾）
	/// @details 行内线性扫描 + 前缀测量（O(行长²) 短行够用）；无窗口（GetWindow()==nullptr）跳过测量返回行起始
	size_t CaretIndexFromLineX(size_t lineIndex, float innerX) const;

	/// @brief 重置目标列 = 当前光标 X（非跨行移动后调用——Up/Down 保持列的基础）
	/// @details 无窗口（测试）兜底 0.0f；Left/Right/Home/End/点击/编辑后重置，Up/Down 不重置
	void ResetPreferredColumn();

	/// @brief 双击位置 → 选中范围 [start, end)（C5：code point 级——word 整词 / non-word 单码点）
	std::pair<size_t, size_t> GetWordBounds(size_t clickIndex) const;

	/// @brief 横向滚动偏移纯规则（9.5 R1；跟手模式——光标越右缘滚到光标右、越左缘滚到光标左、clamp ≥ 0）
	/// @details 纯数学无测量（caretX 由调用方测量传入）——无窗口测试可直测（ClipTests S7/S8）；EnsureCaretVisible 调用
	static float ClampScrollOffsetX(float current, float caretX, float viewWidth);

	// ── 折行判据与两口径区间（Phase 38 D38-C / D38-I；protected——派生类可复用、外部 API 面不变）──

	/// @brief 折行是否被**请求**（纯配置，`noexcept` ⇒ 可进 `GetTextAreaWidth()` 的 `noexcept` 体）
	/// @details ★ 分层理由（D38-C）：`GetTextAreaWidth() const noexcept` 只能调 `noexcept`；
	///   而 `ResolveMeasurer()` 是 **virtual 非 noexcept** ⇒ 两层判据**不可合并**。
	[[nodiscard]] bool WrapRequested() const noexcept{ return IsWordWrap() && !m_singleLine; }

	/// @brief 折行是否**生效**（= 请求 ∧ 有测量能力）
	/// @details ★ **不含** `GetWindow()`（无头可折行，K6）· ★ **不含**「折行宽 > 0」——含它则
	///   `0 < W ≤ 2p+14` 的窄带会让 preferred 落回基类 wrap 支、宽度棘轮照旧（D38-D）。
	[[nodiscard]] bool IsWrapActive() const;

	/// @brief 行**绘制**区间 `[startCp, startCp + cpCount)`（裁剪口径——软断点行尾空格不发射）
	/// @details ★ 唯一消费者 = `OnPaint` 的行文本 `DrawText`（C38-1）；其余一律 `LineRange`（归属口径）。
	///   两口径在非折行态**逐位相等**（`cpCount == ownedEnd − startCp`）⇒ 红线① 结构性成立。
	[[nodiscard]] std::pair<size_t, size_t> LineDrawRange(size_t lineIndex) const;

private:

	/// @brief 文本变化通知入口（非虚，内部唯一入口——D9 契约）
	/// @details 先调 OnTextChanged() 虚方法，再调 m_onTextChanged() 回调——彼此独立
	void RaiseTextChanged();

	// ── P1：echo 掩码 / 只读（显示层打点、数据层不变；门禁在编辑操作/IME 入口）──

	EchoMode m_echoMode = EchoMode::Normal;   ///< 回显模式（Password = 掩码绘制/测量）
	bool m_readOnly = false;                  ///< 只读（编辑/IME no-op；导航/选择/复制/SetText 照常）
	bool m_singleLine = false;                ///< 单行（Enter 不换行——BaseURL/Key 等单行输入）

	/// @brief 构建显示串（echo Password 时每码点 → U+2022 `•`；IME 组合区间保留原文）
	/// @details 显示串与真实串**码点 1:1**（仅字节不同）——OnPaint/光标/选区/点击测量全用 display，
	/// 码点索引映射安全；GetText/编辑操作仍用 m_text（真实值）。O(n) 每帧构建，短输入可接受（YAGNI 不缓存）。
	std::string BuildDisplayText() const;

	size_t m_caret = 0;          ///< 光标位置（码点索引；构造后默认文本起始，不自动跳末尾——标准行为）
	bool m_showCaret = false;    ///< 是否显示光标（焦点时 true；闪烁状态未来另立）

	size_t m_selectionAnchor = 0;   ///< 选择锚点（固定端；无选择时无意义——Selection 扩张/收缩的核心）
	bool m_mouseDown = false;       ///< 鼠标按下（拖选进行中——Capture ≠ 拖选中，两状态分离；未来双击/三击升级 m_dragSelecting 6.x）

	TextChangedCallback m_onTextChanged;   ///< 文本变化回调（7.5 新增：表单/数据绑定核心需求）

	/// @brief 码点总数（私有辅助——消除 DeleteForward/MoveCaret/MoveCaretToEnd 多处重复统计）
	size_t GetCodepointCount() const;

	/// @brief 多行 preferred（2026-10-21 订正 K4——`GetPreferredSize` 的多行分支实现）
	/// @details `{当前宽, ceil(行数 × 行高 + padding×2)}`；无测量器/无窗口 ⇒ 当前尺寸。
	/// ★ 独立成函数而非内联进 `GetPreferredSize`：那个 override 同时管单/多行两条路径，
	///   多行这条的**三条契约**（ceil 归属 / 无窗口退化 / 行数口径）需要一处写清楚。
	[[nodiscard]] Size MultilinePreferred() const;

	// ── 多行与滚动（8.5.2；B4/B5——行缓存 + 滚动偏移 + 坐标定位）──

	// ── 多行与滚动数据（8.5.2；B4/B5——方法在 protected 区，数据私有）──

	/// @brief 码点索引 → 行号（0-based；二分 `m_lines[].startCp`——仍严格递增：软行 `==`、硬行 `+1`）
	size_t LineIndexFromCodepoint(size_t cp) const;

	/// @brief 单行行高（全系统唯一行高来源——OnPaint/CaretIndexFromPosition/CalculateCaretPosition/EnsureCaretVisible/Scroll 共用；
	/// 8.5.2 固定行高——不支持逐行字体，Y/lineH 成立）
	float GetLineHeight() const;

	/// @brief 底部下伸溢出保护余量（#92 / REQ-24；无窗口返回 0 守护无头测试契约）
	float GetBottomOverhang() const;

	/// @brief 文本实际绘制起点相对 TextBox client origin 的 X 坐标（单一来源——
	/// OnPaint textX / CaretIndexFromPosition innerX = localX - textX 同源防漂移）
	float GetTextLeftInset() const;

	/// @brief 垂直可视文本区高度（与 GetTextAreaWidth 对称——含焦点框内缩）
	float GetTextAreaHeight() const;

	/// @brief 最大滚动偏移（内容总高 - 可视高；负值 → 0；含最后一行完整行高）
	float GetMaxScrollOffset() const;

	/// @brief 滚动使光标可见（上边界：滚到光标顶；下边界：滚到光标底；统一 clamp）
	void EnsureCaretVisible();

	// ── 视觉行表 + 10 维自比键（Phase 38 D38-E——取代旧「行起点表 + 启发式失效位」两件）──
	//
	// ★ 为什么行表**不是** `vector<size_t>` 而是 `vector<TextLine>`：折行后行不再是「只由 `\n` 产生的
	//   起点序列」——每行还带裁剪宽（`cpCount` / `width`）与归属终点（`ownedEnd`）。基类引擎的输出
	//   原样落盘 ⇒ 零转换、零重算（D38-A ⓐ：复用而非重写）。
	// ★ 为什么不需要显式失效布尔位：行表的**全部**输入已被 10 维键涵盖，「该不该重建」由键回答；
	//   布尔位只是「键的子集」的冗余副本（13 处 `MarkTextChanged()` 与 13 处置脏严格成对 ⇒ 维 1 覆盖）。

	/// @brief 键比对（`true` = 行表仍有效，可零测量返回）
	/// @details ★ 动态量由 `RecalculateLines()` **一次采集后传入**，与 `LineKeySave` 共用同一份
	///   ⇒ 不存在「比对的宽与存的宽不同」。★ **无 `wrap` 形参**：它等于 `WrapRequested() && hasMeasurer`，
	///   被维 7 + 维 8 严格覆盖（键里不留可推导的冗余字段——与删 `singleLine` 维同一条纪律）。
	[[nodiscard]] bool LineKeyMatches(float wrapWidth, bool hasMeasurer) const;

	/// @brief 存键（与 `LineKeyMatches` 同一次采集、同一组量）
	void LineKeySave(float wrapWidth, bool hasMeasurer);

	std::vector<TextLine> m_lines;   ///< ★ 视觉行表（**行数 = `size()`**，含尾部空行；非空恒成立——空表兜底一行）

	// ── 10 维自比键（D38-E）──
	bool        m_linesValid = false;                              ///< 是否已建过（与键分开：首帧必建）
	std::size_t m_linesRevision = 0;                               ///< 维 1  文本版本
	Font        m_linesFont{};                                     ///< 维 2/3/4  size / family / weight
	int         m_linesDpi = 0;                                    ///< 维 5  无窗口 = 0（**不短路**——0 是合法值）
	float       m_linesWrapWidth = 0.0f;                           ///< 维 6  折行宽（非折行态存 0）
	bool        m_linesHasMeasurer = false;                        ///< 维 7  有无测量能力
	bool        m_linesWrapRequested = false;                      ///< 维 8  含 `!m_singleLine` 分量
	EchoMode    m_linesEcho = EchoMode::Normal;                    ///< 维 9  回显模式（掩码串长度同、字节不同）
	bool        m_linesComposing = false;                          ///< 维 10-a 组合态
	std::size_t m_linesCompStart = 0;                              ///< 维 10-b 组合起点
	std::size_t m_linesCompLen = 0;                                ///< 维 10-c 组合长度
	std::size_t m_linesSpanRevision = 0;                           ///< ★ Phase 44：TextBox 行表缓存的 span 版本维
	float m_scrollOffsetY = 0.0f;          ///< 垂直滚动偏移（像素；clamp [0, GetMaxScrollOffset()]）
	float m_scrollOffsetX = 0.0f;          ///< 水平滚动偏移（像素；跟手模式——光标边界推导，clamp ≥ 0，无上限）
	                                       ///< ★ 折行期**恒 0**（D38-G：三个写点——`EnsureCaretVisible` 折行支钉 0 /
	                                       ///<   非折行支跟手写 / `RecalculateLines` 折行重建钉 0，覆盖切换相）
	float m_preferredColumn = 0.0f;        ///< 目标列（像素宽——Up/Down 跨行保持的 X；Left/Right/Home/End/点击/编辑后重置）

	// ── 垂直滚动条（scrollbar-placement-and-appearance v1.1；★ C-3 非拥有缓存指针 + ★ C-2 下发守卫）──

	/// @brief 组合垂直条（△2——两个构造共用；**最后 AddChild** ⇒ HitTest 逆序条优先命中）
	void CreateVerticalScrollBar();

	/// @brief 条摆位（△3；★ v1.5 起四边**内缩** = max(padding, 2)）——右 / 上 / 下留边，
	/// 使 TextBox 的边框环与圆角不被压住，并与文本区的 padding 对称。
	/// ★ **必须在「尺寸入口」与「样式入口」两处都调用**：内缩量取自 `padding`，
	/// 而调用方常「先 SetSize 后 SetStyle」（ModelProbe 即是）——只在 SetSize 里算会漏掉样式变更。
	void LayoutScrollBar();

	/// @brief 同步条（可见性 + 范围 + 偏移）——在 OnPaint 起始被每帧调用（△6/D10），
	/// ⇒ ★ **必须带「值变化才下发」守卫**：ScrollBar::SetRange 无同值守卫且无条件 Invalidate，
	/// 无守卫 = 每帧请求重绘（自激励）。契约见 docs/dev/scrollbar-placement-and-appearance.md §7 C-2。
	void SyncScrollBar();

	ScrollBar* m_vBar = nullptr;        ///< 垂直条（★ **非拥有**——子节点归 Widget 树；不 delete、不在析构解绑）

	bool m_barSyncValid = false;        ///< 守卫：是否已下发过（首帧必下发一次）
	bool m_barSyncNeed = false;         ///< 守卫：上次下发的可见性
	int  m_barSyncContentExtent = 0;    ///< 守卫：上次下发的内容总高
	int  m_barSyncViewportExtent = 0;   ///< 守卫：上次下发的视口高
	int  m_barSyncOffset = 0;           ///< 守卫：上次下发的偏移

	// ── Selection 辅助（5.5.2；全 private——内部算法不暴露，Phase 7 测试体系补测）──

	bool HasSelection() const noexcept;         // anchor != caret
	size_t GetSelectionMin() const noexcept;    // min(anchor, caret)——绘制/删除用
	size_t GetSelectionMax() const noexcept;    // max(anchor, caret)
	size_t DeleteSelection();                   // 删选中区 + 返回新光标位置（min 处）
	void ClearSelection() noexcept;             // anchor = caret（无效化）

	// ── 光标几何（5.6 提取：消灭三处漂移——点击定位/光标绘制/IME 同源）──

	/// @brief 可视文本宽度（控件宽 − 焦点框内缩 2px×2）——文本裁切/Selection 高亮/光标 共用
	float GetTextAreaWidth() const noexcept;

	/// @brief 光标像素位置（光标**顶部**：相对文本框左上角——含 scrollOffsetY 与可视钳制；8.5.2 多行版）
	/// @param measurer 测量器——调用方决定来源（OnPaint 经 GetWindow()->GetTextMeasurer()，
	/// PaintContext 封装不暴露 measurer；与点击定位 CaretIndexFromPosition 同源但不合并——方向相反）
	/// @details v1.0.3：统一顶部锚点（系统 caret 语义=caret 左上角；OnPaint 竖线直接用它）
	Point CalculateCaretPosition(TextMeasurer& measurer) const;

	/// @brief 同步文本输入插入点（5.6 v1.0.3：光标变动 → Window::UpdateTextInputCaret 双通道）
	/// @details 11 个调用点统一入口：焦点获/失、点击、拖选、方向键、编辑操作。
	/// 失焦用 DestroyTextInputCaret 不走本方法。
	void SyncTextInputCaret();

protected:
	// ── 剪贴板（8.5.1；C1 契约——Ctrl 组合是 KeyDown 语义，剪贴板是 Platform capability 非 Event）──

	/// @brief 复制选中区到剪贴板（无选区 = 空操作；Ctrl+C/X）
	/// @details 经 GetWindow()->GetPlatformWindow()->SetClipboardText（UTF-8）
	void CopySelectionToClipboard();

	/// @brief 剪切选中区（复制 + 删选中区；Ctrl+X）
	void CutSelectionToClipboard();

	/// @brief 从剪贴板粘贴（Ctrl+V；经 InsertText——多码点插入）
	void PasteFromClipboard();

	/// @brief 全选（Ctrl+A；anchor=0, caret=末尾）
	void SelectAll();

private:

	// ── Undo/Redo（8.5.3；方法 private——外部只经 Undo()/Redo() public 入口；测试经行为断言）──

	/// @brief Push 当前状态到 undo 栈（编辑操作修改文本**前**调用；超限丢最旧；清空 redo 栈——C4b）
	/// @details 调用点（C4）：InsertCodepoint/InsertText/DeleteBackward/DeleteForward/Cut/组合首次非空
	void PushUndoSnapshot();

	/// @brief 捕获当前编辑状态（B6 快照：文本/光标/选区/滚动偏移）
	UndoSnapshot CaptureCurrentState() const;

	/// @brief 恢复快照（编辑状态整体回滚——文本/光标/选区/滚动 + 行缓存失效 + EnsureCaretVisible clamp）
	/// @details D4：触发 RaiseTextChanged（文本实际变化——外部观察者感知）
	void RestoreSnapshot(const UndoSnapshot& snapshot);

	static constexpr size_t kMaxUndoDepth = 100;   ///< undo 栈上限（超限丢最旧；redo 天然 ≤100 无需单独限制）

	std::vector<UndoSnapshot> m_undoStack;         ///< 撤销栈（栈顶 = 最近一次编辑前状态）
	std::vector<UndoSnapshot> m_redoStack;         ///< 重做栈（新编辑 Push 时清空——C4b 作废旧分支）
	bool m_compositionPushedUndo = false;          ///< 当前组合是否已 Push 一次快照（C3——避免重复 Push/Cancel 误弹）

	// ── IME Composition 数据（8.5.1；模型 B——覆盖 m_text 临时区间；方法在 protected 区）──

	std::string m_compositionText;    ///< 当前组合串（UTF-8；与 m_text 区间同步——冗余但便于绘制/编辑判断）
	size_t m_compositionStart = 0;    ///< 组合起始码点索引（相对 m_text）
	size_t m_compositionLength = 0;   ///< 组合覆盖码点长度（= 上次 compositionText 的码点数）
	size_t m_compositionCaret = 0;    ///< 组合内光标（相对组合串起点；8.5.1 固定组合末尾——C9）
	bool m_isComposing = false;       ///< 是否在组合中

	// ── 焦点边框过渡 ──

	void AnimateFocusTo(float target);
	void AnimateScrollYTo(float targetY);

	static constexpr int kFocusTransitionMs = 150;      ///< 焦点边框淡入/淡出时长（EaseOut）
	static constexpr int kSmoothScrollDurationMs = 180; ///< 多行滚轮平滑滚动时长（EaseOut）

	AnimationToken m_focusAnimToken;
	AnimationToken m_scrollAnimTokenY;
	float m_displayedFocusAlpha = 0.0f;
	float m_targetScrollOffsetY = 0.0f;

};

}
