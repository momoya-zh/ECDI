#include "ECDI/Widget/TextWidget.h"

#include "ECDI/Core/ECDIAssert.h"   // ★ Phase 40：表设施的 FRAMEWORK_ASSERT（截断 / 串身份自检）
#include "ECDI/Core/Size.h"
#include "ECDI/Core/UTF8.h"     // ★ Phase 29 批二（D29-C）：CodepointIndexToByteOffset（码点区间 → 字节切片）
                                // ★ Phase 40：另加 DecodeCodepointAt（表构建的单源步进）
#include "ECDI/EventSystem/Input/Mouse/MouseButtonDownEvent.h"
#include "ECDI/EventSystem/Input/Mouse/MouseButtonUpEvent.h"
#include "ECDI/Render/PaintContext.h"
#include "ECDI/Render/TextMeasurer.h"
#include "ECDI/Theme/DefaultTheme.h"
#include "ECDI/Window/Window.h"
#include "Render/Utf8Decode.h"   // ★ Phase 29 D29-Ⅰ：`DecodeUtf8`（与测量/渲染链**共用同一解码**——
                                 //   两链各自解码会让「测宽」与「断行宽」在非法字节处分裂，S6）

#include <algorithm>
#include <cmath>     // std::lround（Phase 28 批二：DPI 指纹）
#include <cstdint>   // ★ Phase 40：std::uint32_t（表项）
#include <limits>    // ★ Phase 40：numeric_limits（偏移的半宽表项上界断言）
#include <utility>

