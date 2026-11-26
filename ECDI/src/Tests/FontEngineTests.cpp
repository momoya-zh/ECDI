#include "RunAllTests.h"
#include "TestFramework.h"

#include "Platform/Win32/Win32FontSource.h"   // 字体源（平台实现——测试可直接 include 内部件）
#include "Render/FontEngine.h"                // 内部件（Phase 26 批二）
#include "ECDI/Core/String.h"                 // WideToUTF8（T28-1/2 语料构造）
#include "ECDI/Core/UTF8.h"                   // CodepointIndexToByteOffset（T29-FIT-3 切片换算）

#include <cstdint>
#include <memory>
#include <string>

using namespace ECDI;

// ══════════════════════════════════════════════════════════════════════
// Phase 26 批二：FontEngine（FreeType 共享底层）—— T26-1..T26-6
// ══════════════════════════════════════════════════════════════════════
// ★ **纯 CPU、无窗口、无 GL**（DPI 经 SetDpi 直接注入）⇒ 无头可跑。
// ★ 判据说明：`MeasureText` / `LineHeight` 返回值恒为 **DIP** ⇒ ★ **对基准 DPI 近似不敏感**
//   （`width_px ∝ size·dpi/96`，折回 DIP 后与 dpi 无关）——这是 `TextMeasurer` 的既有契约，
//   T26-2 据此断言「近似不变」而非「按比例变」。

namespace{

/// @brief 建一个已注入 Win32 字体源、已设 DPI 的 `FontEngine`
std::unique_ptr<FontEngine> MakeEngine(int dpi)
{
	auto engine = std::make_unique<FontEngine>();
	engine->SetFontSource(std::make_unique<Win32FontSource>());
	engine->SetDpi(dpi);
	return engine;
}

/// @brief 计数替身：空 family ⇒ 预置的**真实**字体文件；其余一律解析失败（空串）
/// @details 供 T26-13 观测 `ResolveFile` 的调用次数——**缓存是否真命中**无法凭返回值判断，
///          只能数「底层探测被调了几次」。
class CountingFontSource final : public FontSource{
public:
	mutable int resolveCalls = 0;
	std::string goodPath;

	std::string ResolveFile(const std::string& family) const override{
		++resolveCalls;
		return family.empty() ? goodPath : std::string();
	}
};

}   // namespace

// ── T26-1：DIP → 物理像素的**唯一转换路径**（D26-2）────────────────────────────
void Test26PixelSize()
{
	auto engine = MakeEngine(96);
	const Font font{ 14.0f, "" };

	EXPECT_EQ(engine->PixelSize(font), 14);           // 96 ⇒ 恒等

	engine->SetDpi(120);
	EXPECT_EQ(engine->PixelSize(font), 18);           // lround(14·120/96) = lround(17.5) = 18
	EXPECT_EQ(engine->PixelSize(Font{ 16.0f, "" }), 20);

	engine->SetDpi(144);
	EXPECT_EQ(engine->PixelSize(font), 21);           // lround(14·144/96) = 21

	engine->SetDpi(0);                                // ★ fail-safe ⇒ 按 96
	EXPECT_EQ(engine->PixelSize(font), 14);

	engine->SetDpi(-7);                               // ★ 负数同样 fail-safe
	EXPECT_EQ(engine->PixelSize(font), 14);

	engine->SetDpi(96);                               // ★ 下限 1（字号 0 / 负不得产出 0）
	EXPECT_EQ(engine->PixelSize(Font{ 0.0f, "" }), 1);
	EXPECT_EQ(engine->PixelSize(Font{ -3.0f, "" }), 1);
}

// ── T26-2：测量稳定性 + DIP 返回值的 DPI 不敏感性 ──────────────────────────────
void Test26MeasureStableAndDpiInsensitive()
{
	auto engine = MakeEngine(96);
	const Font font{ 14.0f, "" };

	const Size a = engine->MeasureText(font, "Hello");
	EXPECT_TRUE(a.width > 0.0f);
	EXPECT_TRUE(a.height > 0.0f);

	const Size b = engine->MeasureText(font, "Hello");
	EXPECT_NEAR(a.width, b.width, 0.001f);            // ★ 同参 ⇒ 逐位一致
	EXPECT_NEAR(a.height, b.height, 0.001f);

	// ★ 换 DPI ⇒ 物理像素变，但**折回 DIP 后近似不变**（契约——见文件头说明）
	engine->SetDpi(144);
	const Size c = engine->MeasureText(font, "Hello");
	const float tolerance = a.width * 0.05f + 1.0f;
	EXPECT_NEAR(c.width, a.width, tolerance);
}

