#pragma once

#include "ECDI/Core/Color.h"
#include "ECDI/Core/Font.h"
#include "ECDI/Core/Point.h"
#include "ECDI/Core/Size.h"
#include "ECDI/Theme/TextStyle.h"
#include "ECDI/Widget/TextSpan.h"    // ★ Phase 44：段内内联样式契约（TextSpan / SpanStyle）
#include "ECDI/Widget/Widget.h"

#include <optional>                  // ★ Phase 44：RunSlice::color（P1-1 基色解耦）

#include <cstdint>   // ★ Phase 40：码点→字节偏移表的半宽表项（std::uint32_t）
#include <functional>
#include <string>
#include <vector>   // ★ Phase 29 批二（D29-C）：TextLayout::lines（布局零 substr——行 = 码点区间）

namespace ECDI{

class PaintContext;
class TextMeasurer;
class Theme;

/// @brief 文本控件基类（B1：第二个文本控件出现时抽取）
/// @details 职责：文本数据/字体/颜色/文本绘制/位置计算；
/// Widget = 几何/可见性/事件；Label/Button/TextBox = 自己的行为。
/// Phase 9：持有 TextStyle（m_style——文字视觉唯一来源）；ApplyTheme/SetStyle 注入默认值/运行时覆盖。
class TextWidget: public Widget{

public:

	TextWidget();   // 空文本控件（Label/Button/TextBox 默认构造依赖——构造期注入 TextStyle）

	explicit TextWidget(const std::string& text);

	explicit TextWidget(std::string&& text);

	/// @brief 设置文本
	/// @details ★ Phase 41：本方法内建 `MarkTextChanged()`（preferred 指纹失效 + `TextBox` 行表键维 1）
	///          与 `Invalidate()`（重绘通道）；**仍不置布局脏**（文本不改几何，要撑开请显式 `AutoSize()`）。
	///          `TextBox` 的 override 已删除——它的全部内容都是基类的子集。
	virtual void SetText(const std::string& text);

	virtual void SetText(std::string&& text);

	/// @brief 设置带有内联样式的富文本（Phase 44，闸门 1 原子入口 ⓐ）
	/// @param text 文本明文字符串
	/// @param spans 样式区间列表（内部执行排序、裁剪、去重叠与码点有界化）
	void SetStyledText(const std::string& text, const std::vector<TextSpan>& spans);
	void SetStyledText(std::string&& text, const std::vector<TextSpan>& spans);

	const std::string& GetText() const noexcept;

	/// @brief 设置文本颜色（旧 API 保留——内部转发 SetStyle，单一状态来源；Phase 9）
	void SetTextColor(const Color& color);

	const Color& GetTextColor() const noexcept;

	/// @brief 设置字体（旧 API 保留——内部转发 SetStyle；Font 纯数据值语义）
	void SetFont(const Font& font);

	/// @brief 应用主题（同步默认值到 m_style，只更新未 Override 属性——D7）
	/// @details virtual——Button/TextBox override 扩展（先调基类注入 TextStyle，再注入专属 Style）。
	/// 基类构造期调用时静态派发到 TextWidget::ApplyTheme（派生类构造函数需再次调用）。
	virtual void ApplyTheme(const Theme& theme);

	/// @brief 运行时文本样式覆盖（D7：Set() 标记 Override，后续 ApplyTheme 不覆盖）
	void SetStyle(TextStyleOverride override);

	/// @brief 内容测量 preferred（9.8 override——单行文本宽 + 行高；经 ResolveMeasurer 拿测量器）
	/// @details 有测量器 → 内容测量；无（运行时 fallback——无窗口且未注入）→ Widget 默认当前尺寸
	///          ★ Phase 29 批二：`wrap == true` 且有有限宽 ⇒ **布局驱动** `{GetWidth(), totalHeight}`
	[[nodiscard]] Size GetPreferredSize() const override;