namespace ECDI{

TextWidget::TextWidget(): m_text(){
	// Phase 9：默认构造也注入主题默认样式（生命周期契约——任何 Style 进入绘制前必须 ApplyTheme）
	ApplyTheme(GetDefaultTheme());
}

TextWidget::TextWidget(const std::string& text): m_text(text){
	// Phase 9：从主题注入默认样式（虚函数在基类构造期静态派发到 TextWidget::ApplyTheme——
	// Button/TextBox 派生类构造函数需再次调用以注入专属 Style）
	ApplyTheme(GetDefaultTheme());
}

TextWidget::TextWidget(std::string&& text): m_text(std::move(text)){
	ApplyTheme(GetDefaultTheme());
}

void TextWidget::SetText(const std::string& text){

	m_text = text;
	ResetSpanPress();

	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5）

	// ★ Phase 41（D41-5）：**只走重绘通道**——文本不改变几何，故**不置布局脏**。
	//   要让控件跟着文本变长，请显式 `AutoSize()`（它是尺寸的唯一动作入口）。
	//   ★ 本行同时兑现审计「条 65」：`SetText` 曾只 bump revision 而不请求重绘
	//   （非鼠标事件驱动的 UI 更新静默不刷新，与 M9 同族）。
	Invalidate();

}

void TextWidget::SetText(std::string&& text){

	m_text = std::move(text);
	ResetSpanPress();

	MarkTextChanged();   // Phase 28 批二：preferred 指纹失效（C28-5）

	// ★ Phase 41（D41-5）：同左值重载——只走重绘通道，不置布局脏（文本不改几何）。
	Invalidate();

}

const std::string& TextWidget::GetText() const noexcept{

	return m_text;

}

void TextWidget::SetTextColor(const Color& color){

	// 旧 API 转发（单一状态来源——经 SetStyle 产生 Override 标记，后续 ApplyTheme 不覆盖）
	TextStyleOverride style;
	style.foreground = color;
	SetStyle(style);

}

const Color& TextWidget::GetTextColor() const noexcept{

	return m_style.foreground.value;

}

void TextWidget::SetFont(const Font& font){

	// 旧 API 转发（单一状态来源——经 SetStyle 产生 Override 标记）
	TextStyleOverride style;
	style.font = font;
	SetStyle(style);

}

// ── Phase 9：主题应用与样式覆盖（D7——Apply 只更新未 Override 属性）────────

void TextWidget::ApplyTheme(const Theme& theme){

	TextStyle defaults = theme.GetTextStyle();   // 消费 GetTextStyle（非 GetLabelStyle——v1.1 修正）
	m_style.foreground.Apply(defaults.foreground.value);
	m_style.font.Apply(defaults.font.value);
	Invalidate();

}

void TextWidget::SetStyle(TextStyleOverride override){

	if (override.foreground) m_style.foreground.Set(*override.foreground);
	if (override.font)        m_style.font.Set(*override.font);
	Invalidate();

}

// ── Phase 29 批二：断行开关（△5）────────────────────────────────────────

void TextWidget::SetWordWrap(bool wrap){

	if (m_wordWrap == wrap)
	{
		return;   // 无变化 ⇒ 零失效（重复 SetWordWrap(true) 不打断缓存——T29-WRAP-3 同族）
	}
	m_wordWrap = wrap;

	// ★ **双缓存失效**（C29-10 / 盯防③）：两个缓存正交，本开关两套都影响 ⇒ 同置无效。
	//   （只置一个是经典漏失效：preferred 命中旧单行尺寸 ⇒ 高度不更新、观感 = 文字被裁）
	m_prefValid = false;
	m_wrapValid = false;

	Invalidate();   // 触发重绘（否则须等下一次别的失效才更新）

}

bool TextWidget::IsWordWrap() const noexcept{

	return m_wordWrap;

}

bool TextWidget::IsWrapLayoutActive() const noexcept{

	// ★ wrap 路径三条件同时满足（D29-Ⅰ「width≤0/无窗口 ⇒ 退化单行」）：
	//   ① 开关开；② **有限宽**（GetWidth() > 0——否则 preferred 无宽度来源，必然死循环）；
	//   ③ 有窗口（DPI 指纹来源——无窗口 ⇒ 指纹语义不完整，退回 Phase 28 不短路同族口径）。
	return m_wordWrap && GetWidth() > 0 && GetWindow() != nullptr;

}

// ── Phase 29 批二：断行分类（D29-Ⅱ / C29-7——**字面常量集**，确定性禁 locale/NLS）──

namespace{

/// @brief 行首禁则字符（闭标点族——不得**独占行首**）
bool IsLineStartForbidden(char32_t cp) noexcept{
	switch (cp){
	case 0x300D: return true;   // 」右角引号
	case 0x300F: return true;   // 』右白角引号
	case 0x3011: return true;   // 】右黑角引号
	case 0x3009: return true;   // 〉右单角引号
	case 0x300B: return true;   // 》右双角引号
	case 0x3001: return true;   // 、顿号
	case 0x3002: return true;   // 。句号
	case 0xFF09: return true;   // ）全角右圆括号
	case 0xFF0C: return true;   // ，全角逗号
	case 0xFF01: return true;   // ！全角叹号
	case 0xFF1F: return true;   // ？全角问号
	case 0xFF1B: return true;   // ；全角分号
	case 0xFF1A: return true;   // ：全角冒号
	case 0x2026: return true;   // …省略号
	default:     return false;
	}
}

/// @brief 行尾禁则字符（开括号族——不得**独占行尾**）
bool IsLineEndForbidden(char32_t cp) noexcept{
	switch (cp){
	case 0x300C: return true;   // 「左角引号
	case 0x300E: return true;   // 『左白角引号
	case 0x3010: return true;   // 【左黑角引号
	case 0x3008: return true;   // 〈左单角引号
	case 0x300A: return true;   // 《左双角引号
	case 0xFF08: return true;   // （全角左圆括号
	default:     return false;
	}
}

/// @brief CJK 主体字符（可作软断点的表意/假名文字）
/// @details ★ 不含标点区（U+3000–U+303F / U+FF00–U+FFEF）——标点的断行由**禁则**管（D29-Ⅱ），
///          两者不得互相抢：若把「。」也算主体，禁则就永远没机会生效。
bool IsCjkBody(char32_t cp) noexcept{
	return (cp >= 0x4E00 && cp <= 0x9FFF)      // CJK 统一表意文字
	    || (cp >= 0x3400 && cp <= 0x4DBF)       // 扩展 A
	    || (cp >= 0x20000 && cp <= 0x2FFFF)     // 扩展 B..（辅助平面）
	    || (cp >= 0x3040 && cp <= 0x309F)       // 平假名
	    || (cp >= 0x30A0 && cp <= 0x30FF);      // 片假名
}

/// @brief 「b 之前」是否为合法断点（即 `cps[b−1]` 是否可作断前字符）
/// @details 三类（D29-Ⅰ ③）：空格后（**消费**——分隔空格不进任何一行）· 连字符后（**保留前行**）·
///          CJK 主体后。★ 前两类索引语义相同（字符都留在本行），差别只在**内容裁剪**：
///          空格由尾部空白裁剪去掉、连字符保留。
bool IsSoftBreakBefore(char32_t prev) noexcept{
	return prev == U' ' || prev == U'-' || IsCjkBody(prev);
}

/// @brief 窗口 `[lineStart, hardEnd]` 内**最后一个**合法软断点（无 ⇒ `hardEnd` = 按字硬断）
std::size_t FindLastSoftBreak(const std::vector<char32_t>& cps,
                              std::size_t lineStart, std::size_t hardEnd){
	for (std::size_t b = hardEnd; b > lineStart; --b){
		if (IsSoftBreakBefore(cps[b - 1])){ return b; }
	}
	return hardEnd;
}

// ── Phase 40：码点→字节偏移表（★ D40-J：SequenceLength 空间；★ D-9：钳制单源）──────────

/// @brief 构建码点→字节偏移表（★ T1：`offsets[k] == CodepointIndexToByteOffset(text, k)`，逐位）
/// @details ★★ **跨 TU 契约（R40-12）**：步进量**只取 `DecodeCodepointAt` 的返回值**，
///          不得按 `lead` 自行重算——它返回的正是 `SequenceLength(lead)`（`Core/UTF8.cpp:65/86`），
///          与 `CodepointIndexToByteOffset` 的推进式**同一函数**。若哪天有人把
///          `DecodeCodepointAt` 的截断步进钳到 `size`，本表的等价性会**静默失效且不会编译报错**
///          ⇒ 唯一护栏是 T40-1 的 `"A\xC0"` 样本（必测）。
/// @note 末段截断时刻意**越过** `text.size()`（`"A\xC0"` 得 `[0,1,3]`）——做钳制反而与
///       `CodepointIndexToByteOffset` 不逐位对应（那是既有行为，见 R40-2）。
void BuildByteOffsets(const std::string& text, std::vector<std::uint32_t>& offsets){

	// 半宽表项：偏移上限 = 串字节数（本框架文本远 < 4 GiB）⇒ 越界只可能来自编程错误
	FRAMEWORK_ASSERT(text.size() <= (std::numeric_limits<std::uint32_t>::max)());

	offsets.clear();
	offsets.reserve(text.size() + 1);   // 上界（CJK 时明显过预留，但只在**重建**时一次，不是每行）
	std::size_t byte = 0;
	while (byte < text.size()){
		offsets.push_back(static_cast<std::uint32_t>(byte));
		char32_t cp = 0;
		byte += DecodeCodepointAt(text.data() + byte, text.size() - byte, cp);
	}
	offsets.push_back(static_cast<std::uint32_t>(byte));   // 末项（截断时可越过 size——同换算函数）
}

/// @brief 读表项（★ **钳制规则的唯一实现**——基类 `ByteOffsetAt` 与 `emitLine` 都转它，D-9）
/// @details `k` 可**超出末项**：行表 / `cps` 用的是 `DecodeUtf8` 空间的索引，而表只有
///          `count+1` 项，二者在「前导合法 + 续字节非法」的串上会 `cps.size() > count`
///          （探针：`"\xE0\x41\x41"` → `cps=2 / count=1`）⇒ 消费方**必然**会给出越界索引。
///          ★ 钳制**逐位等价**于旧行为（不是保守近似）：任意 `k ≥ count` 时
///          `CodepointIndexToByteOffset(text, k)` 恒等于 `offsets[count]`——两者步进式相同、
///          退出条件同为 `byteOffset >= text.size()`。（探针 8/8 样本验证，含 overlong 三档。）
std::size_t OffsetAt(const std::vector<std::uint32_t>& offsets, std::size_t k) noexcept{

	if (offsets.empty()){
		return 0;   // 未建表（理论上不可达——`BuildByteOffsets` 至少产出 1 项）
	}
	return offsets[(std::min)(k, offsets.size() - 1)];
}

std::vector<TextSpan> ClampAndValidateSpans(const std::vector<TextSpan>& input, std::size_t textCpCount) {
	std::vector<TextSpan> valid;
	valid.reserve(input.size());

	for (const auto& span : input) {
		if (span.cpCount == 0 || span.startCp >= textCpCount) {
			continue; // 过滤空区间与起始越界
		}
		TextSpan s = span;
		if (s.startCp + s.cpCount > textCpCount) {
			s.cpCount = textCpCount - s.startCp; // 钳制在合法码点上界内
		}
		valid.push_back(std::move(s));
	}

	// 采用 std::stable_sort 保持相同起点 span 的稳定顺序
	std::stable_sort(valid.begin(), valid.end(), [](const TextSpan& a, const TextSpan& b) {
		if (a.startCp != b.startCp) {
			return a.startCp < b.startCp;
		}
		return a.cpCount < b.cpCount;
	});

	// 去重叠：后到区间向后裁剪或剔除（优先采纳在先区间）
	std::vector<TextSpan> nonOverlapping;
	std::size_t currentEnd = 0;
	for (auto& s : valid) {
		if (s.startCp < currentEnd) {
			if (s.startCp + s.cpCount <= currentEnd) {
				continue; // 完全被前一 span 吞没
			}
			const std::size_t diff = currentEnd - s.startCp;
			s.startCp = currentEnd;
			s.cpCount -= diff;
		}
		currentEnd = s.startCp + s.cpCount;
		nonOverlapping.push_back(std::move(s));
	}

	return nonOverlapping;
}

}   // namespace

// ── Phase 40：表设施（单写者 + 命中自检，D40-L）────────────────────────────

TextWidget::ByteMapKey TextWidget::CurrentByteMapKey() const{

	// 基类无 echo / 组合 ⇒ 只有 revision 是变量（维 2-5 恒初值）
	return ByteMapKey{ m_textRevision, 0, false, 0, 0 };

}

void TextWidget::EnsureCpByteOffsets(const std::string& text) const{

	if (m_cpByteValid && m_cpByteKey == CurrentByteMapKey())
	{
		// ★ D40-L-3 串身份自检：键相同但表不是这个串的 ⇒ 内部不变量被破（同键不同串）
		//   ★★ D-10：比的是**建表时记下的串长**，**不是** `m_cpByteOffsets.back()`——
		//      末段截断时末项会**越过** size（`"A\xC0"` → back()=3 > size=2）⇒ 用 back() 会
		//      对**合法输入**假阳：debug 中止、release 每帧重建（静默废掉全部收益）。
		if (m_cpByteTextSize != text.size())
		{
			FRAMEWORK_ASSERT(m_cpByteTextSize == text.size());   // debug 中止
			// release 继续 ⇒ **不复用错串表**，落到下面重建
		}
		else
		{
			return;   // 命中 ⇒ 0 分配 0 扫描（正常路径）
		}
	}

	BuildByteOffsets(text, m_cpByteOffsets);
	m_cpByteTextSize = text.size();   // ★ D-10：连同表一起记
	m_cpByteKey      = CurrentByteMapKey();
	m_cpByteValid    = true;

}

std::size_t TextWidget::ByteOffsetAt(std::size_t cpIndex) const{

	// ★★ D-9：**钳制**而非 assert——消费方给的是 `cps` 空间索引，可 > count（见 `OffsetAt` 的等价性证明）
	return OffsetAt(m_cpByteOffsets, cpIndex);

}

Font TextWidget::ResolveRunFont(const Font& base, const SpanStyle& s) {
	Font f = base;
	if (s.family.has_value()) f.family = *s.family;
	if (s.weight.has_value()) f.weight = *s.weight;
	if (s.italic.has_value()) f.italic = *s.italic;
	if (IsEffectiveSizeOverride(s)) f.size = *s.size;
	return f;
}

namespace {

bool FontsEqual(const Font& a, const Font& b) {
	return a.size == b.size
		&& a.family == b.family
		&& a.weight == b.weight
		&& a.italic == b.italic;
}

} // namespace

bool TextWidget::LineBoxGuardActive() const {
	if (!SpansActiveForLayout()) return false;
	const Font& base = m_style.font.value;
	for (const auto& sp : m_spans) {
		if (sp.cpCount != 0 && !FontsEqual(ResolveRunFont(base, sp.style), base)) {
			return true;
		}
	}
	return false;
}

Font TextWidget::EffectiveLineBoxFont(TextMeasurer& m) const {
	const Font& base = m_style.font.value;
	if (!LineBoxGuardActive()) return base;
	constexpr float kEps = 1e-3f;
	Font  best   = base;
	float bestA  = m.Ascent(base);
	float bestLH = m.LineHeight(base);
	for (const auto& sp : m_spans) {
		if (sp.cpCount == 0) continue;
		const Font f = ResolveRunFont(base, sp.style);
		const float a = m.Ascent(f);
		if (a > bestA + kEps) {
			best = f;
			bestA = a;
			bestLH = m.LineHeight(f);
		} else if (std::fabs(a - bestA) <= kEps) {
			const float lh = m.LineHeight(f);
			if (lh > bestLH) {
				best = f;
				bestA = a;
				bestLH = lh;
			}
		}
	}
	return best;
}

float TextWidget::EffectiveBottomOverhang(TextMeasurer& m) const {
	const Font& base = m_style.font.value;
	if (!LineBoxGuardActive()) {
		const float boxH = m.LineHeight(base);
		const float inkH = m.Ascent(base) + m.Descent(base);
		return (std::max)(0.0f, inkH - boxH);
	}
	const Font boxFont = EffectiveLineBoxFont(m);
	const float boxA = m.Ascent(boxFont);
	const float boxH = m.LineHeight(boxFont);
	float maxDesc = m.Descent(base);
	for (const auto& sp : m_spans) {
		if (sp.cpCount == 0) continue;
		maxDesc = (std::max)(maxDesc, m.Descent(ResolveRunFont(base, sp.style)));
	}
	return (std::max)(0.0f, boxA + maxDesc - boxH);
}

std::vector<TextWidget::RunSlice> TextWidget::BuildRunsForRange(
    TextMeasurer& measurer, const std::string& textSource,
    const std::vector<std::uint32_t>& byteOffsets,
    std::size_t startCp, std::size_t endCp) const {
	std::vector<RunSlice> runs;
	if (startCp >= endCp) {
		return runs;
	}

	const Font& baseFont = m_style.font.value;

	std::size_t cur = startCp;
	for (const auto& span : m_spans) {
		if (span.startCp >= endCp) {
			break;
		}
		const std::size_t spanEnd = span.startCp + span.cpCount;
		if (spanEnd <= cur) {
			continue;
		}

		// 填充 span 之前的间隙（使用基控件字体，颜色置 nullopt）
		if (span.startCp > cur) {
			const std::size_t gapEnd = (std::min)(span.startCp, endCp);
			const std::size_t b0 = OffsetAt(byteOffsets, cur);
			const std::size_t b1 = OffsetAt(byteOffsets, gapEnd);
			const float w = measurer.MeasureText(baseFont, textSource.substr(b0, b1 - b0)).width;
			runs.push_back(RunSlice{ cur, gapEnd - cur, w, baseFont, std::nullopt, std::nullopt, false, false });
			cur = gapEnd;
			if (cur >= endCp) {
				break;
			}
		}

		// 填充 span 覆盖部分
		const std::size_t rStart = (std::max)(cur, span.startCp);
		const std::size_t rEnd   = (std::min)(endCp, spanEnd);
		if (rEnd > rStart) {
			const Font rFont = ResolveRunFont(baseFont, span.style);
			const std::size_t b0 = OffsetAt(byteOffsets, rStart);
			const std::size_t b1 = OffsetAt(byteOffsets, rEnd);
			const float w = measurer.MeasureText(rFont, textSource.substr(b0, b1 - b0)).width;
			runs.push_back(RunSlice{
			    rStart, rEnd - rStart, w, rFont, span.style.foreground, span.style.background,
			    span.style.strikethrough.value_or(false),
			    span.style.underline.value_or(false)
			});
			cur = rEnd;
		}
	}

	// 填充末尾间隙
	if (cur < endCp) {
		const std::size_t b0 = OffsetAt(byteOffsets, cur);
		const std::size_t b1 = OffsetAt(byteOffsets, endCp);
		const float w = measurer.MeasureText(baseFont, textSource.substr(b0, b1 - b0)).width;
		runs.push_back(RunSlice{ cur, endCp - cur, w, baseFont, std::nullopt, std::nullopt, false, false });
	}

	return runs;
}

void TextWidget::EmitRunBackgrounds(
    PaintContext& ctx, const std::vector<RunSlice>& runs,
    float startX, float lineY, float lineHeight) {
	float bgX = startX;
	for (const auto& run : runs) {
		// 前提：零码点 run 恒有 width == 0（BuildRunsForRange 仅对非空切片推入），跳过安全
		if (run.cpCount == 0) continue;
		if (run.background.has_value() && run.width > 0.0f) {
			ctx.DrawRect(Rect{ bgX, lineY, run.width, lineHeight }, *run.background);
		}
		bgX += run.width;
	}
}

void TextWidget::EmitRunTexts(
    PaintContext& ctx, TextMeasurer& measurer, const std::string& textSource,
    const std::vector<RunSlice>& runs, float startX, float lineY,
    const Color& baseColor, bool lineBoxActive, float boxAscent) const {
	float runX = startX;
	for (const auto& run : runs) {
		if (run.cpCount == 0) continue;
		const std::size_t b0 = ByteOffsetAt(run.startCp);
		const std::size_t b1 = ByteOffsetAt(run.startCp + run.cpCount);
		const Color runColor = run.color.value_or(baseColor);
		const float runY = lineBoxActive
			? (lineY + boxAscent - measurer.Ascent(run.font))
			: lineY;
		ctx.DrawText(Point{ runX, runY }, textSource.substr(b0, b1 - b0), runColor, run.font);
		runX += run.width;
	}
}

void TextWidget::EmitRunDecorations(
    PaintContext& ctx, TextMeasurer& measurer,
    const std::vector<RunSlice>& runs, float startX, float lineY, float lineHeight,
    const Color& baseColor, bool lineBoxActive, float boxAscent) {
	float runX = startX;
	for (const auto& run : runs) {
		if (run.cpCount == 0) continue;
		if ((run.strikethrough || run.underline) && run.width > 0.0f) {
			const Color runColor = run.color.value_or(baseColor);
			const float runAscent = measurer.Ascent(run.font);
			const float runY = lineBoxActive
				? (lineY + boxAscent - runAscent)
				: lineY;
			const float baselineY = runY + runAscent;
			const float thickness = (std::max)(1.0f, std::floor(run.font.size / 14.0f + 0.5f));
			if (run.strikethrough) {
				const float strikeY = std::floor(baselineY - runAscent * 0.34f);
				ctx.DrawRect(Rect{ runX, strikeY, run.width, thickness }, runColor);
			}
			if (run.underline) {
				const float rawUnderlineY = std::floor(baselineY + (std::max)(1.0f, std::floor(run.font.size * 0.1f + 0.5f)));
				const float maxUnderlineY = lineY + lineHeight - thickness;
				const float underlineY = (std::max)(lineY, (std::min)(rawUnderlineY, maxUnderlineY));
				ctx.DrawRect(Rect{ runX, underlineY, run.width, thickness }, runColor);
			}
		}
		runX += run.width;
	}
}

float TextWidget::MeasureStyledRangeWidth(
    TextMeasurer& measurer, const std::string& textSource,
    const std::vector<std::uint32_t>& byteOffsets,
    std::size_t startCp, std::size_t endCp) const {
	const auto runs = BuildRunsForRange(measurer, textSource, byteOffsets, startCp, endCp);
	float totalW = 0.0f;
	for (const auto& r : runs) {
		totalW += r.width;
	}
	return totalW;
}



// ── Phase 29 批二：断行状态机（D29-Ⅰ——流水线序固定）──────────────────────

TextWidget::TextLayout TextWidget::BuildTextLayout(TextMeasurer& measurer,
                                                    const std::string& text, float maxWidth) const{

	TextLayout layout;
	const Font& font = m_style.font.value;
	const Font lineBoxFont = EffectiveLineBoxFont(measurer);
	const float lineHeight = measurer.LineHeight(lineBoxFont);

	// ★ 空文本 ⇒ 1 个空行（而非 0 行）：「零行」会让 preferred 高度归零、控件整块消失；
	//   D29-Ⅴ 的空行语义在空串上的自然延伸（T29-5 空串断言锚）。
	const std::vector<char32_t> cps = DecodeUtf8(text);
	if (cps.empty()){
		layout.lines.emplace_back(TextLine{ 0, 0, 0.0f, 0 });
		layout.totalHeight = lineHeight;
		return layout;
	}

	// ── ★ Phase 40（D40-L-1）：**局部**偏移表——供下面 `emitLine`（`[&]` lambda 天然可见）与
	//   5 参 `FitText` 用，**绝不写基类成员**。`BuildTextLayout` 的两个调用方喂**不同的串**
	//   （`TextBox.cpp` 的 `RecalculateLines` 喂掩码串 `BuildDisplayText()`；
	//    `TextWidget.cpp` 的 `GetTextLayout` 喂明文 `m_text`）⇒ 发布到基类会让
	//   「键相同、串不同」静默复用（掩码串 3N 字节 vs 明文 N 字节 ⇒ 切片越界）。
	//   插在 `cps.empty()` 早退之后：空串不需要表，可省一次构造。
	std::vector<std::uint32_t> byteOffsets;
	BuildByteOffsets(text, byteOffsets);

	// ★ emit 一行：区间 [lineStart, lineEnd) + 尾部空白裁剪 + **行宽来源**（D29-Ⅵ / v1.1 必修②）
	//   ——禁无条件对每行调 MeasureText；只在「发生过回退」（end != fitEnd）时补测一次
	//   （FT 侧即逐码点 memo 求和 = O(n)；GDI 侧 = 一次原生 extent，记 O5）。
	const auto emitLine = [&](std::size_t lineStart, std::size_t lineEnd,
	                          std::size_t fitEnd, float fitWidth){
		std::size_t end = lineEnd;
		while (end > lineStart && cps[end - 1] == U' ') { --end; }   // ⑥ 尾部空白裁剪

		const float width = (end == fitEnd)
			? fitWidth                                            // ★ 无回退 ⇒ 直接采用（零二次测量）
			: [&]{
				// ★ Phase 40：查局部表（O(1)）。`OffsetAt` **钳制**——`end` 是 `cps`(DecodeUtf8) 空间索引，
				//   在「前导合法 + 续字节非法」的串上可 > 表的码点数（`"\xE0\x41\x41"`：cps=2 / count=1）；
				//   钳到末项与旧行为 `CodepointIndexToByteOffset` 的退出行为**逐位等价**（见 `OffsetAt` 注释）。
				const std::size_t b0 = OffsetAt(byteOffsets, lineStart);
				const std::size_t b1 = OffsetAt(byteOffsets, end);
				return measurer.MeasureText(font, text.substr(b0, b1 - b0)).width;
			}();
		layout.lines.emplace_back(TextLine{ lineStart, end - lineStart, width, lineEnd });
	};

	// ── 第一步：显式 `\n` 切硬段（D29-Ⅴ）──
	// ★ `\n` 不属任何一行；段数 = `\n` 数 + 1 ⇒ 「A\n」= 2 段（第 2 段空 ⇒ 空行）——
	//   这正是 D29-Ⅴ「首/末行可为空行」语义的来源（T29-WRAP-1 断言锚）。
	std::vector<std::pair<std::size_t, std::size_t>> segments;   // [start, end) 码点区间
	{
		std::size_t segStart = 0;
		for (std::size_t i = 0; i < cps.size(); ++i){
			if (cps[i] == U'\n'){
				segments.emplace_back(segStart, i);
				segStart = i + 1;
			}
		}
		segments.emplace_back(segStart, cps.size());
	}

	const float limit = (std::max)(0.0f, maxWidth);

	for (const auto& seg : segments){
		const std::size_t segStart = seg.first;
		const std::size_t segEnd = seg.second;

		// ★ 空段 ⇒ 空 TextLine（D29-Ⅴ：占行高、绘制零命令）
		if (segStart >= segEnd){
			layout.lines.emplace_back(TextLine{ segStart, 0, 0.0f, segStart });
			continue;
		}

		std::size_t scan = segStart;   // 段内第一个未消费码点
		while (scan < segEnd){
			// ★ 三状态变量语义互斥（v1.1 评审必修①）：lineStart emit 前恒定 / lineEnd 禁则后终态 /
			//   scan 下一行起点——**不得**混用（原稿 scan 双含义 = off-by-one 与跳空格错误根源）。
			const std::size_t lineStart = scan;

		// ★ P1-1 串身份护栏：防 TextBox 传入显示串/掩码串时错贴明文 spans
		const bool hasSpans = SpansActiveForLayout() && (text == m_text);
		if (hasSpans) {
			// ── Phase 44（段内样式折行推进）：单调消费 run，复用 run.width（P1-4，复杂度 O(L·R)）──
			const auto candidateRuns = BuildRunsForRange(measurer, text, byteOffsets, scan, segEnd);

			float accumW = 0.0f;
			std::size_t hardEnd = scan;
			for (const auto& run : candidateRuns) {
				if (accumW + run.width <= limit) {
					accumW += run.width;
					hardEnd += run.cpCount;
				} else {
					const float remLimit = (std::max)(0.0f, limit - accumW);
					// ★ 真实 6 参 FitText 调用，获取 rFit.fitCp 与 rFit.width
					const TextFit rFit = measurer.FitText(run.font, text, hardEnd, remLimit, cps, byteOffsets);
					hardEnd += rFit.fitCp;
					accumW += rFit.width;
					break;
				}
			}

			if (hardEnd == scan && scan < segEnd) {
				hardEnd = scan + 1; // 推进保证：至少前进一字
			}

			if (hardEnd >= segEnd) {
				const auto lineRuns = BuildRunsForRange(measurer, text, byteOffsets, lineStart, segEnd);
				float lineWidth = 0.0f;
				for (const auto& r : lineRuns) lineWidth += r.width;
				layout.lines.emplace_back(TextLine{ lineStart, segEnd - lineStart, lineWidth, segEnd, lineRuns });
				break;
			}

			// 内联软断点回退与标点禁则四步链（P0-1 还原）
			std::size_t b = FindLastSoftBreak(cps, lineStart, hardEnd);
			if (b == lineStart) { b = lineStart + 1; }
			while (b > lineStart && IsLineEndForbidden(cps[b - 1])) { --b; }
			if (b == lineStart) { b = lineStart + 1; }
			while (b < segEnd && IsLineStartForbidden(cps[b])) { ++b; }

			// 尾部空白裁剪并生成最终有效 runs
			std::size_t lineEnd = b;
			while (lineEnd > lineStart && cps[lineEnd - 1] == U' ') { --lineEnd; }

			const auto lineRuns = BuildRunsForRange(measurer, text, byteOffsets, lineStart, lineEnd);
			float lineWidth = 0.0f;
			for (const auto& r : lineRuns) {
				lineWidth += r.width;
			}

			layout.lines.emplace_back(TextLine{ lineStart, lineEnd - lineStart, lineWidth, b, lineRuns });

			std::size_t nextScan = b;
			while (nextScan < segEnd && cps[nextScan] == U' ') { ++nextScan; }
			if (nextScan <= scan) { nextScan = scan + 1; }
			layout.lines.back().ownedEnd = nextScan;
			scan = nextScan;
		} else {
			// ── 非 spans 路径：100% 逐字保留原代码（红线 1 绝对保证，emitLine 与 TextLine 初始化 0 扰动）──
			const TextFit fit = measurer.FitText(font, text, scan, limit, cps, byteOffsets);
			const std::size_t hardEnd = scan + fit.fitCp;

			if (hardEnd >= segEnd){
				emitLine(lineStart, segEnd, hardEnd, fit.width);
				break;
			}

			std::size_t b = FindLastSoftBreak(cps, lineStart, hardEnd);
			if (b == lineStart) { b = lineStart + 1; }
			while (b > lineStart && IsLineEndForbidden(cps[b - 1])) { --b; }
			if (b == lineStart) { b = lineStart + 1; }
			while (b < segEnd && IsLineStartForbidden(cps[b])) { ++b; }

			emitLine(lineStart, b, hardEnd, fit.width);

			std::size_t nextScan = b;
			while (nextScan < segEnd && cps[nextScan] == U' ') { ++nextScan; }
			if (nextScan <= scan) { nextScan = scan + 1; }

			layout.lines.back().ownedEnd = nextScan;
			scan = nextScan;
		}
		}
	}

	// ★ totalHeight = lines.size() × 行高（含空行——D29-Ⅴ：空行占行高但零 DrawText 命令）
	layout.totalHeight = lineHeight * static_cast<float>(layout.lines.size());
	return layout;
}

const TextWidget::TextLayout& TextWidget::GetTextLayout(TextMeasurer& measurer) const{

	// ★ C29-10：**五元组指纹显式列键**——入口每次判定（不依赖任何 setter「记得清」）。
	//   (revision, font.weight, font.size, font.family, dpi, GetWidth())——六元组；Phase 36 批三 +weight（K8-④）。
	int dpi = 0;
	if (const Window* window = GetWindow())
	{
		dpi = static_cast<int>(std::lround(static_cast<double>(window->GetDpiScale()) * 96.0));
	}
	const int width = GetWidth();

	if (m_wrapValid && m_wrapRevision == m_textRevision
	    && m_wrapDpi == dpi
	    && m_wrapWidth == width
	    && m_wrapFont.size == m_style.font.value.size
	    && m_wrapFont.family == m_style.font.value.family
	    && m_wrapFont.weight == m_style.font.value.weight   // Phase 36 批三 K8-④：漏加 = 换字重不重排
	    && m_wrapFont.italic == m_style.font.value.italic)   // Phase 45 批一：加 italic
	{
		return m_wrapLayout;   // ★ 命中 ⇒ 零 FitText / 零 MeasureText 调用（T29-3 / T29-WRAP-3 锚）
	}

	m_wrapLayout = BuildTextLayout(measurer, m_text, static_cast<float>(width));   // ★ 红线②：Label 传真实串，输出逐位不变
	m_wrapRevision = m_textRevision;
	m_wrapFont = m_style.font.value;
	m_wrapDpi = dpi;
	m_wrapWidth = width;
	m_wrapValid = true;
	return m_wrapLayout;

}

float TextWidget::BlockWidth(const TextLayout& layout) const noexcept{

	float widest = 0.0f;
	for (const TextLine& line : layout.lines)
	{
		if (line.width > widest) { widest = line.width; }
	}
	return widest;

}

// ── 文本绘制（B3：对齐策略虚方法 + 统一绘制入口）────────────

Point TextWidget::CalculateTextPosition(int x, int y, float textWidth, float lineHeight) const{

	// 默认：水平左对齐 + 垂直居中（P7 定案；负 offsetY 合法不修正——控件比文本小是布局问题）
	(void)textWidth;

	const float offsetY = (static_cast<float>(GetHeight()) - lineHeight) / 2.0f;

	return Point{ static_cast<float>(x), static_cast<float>(y) + offsetY };

}

void TextWidget::DrawTextContent(PaintContext& ctx, int x, int y){

	// 空文本：零命令零绘制
	if (m_text.empty())
		return;

	TextMeasurer& measurer = ctx.GetTextMeasurer();   // ★ 与 MeasureText/LineHeight **同一实例**（同源）

	// ── Phase 29 批二：wrap 分支（C29-5：非 wrap 走下面 100% 原路径）──
	const bool activeSpans = SpansActiveForLayout();
	const Color& baseColor = m_style.foreground.value;

	if (IsWrapLayoutActive())
	{
		const TextLayout& layout = GetTextLayout(measurer);
		const Font lineBoxFont = EffectiveLineBoxFont(measurer);
		const float lineHeight = measurer.LineHeight(lineBoxFont);
		const float overhang = EffectiveBottomOverhang(measurer);

		const Point block = CalculateTextPosition(x, y, BlockWidth(layout), layout.totalHeight + overhang);
		EnsureCpByteOffsets(m_text);

		std::size_t row = 0;
		for (const TextLine& line : layout.lines)
		{
			const float lineY = block.y + static_cast<float>(row) * lineHeight;
			++row;
			if (line.cpCount == 0)
			{
				continue;
			}
			if (activeSpans && !line.runs.empty())
			{
				const bool lineBoxActive = LineBoxGuardActive();
				const float boxA = lineBoxActive ? measurer.Ascent(lineBoxFont) : 0.0f;
				EmitRunBackgrounds(ctx, line.runs, block.x, lineY, lineHeight);
				EmitRunTexts(ctx, measurer, m_text, line.runs, block.x, lineY, baseColor, lineBoxActive, boxA);
				EmitRunDecorations(ctx, measurer, line.runs, block.x, lineY, lineHeight, baseColor, lineBoxActive, boxA);
			}
			else
			{
				const std::size_t b0 = ByteOffsetAt(line.startCp);
				const std::size_t b1 = ByteOffsetAt(line.startCp + line.cpCount);
				ctx.DrawText(Point{ block.x, lineY }, m_text.substr(b0, b1 - b0), baseColor, m_style.font.value);
			}
		}
		return;
	}

	if (activeSpans)
	{
		const std::vector<RunSlice>& runs = EnsureSingleLineRuns(measurer);

		float totalW = 0.0f;
		for (const auto& r : runs)
		{
			totalW += r.width;
		}
		const Font lineBoxFont = EffectiveLineBoxFont(measurer);
		const float lineHeight = measurer.LineHeight(lineBoxFont);
		const float overhang = EffectiveBottomOverhang(measurer);
		const Point startPos = CalculateTextPosition(x, y, totalW, lineHeight + overhang);

		EnsureCpByteOffsets(m_text);
		const bool lineBoxActive = LineBoxGuardActive();
		const float boxA = lineBoxActive ? measurer.Ascent(lineBoxFont) : 0.0f;
		EmitRunBackgrounds(ctx, runs, startPos.x, startPos.y, lineHeight);
		EmitRunTexts(ctx, measurer, m_text, runs, startPos.x, startPos.y, baseColor, lineBoxActive, boxA);
		EmitRunDecorations(ctx, measurer, runs, startPos.x, startPos.y, lineHeight, baseColor, lineBoxActive, boxA);
		return;
	}

	// 零 spans 纯原路径
	const Size textSize = ctx.MeasureText(m_style.font.value, m_text);
	const float lineHeight = measurer.LineHeight(EffectiveLineBoxFont(measurer));
	const float overhang = EffectiveBottomOverhang(measurer);

	ctx.DrawText(
		CalculateTextPosition(x, y, textSize.width, lineHeight + overhang),
		m_text, m_style.foreground.value, m_style.font.value
	);

}

Size TextWidget::GetPreferredSize() const{

	// 9.8：有测量器（正常运行 Window / 测试注入）→ 内容测量；无 → 运行时 fallback 当前尺寸
	TextMeasurer* measurer = ResolveMeasurer();
	if (measurer == nullptr)
	{
		return Widget::GetPreferredSize();
	}

	// ── Phase 29 批二：wrap 分支（★ 与 Phase 28 指纹**正交**——盯防③，两缓存两分支）──
	// ★ 布局驱动 preferred = {GetWidth(), totalHeight}（D29-B）：宽由控件给（wrap 不自己造宽），
	//   高由行数定。★ 无有限宽 / 无窗口 ⇒ **退化单行**（走下面原路径——否则 preferred 无宽来源，
	//   AutoSize 会死循环：D29-B「wrap=true 无有限宽 ⇒ 退化单行」）。
	if (IsWrapLayoutActive())
	{
		const TextLayout& layout = GetTextLayout(*measurer);
		const float overhang = EffectiveBottomOverhang(*measurer);
		return Size{ static_cast<float>(GetWidth()), layout.totalHeight + overhang };
	}

	// ★ Phase 28 批二（D28-B/C28-5）：指纹短路——(revision, font, dpi) 任一变化 ⇒ miss。
	//   ★ 无窗口（无头测试 / FakeTextMeasurer 接缝）**不短路**：dpi 无来源且指纹语义不完整，
	//   退回现行为（Phase 7.2 无头测试体系零污染——契约 C28-5）。
	int dpi = 0;
	if (const Window* window = GetWindow())
	{
		dpi = static_cast<int>(std::lround(static_cast<double>(window->GetDpiScale()) * 96.0));
	}

	const bool activeSpans = SpansActiveForLayout();
	if (m_prefValid && dpi != 0 && m_prefRevision == m_textRevision
	    && m_prefDpi == dpi
	    && m_prefFont.size == m_style.font.value.size
	    && m_prefFont.family == m_style.font.value.family
	    && m_prefFont.weight == m_style.font.value.weight
	    && m_prefFont.italic == m_style.font.value.italic   // Phase 45 批一：加 italic
	    && (!activeSpans || m_prefSpanRevision == m_styledTextRevision))
	{
		return m_prefCache;
	}

	const Size measured = DoMeasureText(*measurer);

	if (dpi != 0)
	{
		m_prefCache = measured;
		m_prefRevision = m_textRevision;
		m_prefFont = m_style.font.value;
		m_prefDpi = dpi;
		if (activeSpans)
		{
			m_prefSpanRevision = m_styledTextRevision; // ★ N1-3 保存语句，防止有窗口时恒 miss
		}
		m_prefValid = true;
	}
	return measured;

}

TextMeasurer* TextWidget::ResolveMeasurer() const{

	// const 方法内 GetWindow() 返回 const Window*——GetTextMeasurer 非 const，只读测量经 const_cast（GetLineHeight 同款先例）
	if (Window* window = const_cast<Window*>(GetWindow()))
		return &window->GetTextMeasurer();
	return nullptr;

}

Size TextWidget::DoMeasureText(TextMeasurer& measurer) const{

	if (SpansActiveForLayout())
	{
		EnsureCpByteOffsets(m_text);
		const auto runs = BuildRunsForRange(measurer, m_text, m_cpByteOffsets, 0, DecodeUtf8(m_text).size());
		float totalW = 0.0f;
		for (const auto& r : runs)
		{
			totalW += r.width;
		}
		// I44-7（Phase 45 取代）：行高恒来自同一个助手 EffectiveLineBoxFont（单源性保留，源由基字体改为有效行框字体）；
		// 原意「不得由整段 MeasureText 高度反推」仍满足。
		const float lineHeight = measurer.LineHeight(EffectiveLineBoxFont(measurer));
		const float overhang = EffectiveBottomOverhang(measurer);
		return Size{ totalW, lineHeight + overhang };
	}

	const Size textSize = measurer.MeasureText(m_style.font.value, m_text);
	const float lineHeight = measurer.LineHeight(EffectiveLineBoxFont(measurer));
	const float overhang = EffectiveBottomOverhang(measurer);
	return Size{ textSize.width, lineHeight + overhang };

}

void TextWidget::SetStyledText(const std::string& text, const std::vector<TextSpan>& spans) {
	if (m_text == text && m_spans == spans && m_styledTextIdentity == text) {
		return; // 无变更早退
	}

	// ── 严格遵循 Step 1-6 顺序（初设 P1-B 修正）──
	// Step 1: 文本赋值
	m_text = text;
	ResetSpanPress();

	// Step 2: 触发变更通知与 revision 递增（与 SetText 同序）
	MarkTextChanged();

	// Step 3: 单趟独立 DecodeUtf8 解码码点空间并钳制 spans（绝不复用依赖旧 revision 的表）
	const std::size_t cpCount = DecodeUtf8(m_text).size();
	m_spans = ClampAndValidateSpans(spans, cpCount);
	m_hasCursorSpans = std::any_of(m_spans.begin(), m_spans.end(), [](const TextSpan& s) {
		return s.cpCount > 0 && s.style.cursor.has_value();
	});

	// Step 4: 记录串身份副本与样式版本
	m_styledTextIdentity = m_text;
	++m_styledTextRevision;

	// Step 5: 使单行 runs 缓存与 preferred 缓存失效
	m_prefRunsRevision = 0;
	m_prefRunsIdentity.clear();
	m_prefRunsDpi = 0;
	m_prefRunsFont = Font{};
	m_prefValid = false;
	m_wrapValid = false;

	// Step 6: 触发重排与重绘
	Invalidate();
}

void TextWidget::SetStyledText(std::string&& text, const std::vector<TextSpan>& spans) {
	m_text = std::move(text);
	ResetSpanPress();
	MarkTextChanged();
	const std::size_t cpCount = DecodeUtf8(m_text).size();
	m_spans = ClampAndValidateSpans(spans, cpCount);
	m_hasCursorSpans = std::any_of(m_spans.begin(), m_spans.end(), [](const TextSpan& s) {
		return s.cpCount > 0 && s.style.cursor.has_value();
	});
	m_styledTextIdentity = m_text;
	++m_styledTextRevision;
	m_prefRunsRevision = 0;
	m_prefRunsIdentity.clear();
	m_prefRunsDpi = 0;
	m_prefRunsFont = Font{};
	m_prefValid = false;
	m_wrapValid = false;
	Invalidate();
}

const std::vector<TextWidget::RunSlice>& TextWidget::EnsureSingleLineRuns(TextMeasurer& measurer) const {
	int dpi = 0;
	if (const Window* window = GetWindow()) {
		dpi = static_cast<int>(std::lround(static_cast<double>(window->GetDpiScale()) * 96.0));
	}
	if (m_prefRunsRevision != m_styledTextRevision
	    || m_prefRunsIdentity != m_text
	    || m_prefRunsDpi != dpi
	    || !FontsEqual(m_prefRunsFont, m_style.font.value)) {
		EnsureCpByteOffsets(m_text);
		m_prefRuns = BuildRunsForRange(measurer, m_text, m_cpByteOffsets, 0, DecodeUtf8(m_text).size());
		m_prefRunsRevision = m_styledTextRevision;
		m_prefRunsIdentity = m_text;
		m_prefRunsDpi = dpi;
		m_prefRunsFont = m_style.font.value;
	}
	return m_prefRuns;
}

const TextSpan* TextWidget::FindSpanAtCodepoint(std::size_t cpIndex) const noexcept {
	if (!SpansActiveForLayout() || m_spans.empty()) {
		return nullptr;
	}
	const auto it = std::upper_bound(
	    m_spans.begin(), m_spans.end(), cpIndex,
	    [](std::size_t cp, const TextSpan& s) { return cp < s.startCp; });
	if (it == m_spans.begin()) {
		return nullptr;
	}
	const TextSpan& candidate = *std::prev(it);
	if (cpIndex >= candidate.startCp && cpIndex < candidate.startCp + candidate.cpCount) {
		return &candidate;
	}
	return nullptr;
}

std::optional<std::size_t> TextWidget::HitTestPlainRangeX(
    TextMeasurer& measurer, const std::string& textSource, const Font& font,
    std::size_t startCp, std::size_t endCp, float innerX) const {
	if (startCp >= endCp || innerX < 0.0f) {
		return std::nullopt;
	}
	const std::size_t bStart = ByteOffsetAt(startCp);
	const std::size_t bEnd = ByteOffsetAt(endCp);
	const float totalW = measurer.MeasureText(font, textSource.substr(bStart, bEnd - bStart)).width;
	if (innerX >= totalW) {
		return std::nullopt;
	}
	const std::size_t count = endCp - startCp;
	if (count == 1) {
		return startCp;
	}
	std::size_t lo = 0;
	std::size_t hi = count;
	while (lo + 1 < hi) {
		const std::size_t mid = lo + (hi - lo) / 2;
		const std::size_t bMid = ByteOffsetAt(startCp + mid);
		const float prefixW = measurer.MeasureText(font, textSource.substr(bStart, bMid - bStart)).width;
		if (innerX < prefixW) {
			hi = mid;
		} else {
			lo = mid;
		}
	}
	return startCp + lo;
}

std::optional<std::size_t> TextWidget::HitTestRunsX(
    TextMeasurer& measurer, const std::string& textSource,
    const std::vector<RunSlice>& runs, float innerX) const {
	if (innerX < 0.0f) {
		return std::nullopt;
	}
	float runX = 0.0f;
	for (const auto& run : runs) {
		if (run.cpCount == 0 || run.width <= 0.0f) {
			runX += run.width;
			continue;
		}
		if (innerX < runX + run.width) {
			const float localRunX = innerX - runX;
			if (run.cpCount == 1) {
				return run.startCp;
			}
			const std::size_t bRunStart = ByteOffsetAt(run.startCp);
			std::size_t lo = 0;
			std::size_t hi = run.cpCount;
			while (lo + 1 < hi) {
				const std::size_t mid = lo + (hi - lo) / 2;
				const std::size_t bMid = ByteOffsetAt(run.startCp + mid);
				const float prefixW = measurer.MeasureText(run.font, textSource.substr(bRunStart, bMid - bRunStart)).width;
				if (localRunX < prefixW) {
					hi = mid;
				} else {
					lo = mid;
				}
			}
			return run.startCp + lo;
		}
		runX += run.width;
	}
	return std::nullopt;
}

std::optional<std::size_t> TextWidget::HitTestCodepoint(Point localPos) const {
	if (m_text.empty()) {
		return std::nullopt;
	}
	TextMeasurer* measurer = ResolveMeasurer();
	if (measurer == nullptr) {
		return std::nullopt;
	}

	const bool activeSpans = SpansActiveForLayout();
	const Font lineBoxFont = EffectiveLineBoxFont(*measurer);
	const float lineHeight = measurer->LineHeight(lineBoxFont);
	if (lineHeight <= 0.0f) {
		return std::nullopt;
	}
	const float overhang = EffectiveBottomOverhang(*measurer);

	if (IsWrapLayoutActive()) {
		const TextLayout& layout = GetTextLayout(*measurer);
		if (layout.lines.empty()) {
			return std::nullopt;
		}
		const Point block = CalculateTextPosition(0, 0, BlockWidth(layout), layout.totalHeight + overhang);
		const float logicalY = localPos.y - block.y;
		if (logicalY < 0.0f) {
			return std::nullopt;
		}
		const std::size_t row = static_cast<std::size_t>(logicalY / lineHeight);
		if (row >= layout.lines.size()) {
			return std::nullopt;
		}
		const TextLine& line = layout.lines[row];
		if (line.cpCount == 0) {
			return std::nullopt;
		}
		const float innerX = localPos.x - block.x;
		if (innerX < 0.0f) {
			return std::nullopt;
		}
		EnsureCpByteOffsets(m_text);
		if (activeSpans && !line.runs.empty()) {
			return HitTestRunsX(*measurer, m_text, line.runs, innerX);
		}
		return HitTestPlainRangeX(*measurer, m_text, m_style.font.value, line.startCp, line.startCp + line.cpCount, innerX);
	}

	if (activeSpans) {
		const std::vector<RunSlice>& runs = EnsureSingleLineRuns(*measurer);
		float totalW = 0.0f;
		for (const auto& r : runs) {
			totalW += r.width;
		}
		const Point startPos = CalculateTextPosition(0, 0, totalW, lineHeight + overhang);
		if (localPos.y < startPos.y || localPos.y >= startPos.y + lineHeight) {
			return std::nullopt;
		}
		EnsureCpByteOffsets(m_text);
		return HitTestRunsX(*measurer, m_text, runs, localPos.x - startPos.x);
	}

	const Size textSize = measurer->MeasureText(m_style.font.value, m_text);
	const Point startPos = CalculateTextPosition(0, 0, textSize.width, lineHeight + overhang);
	if (localPos.y < startPos.y || localPos.y >= startPos.y + lineHeight) {
		return std::nullopt;
	}
	EnsureCpByteOffsets(m_text);
	const std::size_t totalCp = m_cpByteOffsets.empty() ? 0 : m_cpByteOffsets.size() - 1;
	return HitTestPlainRangeX(*measurer, m_text, m_style.font.value, 0, totalCp, localPos.x - startPos.x);
}

std::optional<SpanHit> TextWidget::HitTestSpan(Point localPos) const {
	const std::optional<std::size_t> cp = HitTestCodepoint(localPos);
	if (!cp.has_value()) {
		return std::nullopt;
	}
	const TextSpan* span = FindSpanAtCodepoint(*cp);
	if (span == nullptr) {
		return std::nullopt;
	}
	return SpanHit{ *cp, span->startCp, span->cpCount, span->id };
}

CursorShape TextWidget::GetCursorAt(int localX, int localY) const noexcept {
	if (!m_hasCursorSpans || !SpansActiveForLayout()) {
		return GetCursor();
	}
	try {
		const std::optional<std::size_t> cp = HitTestCodepoint(
		    Point{ static_cast<float>(localX), static_cast<float>(localY) });
		if (cp.has_value()) {
			const TextSpan* span = FindSpanAtCodepoint(*cp);
			if (span != nullptr && span->style.cursor.has_value()) {
				return *span->style.cursor;
			}
		}
	} catch (...) {
	}
	return GetCursor();
}

void TextWidget::SetOnSpanClick(SpanClickCallback callback) {
	m_onSpanClick = std::move(callback);
}

void TextWidget::OnSpanClick(const SpanHit& /*hit*/) {
}

void TextWidget::RaiseSpanClick(const SpanHit& hit) {
	OnSpanClick(hit);
	if (m_onSpanClick) {
		auto cb = m_onSpanClick;
		cb(hit);
	}
}

bool TextWidget::BeginSpanPress(Point localPos) {
	ResetSpanPress();
	const std::optional<SpanHit> hit = HitTestSpan(localPos);
	if (!hit.has_value() || hit->id.empty()) {
		return false;
	}
	m_spanPressActive        = true;
	m_spanPressDownPos       = localPos;
	m_spanPressStartCp       = hit->startCp;
	m_spanPressCpCount       = hit->cpCount;
	m_spanPressId            = hit->id;
	m_spanPressTextRevision  = m_textRevision;
	m_spanPressStyleRevision = m_styledTextRevision;
	return true;
}

bool TextWidget::CompleteSpanPress(Point localPos, bool allowFire, bool checkDragThreshold) {
	if (!m_spanPressActive) {
		return false;
	}
	const Point downPos              = m_spanPressDownPos;
	const std::size_t startCp        = m_spanPressStartCp;
	const std::size_t cpCount        = m_spanPressCpCount;
	const std::string id             = m_spanPressId;
	const std::size_t textRev        = m_spanPressTextRevision;
	const std::size_t styleRev       = m_spanPressStyleRevision;
	ResetSpanPress();

	if (!allowFire || textRev != m_textRevision || styleRev != m_styledTextRevision) {
		return true;
	}
	if (checkDragThreshold) {
		constexpr float kMaxSpanClickDragDip = 4.0f;
		const float dx = localPos.x - downPos.x;
		const float dy = localPos.y - downPos.y;
		if ((dx * dx + dy * dy) > (kMaxSpanClickDragDip * kMaxSpanClickDragDip)) {
			return true;
		}
	}
	const std::optional<SpanHit> hit = HitTestSpan(localPos);
	if (hit.has_value()
	    && hit->startCp == startCp
	    && hit->cpCount == cpCount
	    && hit->id == id) {
		RaiseSpanClick(*hit);
	}
	return true;
}

void TextWidget::ResetSpanPress() noexcept {
	m_spanPressActive        = false;
	m_spanPressDownPos       = Point{};
	m_spanPressStartCp       = 0;
	m_spanPressCpCount       = 0;
	m_spanPressId.clear();
	m_spanPressTextRevision  = 0;
	m_spanPressStyleRevision = 0;
}

void TextWidget::OnMouseButtonDown(const MouseButtonDownEvent& event) {
	if (event.GetButton() != MouseButton::Left || event.IsDoubleClick()) {
		ResetSpanPress();
		return;
	}
	const Point abs = GetAbsolutePosition();
	const Point localPos{
		static_cast<float>(event.GetMouseX()) - abs.x,
		static_cast<float>(event.GetMouseY()) - abs.y
	};
	if (BeginSpanPress(localPos) && m_onSpanClick) {
		event.SetHandled();
	}
}

void TextWidget::OnMouseButtonUp(const MouseButtonUpEvent& event) {
	if (event.GetButton() != MouseButton::Left) {
		ResetSpanPress();
		return;
	}
	if (!m_spanPressActive) {
		return;
	}
	if (m_onSpanClick) {
		event.SetHandled();
	}
	const Point abs = GetAbsolutePosition();
	const Point localPos{
		static_cast<float>(event.GetMouseX()) - abs.x,
		static_cast<float>(event.GetMouseY()) - abs.y
	};
	CompleteSpanPress(localPos, /*allowFire=*/true, /*checkDragThreshold=*/false);
}

}