// ── T26-3：glyph bitmap cache 命中（**栅格化链**）────────────────────────────
void Test26GlyphCacheHit()
{
	auto engine = MakeEngine(96);
	const Font font{ 14.0f, "" };

	GlyphBitmap first;
	EXPECT_TRUE(engine->Glyph(font, U'A', first));
	const std::size_t afterFirst = engine->RasterizeCount();

	GlyphBitmap second;
	EXPECT_TRUE(engine->Glyph(font, U'A', second));
	EXPECT_EQ(engine->RasterizeCount(), afterFirst);   // ★ 命中 ⇒ **不重复栅格化**
	EXPECT_EQ(second.width, first.width);
	EXPECT_EQ(second.height, first.height);

	// ★ 换 pixelSize（经 DPI）⇒ 新 key ⇒ 重新栅格化
	engine->SetDpi(144);
	GlyphBitmap third;
	EXPECT_TRUE(engine->Glyph(font, U'A', third));
	EXPECT_EQ(engine->RasterizeCount(), afterFirst + 1);

	// ★ 无此字形 ⇒ false（不增计数）
	GlyphBitmap missing;
	EXPECT_FALSE(engine->Glyph(font, static_cast<char32_t>(0x10FFFF), missing));
	EXPECT_EQ(engine->RasterizeCount(), afterFirst + 1);
}

// ── T26-4：GlyphKey 严格弱序自洽（详设 §1.3 定稿 key）───────────────────────
void Test26GlyphKeyOrdering()
{
	const GlyphKey a{ 1, 36, 14, 0 };
	const GlyphKey b{ 1, 36, 14, 0 };

	EXPECT_FALSE(a < b);                              // ★ 全同 ⇒ 互不小于（等价）
	EXPECT_FALSE(b < a);

	const GlyphKey bySize{ 1, 36, 21, 0 };            // pixelSize 不同（★ DPI 经此入 key）
	EXPECT_TRUE(a < bySize);
	EXPECT_FALSE(bySize < a);

	const GlyphKey byFace{ 2, 36, 14, 0 };            // faceId 不同
	EXPECT_TRUE(a < byFace);

	const GlyphKey byGlyph{ 1, 37, 14, 0 };           // glyphIndex 不同
	EXPECT_TRUE(a < byGlyph);
}

// ── T26-5：metrics cache 命中 + **DPI 变化 ⇒ 缓存失效**（契约 C-7）────────────
void Test26MeasureCacheAndDpiInvalidation()
{
	auto engine = MakeEngine(120);
	const Font font{ 14.0f, "" };

	const std::size_t base = engine->MeasureTextCacheMissCount();
	EXPECT_EQ(base, static_cast<std::size_t>(0));     // 新建 ⇒ 零未命中

	const Size first = engine->MeasureText(font, "Cache-Probe");
	EXPECT_EQ(engine->MeasureTextCacheMissCount(), base + 1);

	const Size second = engine->MeasureText(font, "Cache-Probe");
	EXPECT_EQ(engine->MeasureTextCacheMissCount(), base + 1);   // ★ 命中（键含 text+size+family+dpi）
	EXPECT_NEAR(second.width, first.width, 0.001f);

	engine->MeasureText(font, "Other");                          // 换 text ⇒ miss
	EXPECT_EQ(engine->MeasureTextCacheMissCount(), base + 2);

	// ★ 换 DPI ⇒ **新 key ⇒ 未命中**（跨屏自动失效——契约 C-7）
	const Size beforeDpi = engine->MeasureText(font, "Cache-Probe");
	engine->SetDpi(144);
	const Size afterDpi = engine->MeasureText(font, "Cache-Probe");
	EXPECT_EQ(engine->MeasureTextCacheMissCount(), base + 3);
	EXPECT_NEAR(afterDpi.width, beforeDpi.width, beforeDpi.width * 0.05f + 1.0f);   // DIP ⇒ 近似不变
}