	/// @brief 断行开关（★ Phase 29 批二 △5——公共 API +1 对的前半）
	/// @param wrap true = 文本按控件宽度断行（D29-C 布局驱动 preferred + 逐行绘制）；
	///              false = **100% Phase 28 原路径**（红线①：单条 DrawText，布局引擎零接触——C29-5）
	/// @details ★ **双缓存失效**：本开关影响 preferred（Phase 28 指纹）**和** wrap 布局指纹
	///          （C29-10 五元组）⇒ 两个缓存同时置无效 + `Invalidate()`（重绘）。
	///          ★ 默认 **false**（零回归根基——A1/A2 验收前提）。
	/// @note ★★ **Phase 38：`true` 的语义现覆盖两类消费者**（K12④）——
	///   · `Label` / `Button`：折行宽 = `GetWidth()`，逐行发射，**裁剪口径**（`startCp`/`cpCount`）；
	///   · `TextBox`：折行宽 = `GetTextAreaWidth()`（含常驻滚动条槽让位），
	///     **归属口径**可达（`ownedEnd`，行尾分隔空格可点击/可选中），`m_scrollOffsetX` 钉 0，
	///     绘制 clip 取**控件内边界**（悬挂闭标点可见），`m_singleLine == true` 时**不生效**。
	///   ★ **回滚边界**：`TextBox` 上的折行**不依赖 `GetWindow()`**（判据 = `ResolveMeasurer() != nullptr`）
	///     ⇒ 无窗口即可重排（无头测试可验），与基类 `IsWrapLayoutActive()` 的三条件**不同源**。
	void SetWordWrap(bool wrap);

	/// @brief 断行开关查询（★ Phase 29 批二 △5——公共 API +1 对的后半）
	[[nodiscard]] bool IsWordWrap() const noexcept;

	// ── Phase 50：行内 span 坐标命中、悬停光标覆盖与点击回调 ──

	using SpanClickCallback = std::function<void(const SpanHit&)>; ///< 行内 span 点击回调类型

	/// @brief 注册行内 span 点击回调（覆盖式：传空 = 解除注册）
	void SetOnSpanClick(SpanClickCallback callback);

	/// @brief 按控件局部坐标命中测试码点索引（Phase 50）
	/// @return 落在字符行框及字形 advance 盒内返回全局码点索引；空白区或越界返回 std::nullopt
	[[nodiscard]] virtual std::optional<std::size_t> HitTestCodepoint(Point localPos) const;

	/// @brief 按控件局部坐标命中测试激活的 TextSpan（Phase 50）
	/// @return 命中且该码点落在激活 span 内返回 SpanHit；否则返回 std::nullopt
	[[nodiscard]] std::optional<SpanHit> HitTestSpan(Point localPos) const;

	/// @brief 按控件局部坐标查询悬停光标形态（Phase 50：命中带 cursor 覆盖的 span 时返回该光标）
	[[nodiscard]] CursorShape GetCursorAt(int localX, int localY) const noexcept override;

protected:

	/// @brief 文本绘制位置（B3：对齐策略虚方法，不写死）
	/// @param textWidth 文本宽度——供派生类使用（水平居中需要；基类默认左对齐不用）
	/// @param lineHeight 行高——所有文本控件使用（垂直居中）
	/// @return 默认：水平左对齐 + 垂直居中（P7 定案）
	virtual Point CalculateTextPosition(int x, int y, float textWidth, float lineHeight) const;

	/// @brief 测量器解析接缝（9.8——ProgressBar ResolveAnimationManager 同构；仅服务 preferred 测量，不扩散）
	/// @details 正常运行 = Window 的 TextMeasurer（const 方法内 const_cast——GetLineHeight 先例）；
	/// 测试派生类 override 返回 FakeTextMeasurer；nullptr = 无窗口且未注入 → 调用方走 Widget 默认
	[[nodiscard]] virtual TextMeasurer* ResolveMeasurer() const;

	/// @brief 绘制文本（空文本跳过 → MeasureText 宽高 → CalculateTextPosition → DrawText）
	void DrawTextContent(PaintContext& ctx, int x, int y);

	/// @brief 文本内容变更标记（Phase 28 批二：preferred 指纹的失效唯一入口）
	/// @details `SetText` 双载调用；★ **子类直接改 `m_text` 的路径必须同样调用**
	///          （TextBox 的编辑/组合/Undo 站点）。★ Phase 38：它同时是 `TextBox` 行表键的
	///          **维 1**——旧失效布尔位退役后，行表的重建判据就是本 revision。
	///          递增 revision ⇒ 下一次 `GetPreferredSize` 指纹失配 ⇒ 重测（C28-5）。
	void MarkTextChanged() noexcept{ ++m_textRevision; }

	std::string m_text;

	/// @brief 文本样式（foreground + font）——所有文本控件的文字视觉唯一来源（Phase 9）
	TextStyle m_style;

protected:

	/// @brief 断行后的单行（★ Phase 29 D29-C：**码点区间**而非 string——布局零 substr/零拷贝）
	/// @details ★ Phase 38：本结构、`TextLayout`、`BuildTextLayout` 由 private **下移到 protected**
	///          ——第二个真实消费者 = `TextBox`（D38-A ⓐ：0 新增公共头 + protected 面 +3，
	///          优于「抽内部头」（公共头必须见 `m_wrapLayout` 的类型 ⇒ 依赖方向倒置）与「重写」（禁则字面集必漂移））。
	///          派生类只**读**输出；`GetTextLayout` / `IsWrapLayoutActive` / `BlockWidth` / 全部缓存字段仍 private。
	/// @brief 单行内的样式渲染切片（Phase 44，P1-1 基色解耦模型）
	struct RunSlice {
		std::size_t          startCp;               ///< 切片起始码点索引
		std::size_t          cpCount;               ///< 切片码点数
		float                width;                 ///< 切片测量宽度
		Font                 font;                  ///< 生效字体（族 + 字重 + 斜体 + 字号）
		std::optional<Color> color;                 ///< 切片前景色（std::nullopt 表示继承基色，绘制期解析）
		std::optional<Color> background;            ///< 切片背景底色（std::nullopt 表示不绘制底色）
		bool                 strikethrough = false; ///< 是否绘制删除线（Phase 50）
		bool                 underline     = false; ///< 是否绘制下划线（Phase 50）
	};

	struct TextLine{
		std::size_t          startCp = 0;    ///< 行首码点索引（**绝对**——相对全串）
		std::size_t          cpCount = 0;    ///< 本行码点数（**已做尾部空白裁剪**——D29-Ⅰ ⑥；★ 口径不变 = 红线②）
		float                width = 0.0f;   ///< 本行宽（DIP——由扫描状态直接得到，**非** per-line MeasureText）
		std::size_t          ownedEnd = 0;   ///< ★ Phase 38 新增
		std::vector<RunSlice> runs{};         ///< ★ Phase 44：行内 run 序列（非 spans 态为空，默认初始化）
	};

	/// @brief 断行布局结果（★ D29-C 共享 TextLayout：`GetPreferredSize` 与 `DrawTextContent` 双消费端）
	struct TextLayout{
		std::vector<TextLine> lines;   ///< 逐行区间（空行 = cpCount 0——D29-Ⅴ；绘制跳过）
		float totalHeight = 0.0f;      ///< `lines.size() × 行高`——含空行（占行高零命令）
	};

	/// @brief 断行布局（★ Phase 29 批二 △5——D29-Ⅰ 状态机正式化；★ Phase 38：**+`text` 参数**）
	/// @param measurer  测量器（`FitText`/`LineHeight` 来源——与绘制**同源**）
	/// @param text      参与布局的串（★ 折行**只吃显示串**：`TextBox` 传 `BuildDisplayText()`；
	///                  `Label` 侧唯一调用点传 `m_text` ⇒ 输出逐位不变 = 红线②）
	/// @param maxWidth  可用宽（DIP = `GetWidth()`；**<= 0 不得传入**——调用方已退化单行）
	/// @return 布局结果；空文本 ⇒ 1 个空行（`lines.size()` == 1——「零行」会让 preferred 高度归零）
	[[nodiscard]] TextLayout BuildTextLayout(TextMeasurer& measurer,
	                                        const std::string& text, float maxWidth) const;