// ── T26-6：FontSource 解析语义（含「找不到 ⇒ 空串」的**不静默降级**契约）──────
void Test26FontSourceResolve()
{
	const Win32FontSource source;

	// ① 空 family ⇒ 默认 face（系统必有可用字体）
	const std::string fallback = source.ResolveFile(std::string());
	EXPECT_TRUE(!fallback.empty());

	// ② 不存在的名字 ⇒ **空串**（★ 由 FontEngine 回退默认 + **告警日志**，不静默降级）
	EXPECT_TRUE(source.ResolveFile("__ecdi_no_such_font__.ttf").empty());

	// ③ 默认 face 的**文件名**应可直查（本 Phase 的解析 = family 视作文件名）
	const std::size_t slash = fallback.find_last_of("\\/");
	if (slash != std::string::npos)
	{
		const std::string baseName = fallback.substr(slash + 1);
		EXPECT_EQ(source.ResolveFile(baseName), fallback);
	}
}

// ── T26-13：解析不到的 family **只探测一次**（★ v1.5 缺陷的回归锚点）──────────
// 背景：`FaceIdFor` 的 family 缓存原先在「回退到**已加载**的默认 face」这条路径上
//       **提前 return 而漏写 `familyCache`** ⇒ 该 family 永不入缓存 ⇒ 每个**新**的
//       `(text, size, family, dpi)` 都重新 `ResolveFile` + 重新告警（实机刷屏）。
// 判据：用**计数替身**观测 `ResolveFile` 调用次数 ⇒ 第二次查询必须**零新增**。
void Test26UnresolvedFamilyProbedOnce()
{
	// 真字体文件路径取自平台实现（前提同 T26-1..T26-6：本机需有可用系统字体）
	const std::string good = Win32FontSource{}.ResolveFile(std::string());
	if (good.empty())
	{
		return;   // 无系统字体 ⇒ 跳过（不制造假绿）
	}

	auto engine = std::make_unique<FontEngine>();
	engine->SetDpi(96);

	CountingFontSource* source = nullptr;
	{
		auto owned = std::make_unique<CountingFontSource>();
		owned->goodPath = good;
		source = owned.get();
		engine->SetFontSource(std::move(owned));
	}

	// ① ★ 关键前置：**先**加载默认 face。否则下面的回退会走「新建 face」分支（③/④ 本来
	//    就会写 familyCache），**掩盖**本缺陷。
	const FaceId def = engine->FaceIdFor(std::string());
	EXPECT_TRUE(def != 0);
	const int afterDefault = source->resolveCalls;          // 空 family ⇒ 解析 1 次

	// ② 首次查一个解析不到的 family ⇒ 探测 2 次（失败 + 回退默认），并回退到**默认 face**
	const FaceId bad = engine->FaceIdFor("__ecdi_no_such_family__.ttf");
	EXPECT_EQ(bad, def);                                    // ★ 回退到默认 face（且已告警，不静默换字体）
	EXPECT_EQ(source->resolveCalls, afterDefault + 2);

	// ③ ★★ 再查同一 family ⇒ **命中 familyCache** ⇒ **零新增探测**（修复前此处为 +4）
	const FaceId again = engine->FaceIdFor("__ecdi_no_such_family__.ttf");
	EXPECT_EQ(source->resolveCalls, afterDefault + 2);
	EXPECT_EQ(again, def);
}

// ══════════════════════════════════════════════════════════════════════
// Phase 28 批一：per-glyph advance memo —— T28-1 / T28-2
// ══════════════════════════════════════════════════════════════════════