	/// @brief 文本版本（★ Phase 38 新增：`m_textRevision` 保持 private，派生类经此读）
	/// @details `TextBox` 的 10 维自比键用它做**维 1**（「行表是否过期」的第一判据）——
	///          比暴露 `m_text` 引用或 `MarkTextChanged` 更窄：只能读、不能写、不泄漏成员。
	[[nodiscard]] std::size_t TextRevision() const noexcept{ return m_textRevision; }

	// ── Phase 40：码点→字节偏移表（★ D40-B/D40-C/D40-L：基类持有、单写者、消费者懒建）──
	//    消费者 = BuildTextLayout 的局部表 / DrawTextContent / OnPaint / CaretIndexFromLineX。

	/// @brief 表身份 = **决定「串的字节」的 5 维**（与 `TextBox::LineKeyMatches` 的 12 维**不同**——后者管宽度）
	/// @details `byteOffsets[k]` 是纯 UTF-8 结构量：只取决于字符串的字节，
	///          与 font / dpi / wrapWidth / hasMeasurer / wrapRequested **全无关**（这些只影响**宽度**）
	///          ⇒ 5 维即充分（D40-C）。
	///          ★ 充分性的**前提**是「单写者」（D40-L）：表只能由 `EnsureCpByteOffsets` 写，
	///          否则两个不同的串可共享同一个键。
	struct ByteMapKey{
		std::size_t revision  = 0;       ///< 维 1：`TextRevision()`（`m_text` 每次变更递增）
		int         echo      = 0;       ///< 维 2：`EchoMode`（基类恒 0 = Normal；`TextBox` 才有 Password）
		bool        composing = false;   ///< 维 3：组合态（组合区间显示原文，字节与掩码不同）
		std::size_t compStart = 0;       ///< 维 4：组合起点（码点）
		std::size_t compLen   = 0;       ///< 维 5：组合长度（码点）
		bool operator==(const ByteMapKey&) const = default;   // C++20
	};

	/// @brief 当前串身份（protected virtual——`TextBox` override 补齐 echo / composing 三维）
	[[nodiscard]] virtual ByteMapKey CurrentByteMapKey() const;

	/// @brief 确保偏移表匹配 `text`（**全仓唯一写者**——D40-L）
	/// @details 键命中**且串长自洽** ⇒ 直接返回（0 分配 0 扫描）；否则重建。
	///          ★ 键命中但 `m_cpByteTextSize != text.size()` ⇒ **同键不同串**（内部不变量被破）：
	///          debug 下 `FRAMEWORK_ASSERT` 弹窗中止；**release 下不复用、直接重建**（正确性优先）。
	///          ★★ **绝不能用 `m_cpByteOffsets.back()` 比串长**：末段截断时末项会越过 `text.size()`
	///          （`"A\xC0"` → 末项 3 > 2）⇒ 对**合法输入**假阳（D-10）。
	void EnsureCpByteOffsets(const std::string& text) const;

	/// @brief 读表项（**唯一读法**——禁止裸下标散在消费站点）
	/// @param cpIndex 码点索引；★ **超出末项时钳制到末项**（**不** assert）——见 `TextWidget.cpp`
	///                `OffsetAt` 的等价性证明（消费方给的是 `cps` 空间索引，可 > count）
	[[nodiscard]] std::size_t ByteOffsetAt(std::size_t cpIndex) const;

	/// @brief 判断当前 styled spans 是否处于激活状态（C44-8 串内容身份自检护栏）
	[[nodiscard]] bool HasActiveSpans() const noexcept {
		return !m_spans.empty() && m_styledTextIdentity == m_text;
	}

	/// @brief 样式版本号（Phase 44，派生类 TextBox 行表缓存使用）
	[[nodiscard]] std::size_t StyledTextRevision() const noexcept {
		return m_styledTextRevision;
	}