/// 构造共享字形全集的两条长文本（同字母表、不同排列 ⇒ T2 的每个字形都在 T1 中出现过）
void MakeSharedGlyphPair(std::string& outT1, std::string& outT2)
{
	const std::wstring alphabet = L"Phase28视口剔除测量缓存绘制长文本成本abcdefg0123456789";
	std::wstring w1;
	std::wstring w2;
	// 步长与字母表长度互质 ⇒ 遍历全部字形（39 与 7/11 均互质）
	for (std::size_t i = 0; i < 1200; ++i)
	{
		w1 += alphabet[(i * 7 + i / alphabet.size()) % alphabet.size()];
	}
	for (std::size_t i = 0; i < 900; ++i)
	{
		w2 += alphabet[(i * 11 + 5) % alphabet.size()];
	}
	outT1 = WideToUTF8(w1);
	outT2 = WideToUTF8(w2);
}

// T28-1：advance memo——结果逐位一致 + **真命中**（热引擎零新增 FT load）
void Test28AdvanceMemoHitAndConsistency()
{
	const Font font{};   // 14 DIP 默认字体（空 family ⇒ SimSun——Phase 26 对齐）
	std::string t1;
	std::string t2;
	MakeSharedGlyphPair(t1, t2);

	auto hot = MakeEngine(120);
	const std::size_t n0 = hot->AdvanceMemoMissCount();
	const Size hotT1 = hot->MeasureText(font, t1);
	const std::size_t n1 = hot->AdvanceMemoMissCount();
	EXPECT_TRUE(n1 > n0);   // T1 首测 ⇒ 真实 FT load（memo 必然 miss）

	const Size hotT2 = hot->MeasureText(font, t2);
	const std::size_t n2 = hot->AdvanceMemoMissCount();
	EXPECT_TRUE(n2 == n1);   // ★ T2 字形全集 ⊆ T1 ⇒ 零新增 FT load（memo 真命中——观测缝）

	auto cold = MakeEngine(120);
	const Size coldT2 = cold->MeasureText(font, t2);
	EXPECT_TRUE(cold->AdvanceMemoMissCount() > 0);   // 冷引擎 T2 必然真实 load
	EXPECT_EQ(hotT2.width, coldT2.width);            // 结果逐位一致（float 精确同值）
	EXPECT_EQ(hotT2.height, coldT2.height);

	const Size coldT1 = cold->MeasureText(font, t1);
	EXPECT_EQ(hotT1.width, coldT1.width);
	EXPECT_EQ(hotT1.height, coldT1.height);
}

// T28-2：advance memo 上界满清——清空后语义不变（C28-3）
void Test28AdvanceMemoOverflowClear()
{
	const Font font{};
	// 9000 个连续 CJK 码点（U+4E00..U+717F，SimSun/MSYH 全覆盖）> 8192 ⇒ 满清至少一次
	std::wstring wide;
	for (std::uint32_t i = 0; i < 9000; ++i)
	{
		wide += static_cast<wchar_t>(0x4E00 + i);
	}
	const std::string giant = WideToUTF8(wide);

	auto a = MakeEngine(120);
	(void)a->MeasureText(font, giant);   // 触发上界满清
	const std::string probe = WideToUTF8(L"渲染缓存 Hello 123");
	const Size ra = a->MeasureText(font, probe);

	auto b = MakeEngine(120);
	const Size rb = b->MeasureText(font, probe);

	EXPECT_EQ(ra.width, rb.width);     // 满清后测量仍正确（缓存淘汰不改变语义）
	EXPECT_EQ(ra.height, rb.height);
}

// ══════════════════════════════════════════════════════════════════════
// Phase 29 批一：FontEngine::FitText（FT 生产路径）—— T29-FIT-3 / T29-FIT-4
// ══════════════════════════════════════════════════════════════════════
// ★ 核心判据 = **与 `MeasureText` 逐位一致**：批一实施时把 `MeasureText` 的 memo 循环体
//   提取为 `Impl::AdvanceOf`（`FitText` 共用）——若两方法漂移（flags / 哨兵 / 求和顺序），
//   「断行算出的宽」与「测出的宽」会失配（表现 = 断行位置与绘制错位）。以下断言即该前提的守卫。

// T29-FIT-3：FT FitText 与 MeasureText 逐位一致（含逐前缀切片）
void Test29FontEngineFitTextMatchesMeasure()
{
	const Font font{ 16.0f, "" };
	auto engine = MakeEngine(120);
	// ASCII + CJK + CJK 标点混排（多字节长度不齐 ⇒ 切片换算才有意义）。★ 码点数**实测导出**
	//   而非硬写——本组断言的是「两法一致」，不是「恰好 N 个」（硬写会随语料漂移成假失败）。
	const std::string text = WideToUTF8(L"Hello 世界。这是一个测试");
	const std::size_t totalCp = ByteOffsetToCodepointIndex(text, text.size());
	EXPECT_EQ(totalCp, static_cast<std::size_t>(15));   // 语料本身：6 ASCII + 2 CJK + 1 标点 + 6 CJK = 15

	// ① 放得下全部 ⇒ fitCp = 剩余码点数，width == MeasureText 全串宽（**逐位**）
	const Size full = engine->MeasureText(font, text);
	const TextFit all = engine->FitText(font, text, 0, 1e9f);
	EXPECT_EQ(all.fitCp, totalCp);
	EXPECT_EQ(all.width, full.width);

	// ② ★ **逐前缀**：对每个 startCp，切出 FitText 消费的那段，其宽 == MeasureText(该段)
	for (std::size_t start = 0; start < totalCp; ++start)
	{
		const TextFit fit = engine->FitText(font, text, start, 1e9f);
		const std::size_t byteStart = CodepointIndexToByteOffset(text, start);
		const std::size_t byteEnd = CodepointIndexToByteOffset(text, start + fit.fitCp);
		const Size slice = engine->MeasureText(font, text.substr(byteStart, byteEnd - byteStart));
		EXPECT_EQ(fit.width, slice.width);   // ★ 逐位相等
		EXPECT_EQ(fit.fitCp, totalCp - start);
	}
}

// T29-FIT-4：边界语义（越界 / 零宽 / 负宽 / 单调 / 恰好等于 / memo 零新增 load）
void Test29FontEngineFitTextBoundaries()
{
	const Font font{ 16.0f, "" };
	auto engine = MakeEngine(120);
	const std::string text = WideToUTF8(L"ABCDEFG");   // 7 个 ASCII 码点

	// ① startCp 越过串尾 ⇒ {0, 0}
	const TextFit past = engine->FitText(font, text, 99, 1000.0f);
	EXPECT_EQ(past.fitCp, static_cast<std::size_t>(0));
	EXPECT_EQ(past.width, 0.0f);

	// ② 零宽 / ③ 负宽（按 0 处理）⇒ 一个码点也放不下
	EXPECT_EQ(engine->FitText(font, text, 0, 0.0f).fitCp, static_cast<std::size_t>(0));
	EXPECT_EQ(engine->FitText(font, text, 0, -50.0f).fitCp, static_cast<std::size_t>(0));

	// ④ ★ 单调性 + 不超宽 + 至少 k 个（等宽 ASCII 前缀 ⇒ 恰 k 宽必放得下 k 个）
	const float oneChar = engine->MeasureText(font, std::string("A")).width;
	EXPECT_TRUE(oneChar > 0.0f);
	std::size_t previous = 0;
	for (std::size_t k = 1; k <= 7; ++k)
	{
		const float limit = oneChar * static_cast<float>(k);
		const TextFit fit = engine->FitText(font, text, 0, limit);
		EXPECT_TRUE(fit.fitCp >= previous);            // 单调不减
		EXPECT_TRUE(fit.width <= limit + 0.001f);      // 恒不超宽
		EXPECT_TRUE(fit.fitCp >= k);                    // 恰 k 宽 ⇒ 至少 k 个
		previous = fit.fitCp;
	}
	EXPECT_EQ(previous, static_cast<std::size_t>(7));

	// ⑤ 恰好一个字符宽 ⇒ 恰好放得下 1 个（严格 > 才断的边界）
	EXPECT_EQ(engine->FitText(font, text, 0, oneChar).fitCp, static_cast<std::size_t>(1));

	// ⑥ ★ memo 复用：热引擎重复 FitText **零新增 FT load**（O(n) 路径不重载字形——C29-9）
	const std::size_t missesBefore = engine->AdvanceMemoMissCount();
	(void)engine->FitText(font, text, 0, 1e9f);
	EXPECT_EQ(engine->AdvanceMemoMissCount(), missesBefore);
}