	/// @brief 布局/绘制 span 激活判据的单一真相源（Phase 45 J1–J3）。基类 ≡ HasActiveSpans()。
	[[nodiscard]] virtual bool SpansActiveForLayout() const { return HasActiveSpans(); }

	/// @brief 行框/基线守卫判据——是否存在**改变解析后 `Font`**（`family`/`weight`/`italic`/`size`
	///        任一维）且非空的 span（#91 / REQ-23 扩维；纯 `foreground` 覆盖仍返回 false）。
	/// @details 判据 = `ResolveRunFont(base, style)` 与 `base` 四字段比较 ⇒ 与绘制侧逐 run
	///          是否真的要换字体严格同源；非空但解析结果等同基字体（如重复声明同 family）不触发。
	[[nodiscard]] bool LineBoxGuardActive() const;

	/// @brief 行框字体（A′ 最大者；仅改变解析字体之 span 触发，否则 = 基字体）。不是 ResolveRunFont 的产物，
	///        而是同一 run 字体集合上的兄弟概念（不同选取规则）。
	[[nodiscard]] Font EffectiveLineBoxFont(TextMeasurer& measurer) const;

	/// @brief 行底部下伸溢出保护余量（#92 / REQ-24：max(0, boxA + maxRunDescent - lineHeight)）
	/// @details 仅扩大外包首选高、视觉居中参考总高与滚动上限；行距 LineHeight 步进保持不变。
	[[nodiscard]] float EffectiveBottomOverhang(TextMeasurer& measurer) const;

	/// @brief span → 字形字体（唯一组装点；RunSlice.font 与行框集合共用；Phase 45）
	[[nodiscard]] static Font ResolveRunFont(const Font& base, const SpanStyle& s);

	/// @brief 将指定码点区间拆解为连续覆盖的 RunSlice 序列（基于局部表，绝不写基类成员，守护 D40-L-1）
	std::vector<RunSlice> BuildRunsForRange(
	    TextMeasurer& measurer, const std::string& textSource,
	    const std::vector<std::uint32_t>& byteOffsets,
	    std::size_t startCp, std::size_t endCp) const;

	/// @brief 测量指定码点区间的样式总宽
	float MeasureStyledRangeWidth(
	    TextMeasurer& measurer, const std::string& textSource,
	    const std::vector<std::uint32_t>& byteOffsets,
	    std::size_t startCp, std::size_t endCp) const;

	/// @brief 发射整行 span 底色矩形（Phase 48，先于同帧文本/选区绘制）
	/// @note static 而非 const 成员：不读取 m_cpByteOffsets 偏移表；不加 noexcept（内部调用 DrawRect 可能分配 vector）
	static void EmitRunBackgrounds(
	    PaintContext& ctx, const std::vector<RunSlice>& runs,
	    float startX, float lineY, float lineHeight);

	/// @brief 发射整行 styled runs 文本（Phase 48，三通路复用，消除重复循环）
	/// @note const 成员：需读取本类经 EnsureCpByteOffsets 建立的 ByteOffsetAt
	void EmitRunTexts(
	    PaintContext& ctx, TextMeasurer& measurer, const std::string& textSource,
	    const std::vector<RunSlice>& runs, float startX, float lineY,
	    const Color& baseColor, bool lineBoxActive, float boxAscent) const;

	/// @brief 发射整行 styled runs 文本装饰（strikethrough / underline，Phase 50，三通路复用）
	static void EmitRunDecorations(
	    PaintContext& ctx, TextMeasurer& measurer,
	    const std::vector<RunSlice>& runs, float startX, float lineY, float lineHeight,
	    const Color& baseColor, bool lineBoxActive, float boxAscent);

	/// @brief 按码点索引二分查找激活的 TextSpan（Phase 50）
	[[nodiscard]] const TextSpan* FindSpanAtCodepoint(std::size_t cpIndex) const noexcept;

	/// @brief 是否存在设置了 cursor 覆盖且非空的 span（Phase 50：用于 GetCursorAt 快路径剪枝）
	[[nodiscard]] bool HasCursorOverrideSpans() const noexcept { return m_hasCursorSpans; }