// ══════════════════════════════════════════════════════════════════════
// ★ 审计 #62 / H2：缺字形也必须给出 advance（测宽与画宽同源的接缝）
// ══════════════════════════════════════════════════════════════════════
// 缺陷：`GLRenderer::DrawText` 见 `glyphIndex == 0` 就 `continue`（笔位不推进），
//   而测量链 `Impl::AdvanceOf` 对 gid==0 **仍真加载 `.notdef`** 并返回其**非零** advance
//   ⇒「画出来的宽」比「测出来的宽」少一个 `.notdef` advance ⇒
//   **该字符之后的所有字形整体左移、互相重叠；TextBox 光标与已绘制文字错位**。
//   GDI 无此问题（`TextOutW` 真画 `.notdef` 并推进，与 `GetTextExtentPoint32W` 同源）。
// ★ 本测的**判别力**（为什么必须单独写）：断言的是 `AdvancePx` 对**缺字形**返回
//   **true** 且 advance **> 0** ——这正是修复前 `AdvanceOf` 不对外暴露、
//   且 GL 侧无法取到的值。若 `AdvancePx` 不复刻该行为（例如预判 gid==0 直接返 false），
//   本用例**必红**（判据与 GL 侧修复点一一对应，不是通用恒真式）。

// ── H2-①：缺字形 ⇒ `AdvancePx` 返回 true 且 advance > 0（★ 核心判别式）──────
void Test62AdvancePxForUnmappedGlyph()
{
	const Font font{};   // 空 family ⇒ SimSun（Phase 26 对齐）
	auto engine = MakeEngine(120);

	// ★ U+1F600（😀）：SimSun **完全不含** ⇒ glyphIndex == 0（真正的缺字形路径）
	const char32_t emoji = static_cast<char32_t>(0x1F600);
	EXPECT_TRUE(engine->GlyphIndex(font, emoji) == 0);   // 前置：确认它确实 unmapped

	long advance = 0;
	const bool ok = engine->AdvancePx(font, emoji, advance);

	// ★★ 修复前的行为 = 无法接通（`AdvanceOf` 私有、GL 无入口）⇒ 本用例随 `AdvancePx`
	//   的被删/降级立即红。两件事分别钉住：
	EXPECT_TRUE(ok);          // ① 缺字形不是"取不到 advance"——它必须给出 .notdef advance
	EXPECT_TRUE(advance > 0); // ② .notdef advance 非零（否则推进也无意义）
}

// ── H2-②：缺字形与已映射字形的 advance **同源**（与 `MeasureText` 一致）────────
//   ★ 这条是 H2 的**回归锚**：测宽链路已包含 .notdef advance；
//     本用例直接证明该 advance 正是 `MeasureText` 计进去的那一个
//     ⇒ 将来若有人改 `AdvanceOf`（如对 gid==0 也返 false），**本批与测宽侧同时红**。
void Test62AdvancePxConsistentWithMeasure()
{
	const Font font{};
	auto engine = MakeEngine(120);

	// 单字符串「A」 + 缺字形串：测「A😀」宽度 − 测「A」宽度 = 缺字形 advance（物理像素）
	const std::string base = WideToUTF8(L"A");
	const std::string withEmoji = WideToUTF8(L"A\U0001F600");

	const Size withoutIt = engine->MeasureText(font, base);
	const Size withIt = engine->MeasureText(font, withEmoji);

	long emojiAdvancePx = 0;
	EXPECT_TRUE(engine->AdvancePx(font, static_cast<char32_t>(0x1F600), emojiAdvancePx));

	// MeasureText 返回 DIP ⇒ 折算：px = dip · dpi / 96
	const float dpiToPx = 120.0f / 96.0f;
	const float deltaDip = withIt.width - withoutIt.width;
	const long deltaPx = static_cast<long>(deltaDip * dpiToPx);

	// ✓ 允许 1px 舍入差（DIP 折回 px 的 round-trip 误差，非语义差）
	EXPECT_TRUE(deltaPx >= emojiAdvancePx - 1 && deltaPx <= emojiAdvancePx + 1);
	EXPECT_TRUE(emojiAdvancePx > 0);   // 且 advance 确实非零（不是"零宽占位"的巧合）
}

// ── H2-③：**两个不同**缺字形 ⇒ 各自给出相同 advance（同一 .notdef）────────────
//   ★ 反向对照：证明 H2-① 的 `advance > 0` 不是"碰巧某个码点的字形刚好缺失但 TTF 的
//     `load` 走了别的路径"。两个互不相关的缺字形都应是同一个 `.notdef` 前进量。
void Test62AdvancePxSameNotdefForDifferentUnmapped()
{
	const Font font{};
	auto engine = MakeEngine(120);

	long a = 0, b = 0;
	const bool okA = engine->AdvancePx(font, static_cast<char32_t>(0x1F600), a);   // 😀 emoji
	const bool okB = engine->AdvancePx(font, static_cast<char32_t>(0x10FFFD), b);  // 私用区码点

	EXPECT_TRUE(okA && okB);
	EXPECT_TRUE(a > 0 && b > 0);
	EXPECT_EQ(a, b);   // ★ 同一 .notdef ⇒ 同一 advance（SimSun 下两者均 unmapped）
}

// ── H2-④：已映射字形 ⇒ `AdvancePx` 正常工作（正向基线，防止"只测缺字形"片面）──
void Test62AdvancePxForMappedGlyph()
{
	const Font font{};
	auto engine = MakeEngine(96);   // 96 ⇒ 像素数 = 逻辑点数（无换算，断言更直接）

	long a = 0;
	const bool ok = engine->AdvancePx(font, static_cast<char32_t>(L'A'), a);
	EXPECT_TRUE(ok);
	EXPECT_TRUE(a > 0);
	// 96 DPI 下与 `MeasureText` 的 DIP 值应当一致（同一链路）
	const Size w = engine->MeasureText(font, WideToUTF8(L"A"));
	EXPECT_TRUE(a >= static_cast<long>(w.width) - 1 && a <= static_cast<long>(w.width) + 1);
}

// ── 多字体回退链（Consolas + CJK / 符号混排）与回退源检查 ──
void TestFontFallbackChainCjkAndSymbol()
{
	auto engine = MakeEngine(96);
	const Font consolas{ 16.0f, "Consolas", 400, false };
	const FaceId primaryId = engine->FaceIdFor(consolas.family, consolas.weight, consolas.italic);
	EXPECT_TRUE(primaryId != 0);

	// ① Win32FontSource 提供非空回退字体列表
	const Win32FontSource src;
	EXPECT_TRUE(!src.FallbackFontFiles().empty());

	// ② Consolas 主 face 不含中文 '中'，但经回退链可解析并栅格化
	const char32_t cjk = U'\u4E2D';   // '中'
	EXPECT_EQ(engine->GlyphIndex(consolas, cjk), static_cast<std::uint32_t>(0));
	const FontEngine::ResolvedGlyph resolvedCjk = engine->ResolveGlyph(consolas, cjk);
	EXPECT_TRUE(resolvedCjk.faceId != 0);
	EXPECT_TRUE(resolvedCjk.faceId != primaryId);
	EXPECT_TRUE(resolvedCjk.glyphIndex != 0);

	GlyphBitmap cjkBmp;
	EXPECT_TRUE(engine->Glyph(consolas, cjk, cjkBmp));
	EXPECT_TRUE(cjkBmp.width > 0 && cjkBmp.height > 0 && cjkBmp.advance > 0.0f);

	// ③ 常用符号 ✔ (U+2714) 经回退链可解析并栅格化
	const char32_t check = static_cast<char32_t>(0x2714);
	const FontEngine::ResolvedGlyph resolvedCheck = engine->ResolveGlyph(consolas, check);
	EXPECT_TRUE(resolvedCheck.faceId != 0);
	EXPECT_TRUE(resolvedCheck.glyphIndex != 0);
	GlyphBitmap checkBmp;
	EXPECT_TRUE(engine->Glyph(consolas, check, checkBmp));
	EXPECT_TRUE(checkBmp.width > 0 && checkBmp.height > 0);

	// ④ 测宽与断行同源（Consolas 混排 ASCII + CJK + 符号）
	const std::string mixed = WideToUTF8(L"Hello \u4E16\u754C \u2714");
	const Size full = engine->MeasureText(consolas, mixed);
	const TextFit fitAll = engine->FitText(consolas, mixed, 0, 1e9f);
	EXPECT_EQ(fitAll.width, full.width);
	EXPECT_TRUE(full.width > engine->MeasureText(consolas, "Hello  ").width);

	// ⑤ 回退 face 继承字重/斜体样式（Bold+Italic 绑定到独立 FaceId）
	const Font consolasBoldItalic{ 16.0f, "Consolas", 700, true };
	const FontEngine::ResolvedGlyph resolvedStyled = engine->ResolveGlyph(consolasBoldItalic, cjk);
	EXPECT_TRUE(resolvedStyled.faceId != 0);
	EXPECT_TRUE(resolvedStyled.faceId != resolvedCjk.faceId);

	// ⑥ 全链均不含的私用区码点仍返回 glyphIndex == 0 且 Glyph 返回 false
	const char32_t pua = static_cast<char32_t>(0x10FFFD);
	const FontEngine::ResolvedGlyph resolvedPua = engine->ResolveGlyph(consolas, pua);
	EXPECT_EQ(resolvedPua.faceId, primaryId);
	EXPECT_EQ(resolvedPua.glyphIndex, static_cast<std::uint32_t>(0));
	GlyphBitmap puaBmp;
	EXPECT_FALSE(engine->Glyph(consolas, pua, puaBmp));
}