	/// @brief 在已建好偏移表的 runs 序列上按行内局部 X 定位码点（Phase 50，O(log N) 二分）
	[[nodiscard]] std::optional<std::size_t> HitTestRunsX(
	    TextMeasurer& measurer, const std::string& textSource,
	    const std::vector<RunSlice>& runs, float innerX) const;

	/// @brief 在已建好偏移表的纯文本区间 [startCp, endCp) 上按行内局部 X 定位码点（Phase 50，O(log N) 二分）
	[[nodiscard]] std::optional<std::size_t> HitTestPlainRangeX(
	    TextMeasurer& measurer, const std::string& textSource, const Font& font,
	    std::size_t startCp, std::size_t endCp, float innerX) const;

	void OnMouseButtonDown(const MouseButtonDownEvent& event) override;
	void OnMouseButtonUp(const MouseButtonUpEvent& event) override;

	/// @brief 行内 span 点击虚方法（D4 RaiseXxx 分离模式，Phase 50）
	virtual void OnSpanClick(const SpanHit& hit);

	/// @brief 行内 span 点击通知唯一出口
	void RaiseSpanClick(const SpanHit& hit);

	/// @brief 记录左键按下时命中的可交互 span（非空 id）；返回是否命中可交互 span
	bool BeginSpanPress(Point localPos);

	/// @brief 校验抬起并触发 span 点击；返回是否属于一次已跟踪的 span 按下（用于事件消费）
	bool CompleteSpanPress(Point localPos, bool allowFire, bool checkDragThreshold);

	/// @brief 清除正在跟踪的 span 按下状态
	void ResetSpanPress() noexcept;

	/// @brief 码点→字节偏移表：`m_cpByteOffsets[k]` = 第 k 个码点的首字节偏移
	/// @details `size() == count + 1`（`count` 是 **`SequenceLength` 空间**的码点数，**不是** `cps.size()`）；
	///          末项 = 最后一次步进后的字节位——★ **末段截断时可越过 `text.size()`**
	///          （如 `"A\xC0"` → `[0,1,3]`，末项 3 > size 2；与 `CodepointIndexToByteOffset` 同形）
	mutable std::vector<std::uint32_t> m_cpByteOffsets;
	mutable bool        m_cpByteValid    = false;   ///< 表是否已建立
	mutable std::size_t m_cpByteTextSize = 0;       ///< ★ 建表时那条串的 `size()`（串身份自检用——
	                                                ///<   **绝不能用 `back()`**：末段截断时 `back() > size()`，D-10）
	mutable ByteMapKey  m_cpByteKey{};              ///< 建立表时的键

private:   // ← ★ Phase 38：原 `:99` 的 private 区**从这一行起**（上面三件已上移 protected）

	/// @brief preferred 内容测量实现（9.8——private：TextWidget 语义组成部分，非 cpp 匿名辅助）
	/// @details Label/Button 0 inset（§3.2 冻结）：{文本测量宽, 行高}——空文本 MeasureText 返回 {0,0} → 宽 0 诚实
	[[nodiscard]] Size DoMeasureText(TextMeasurer& measurer) const;

	/// @brief 布局缓存入口（★ C29-10：**五元组指纹显式列键**，入口每次判定）
	/// @details 键 = `(m_textRevision, font.size, font.family, dpi, GetWidth())`——任一变 ⇒ 重建。
	///          ★ 与 Phase 28 的 preferred 指纹（`m_prefValid`…）**正交两套**（盯防③）：
	///          wrap 分支不读不写 preferred 缓存，非 wrap 分支不读不写布局缓存。
	[[nodiscard]] const TextLayout& GetTextLayout(TextMeasurer& measurer) const;

	/// @brief wrap 路径可用性判定（本 cpp 的private helper——★ 三条件同时满足才走布局）
	[[nodiscard]] bool IsWrapLayoutActive() const noexcept;