void ECDI::Test::RegisterFontEngineTests()
{
	GetTestRegistry().Add("FontEngine.PixelSize",          &Test26PixelSize);                      // T26-1
	GetTestRegistry().Add("FontEngine.MeasureStableAndDpi", &Test26MeasureStableAndDpiInsensitive); // T26-2
	GetTestRegistry().Add("FontEngine.GlyphCacheHit",      &Test26GlyphCacheHit);                  // T26-3
	GetTestRegistry().Add("FontEngine.GlyphKeyOrdering",   &Test26GlyphKeyOrdering);               // T26-4
	GetTestRegistry().Add("FontEngine.MeasureCacheAndDpi", &Test26MeasureCacheAndDpiInvalidation); // T26-5
	GetTestRegistry().Add("FontEngine.FontSourceResolve",  &Test26FontSourceResolve);              // T26-6
	GetTestRegistry().Add("FontEngine.UnresolvedFamilyProbedOnce", &Test26UnresolvedFamilyProbedOnce); // T26-13
	GetTestRegistry().Add("FontEngine.AdvanceMemoHit",      &Test28AdvanceMemoHitAndConsistency);      // T28-1
	GetTestRegistry().Add("FontEngine.AdvanceMemoOverflow", &Test28AdvanceMemoOverflowClear);          // T28-2
	GetTestRegistry().Add("FontEngine.FitTextMatchesMeasure", &Test29FontEngineFitTextMatchesMeasure);   // T29-FIT-3
	GetTestRegistry().Add("FontEngine.FitTextBoundaries",     &Test29FontEngineFitTextBoundaries);       // T29-FIT-4

	// ── ★ 审计 #62 / H2：缺字形 advance（测宽与画宽同源）──
	GetTestRegistry().Add("FontEngine.AdvancePxUnmapped",     &Test62AdvancePxForUnmappedGlyph);
	GetTestRegistry().Add("FontEngine.AdvancePxConsistentMeasure", &Test62AdvancePxConsistentWithMeasure);
	GetTestRegistry().Add("FontEngine.AdvancePxSameNotdef",   &Test62AdvancePxSameNotdefForDifferentUnmapped);
	GetTestRegistry().Add("FontEngine.AdvancePxMapped",       &Test62AdvancePxForMappedGlyph);
	GetTestRegistry().Add("FontEngine.FallbackChainCjkAndSymbol", &TestFontFallbackChainCjkAndSymbol);
}