	/// @brief 区块宽 = 最宽一行（供 `CalculateTextPosition` 的**水平**对齐用）
	/// @details ★ 不是 `GetWidth()`：水平对齐语义 = 「把**段落**当整体居中」（段落宽 = 最宽行）。
	///          ★ 每行自己的对齐（居中/右对齐）是 **O1 开放项**（#51③）——v1 每行左对齐，
	///          这是把段落当整体的自然选择（短末行左对齐而非居中）。
	[[nodiscard]] float BlockWidth(const TextLayout& layout) const noexcept;

	/// @brief 懒建并复用单行 runs 缓存（DrawTextContent 与 HitTestCodepoint 共享同源）
	[[nodiscard]] const std::vector<RunSlice>& EnsureSingleLineRuns(TextMeasurer& measurer) const;

	// ── Phase 28 批二：preferred 结果指纹短路（D28-B——TextWidget 层闭环，不做 Widget 通用缓存）──
	std::size_t m_textRevision = 0;      ///< 文本内容版本（`MarkTextChanged` 递增——唯一失效源之一）
	mutable bool m_prefValid = false;    ///< 指纹是否已建立（首次 GetPreferredSize 恒 miss）
	mutable Size m_prefCache{};          ///< 上次测量结果（有效时返回——零 measurer 调用）
	mutable std::size_t m_prefRevision = 0;   ///< 建立缓存时的文本版本
	mutable Font m_prefFont{};           ///< 建立缓存时的字体（值比较逐字段**含 weight**——Phase 36 K8-④；SetFont/SetStyle/ApplyTheme 无需 bump）
	mutable int m_prefDpi = 0;           ///< 建立缓存时的 DPI（`lround(GetDpiScale()*96)`——跨屏失效）

	// ── Phase 29 批二：断行开关 + wrap 布局缓存（D29-C / C29-10）──
	bool m_wordWrap = false;             ///< 断行开关（默认关 = 红线①）

	mutable TextLayout m_wrapLayout;         ///< 布局缓存（`m_wrapValid` 为真时有效）
	mutable bool m_wrapValid = false;        ///< 布局指纹是否已建立
	mutable std::size_t m_wrapRevision = 0;  ///< 建立缓存时的文本版本（C29-10 键维 1）
	mutable Font m_wrapFont{};               ///< 建立缓存时的字体（键维 2/3/4——size + family + weight；Phase 36 K8-④）
	mutable int m_wrapDpi = 0;               ///< 建立缓存时的 DPI（键维 5）
	mutable int m_wrapWidth = 0;             ///< 建立缓存时的 `GetWidth()`（键维 6——宽度驱动重排，T29-3）

	// ── ★ Phase 44：段内内联样式状态与缓存 ──
	std::vector<TextSpan> m_spans;                  ///< 当前样式区间集合（规范化：有序、无重叠、码点有界）
	std::string           m_styledTextIdentity;     ///< 建立样式时的文本副本（C44-8：身份比对护栏）
	std::size_t           m_styledTextRevision = 0; ///< 样式版本号（SetStyledText 递增）

	// 非折行单行 runs 缓存（红线 2：保证 Paint 阶段 0 次额外测量，P1-2 补 DPI 维；Phase 50 补 Font 维）
	mutable std::vector<RunSlice> m_prefRuns;
	mutable std::size_t           m_prefRunsRevision = 0;
	mutable std::string           m_prefRunsIdentity;
	mutable int                   m_prefRunsDpi = 0;
	mutable Font                  m_prefRunsFont{};

	// preferred 高度指纹缓存的 span 版本维
	mutable std::size_t           m_prefSpanRevision = 0;

	// ── ★ Phase 50：span 交互状态 ──
	bool              m_hasCursorSpans         = false;
	SpanClickCallback m_onSpanClick;
	bool              m_spanPressActive        = false;
	Point             m_spanPressDownPos{};
	std::size_t       m_spanPressStartCp       = 0;
	std::size_t       m_spanPressCpCount       = 0;
	std::string       m_spanPressId;
	std::size_t       m_spanPressTextRevision  = 0;
	std::size_t       m_spanPressStyleRevision = 0;

};

}
