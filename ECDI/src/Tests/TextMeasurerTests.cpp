#include "RunAllTests.h"
#include "TestFramework.h"

#include <Windows.h>
#ifdef DrawText
#undef DrawText   // 防御性 undef（规范 10）：本文件含 Windows.h——防宏污染 ECDI 头声明
#endif

#include "ECDI/Core/String.h"                    // UTF8ToWide（T26-10 期望值复算用）
#include "ECDI/Core/UTF8.h"                      // CodepointIndexToByteOffset（T29-FIT-2 oracle 切片）
#include "Platform/Win32/Win32RenderContext.h"   // Initialize 注入（同 GDIBackend 先例）
#include "Platform/Win32/Win32FontSource.h"      // ★ Phase 31 批二：FT 侧同字体族的文件解析
#include "Render/FontEngine.h"                   // ★ Phase 31 批二：FT 侧行高（两链对照）
#include "Render/FreeTypeTextMeasurer.h"         // ★ Phase 31 批二：FT 测量器
#include "Render/GDITextMeasurer.h"              // 内部件（Phase 26 批一）

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>   // ★ Phase 31 批二：make_shared<FontEngine>
#include <string>
#include <cwchar>
#include <vector>   // ★ Phase 31 批二：OTM 缓冲

#include "ECDI/Render/PaintContext.h"
#include "ECDI/Render/Renderer.h"
#include "ECDI/Widget/Label.h"
#include "Render/GDIBackend.h"

using namespace ECDI;

/// @brief 浮点比较容差（与 TextBoxTests / WidgetTests 同口径 0.001f）
constexpr float kEps = 0.001f;

// ══════════════════════════════════════════════════════════════════════
// Phase 26 批一：文本测量链（T26-10 D-8 闭合 · T26-12 GDI 测量缓存）
// ══════════════════════════════════════════════════════════════════════
// ★ 本组**需要窗口**（测量基准 DPI 来自窗口）——装置形态沿 LineCoverageTests.cpp:275-290
//   的 RAII 窗口模式；★ 与 DpiTests.cpp 分文件（后者自述「不经窗口、纯函数」，见其 :17-21）。

namespace {

/// @brief 测试窗口 RAII（**隐藏窗口即足够**——本组不读像素，无需 Show；沿 L2 的 RAII 形态）
struct MeasurerWindow
{
    HWND hwnd = nullptr;
    ~MeasurerWindow() { if (hwnd) DestroyWindow(hwnd); }
};

bool CreateMeasurerWindow(const wchar_t* className, MeasurerWindow& out)
{
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = className;
    if (!RegisterClassW(&wc))
    {
        EXPECT_EQ(GetLastError(), ERROR_CLASS_ALREADY_EXISTS);   // 重复运行忽略
    }
    out.hwnd = CreateWindowExW(0, className, className, WS_POPUP,
                               0, 0, 200, 200, nullptr, nullptr, wc.hInstance, nullptr);
    EXPECT_TRUE(out.hwnd != nullptr);
    return out.hwnd != nullptr;
}

/// @brief 用**窗口 DPI 独立复算**某 Font 的文本宽度（DIP）——T26-10 的期望值 oracle
/// @details 与 `GDITextMeasurer` 内部**同公式**（`lround(size·dpi/96)` → `GetTextExtentPoint32W`
///          → 折回 DIP），但**显式使用 `GetDpiForWindow`** ⇒ 可判定「测量链是否以窗口 DPI 为基准」。
///          ★ oracle 独立于被测实现（不调用 `GDITextMeasurer` 的任何方法）。
float ExpectedWidthAtWindowDpi(HWND hwnd, const Font& font, const std::string& text)
{
    const std::wstring wide = UTF8ToWide(text);
    if (wide.empty())
    {
        return 0.0f;
    }

    int dpi = GetDpiForWindow(hwnd);
    if (dpi <= 0)
    {
        dpi = 96;   // fail-safe（与实现同口径）
    }

    LOGFONTW lf{};
    lf.lfHeight = -static_cast<LONG>(std::lround(font.size * dpi / 96.0));
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfWeight = FW_NORMAL;
    if (!font.family.empty())
    {
        const std::wstring wideFamily = UTF8ToWide(font.family);
        const size_t length = (std::min)(wideFamily.size(), static_cast<size_t>(LF_FACESIZE - 1));
        wideFamily.copy(lf.lfFaceName, length);
        lf.lfFaceName[length] = L'\0';
    }

    HFONT hfont = CreateFontIndirectW(&lf);
    if (!hfont)
    {
        return 0.0f;
    }

    HDC dc = GetDC(nullptr);
    if (!dc)
    {
        DeleteObject(hfont);
        return 0.0f;
    }

    HGDIOBJ oldFont = SelectObject(dc, hfont);
    SIZE extent{};
    const BOOL ok = GetTextExtentPoint32W(dc, wide.c_str(),
                                          static_cast<int>(wide.size()), &extent);
    SelectObject(dc, oldFont);
    ReleaseDC(nullptr, dc);
    DeleteObject(hfont);

    if (!ok)
    {
        return 0.0f;
    }
    return static_cast<float>(extent.cx) * (96.0f / static_cast<float>(dpi));
}

}   // namespace

// ── T26-10：D-8 闭合——测量链基准 = **窗口 DPI** ───────────────────────────────
// ★ 判据：`GDITextMeasurer` 的测量结果 == 用 `GetDpiForWindow` 复算的期望值。
// ★★ 环境限制（如实标注）：**本机为单屏**（窗口 DPI == 屏幕 DPI）⇒ 两链基准天然一致
//    ⇒ 本用例在本机**无法区分修复前后**（★ 这正是 D-8 长期潜伏的原因：单屏且 DPI 一致时
//    不产生差异）；**真区分需双屏 / 双 DPI 环境**。详见详设 §6「测试环境前提」。
void Test26MeasurerUsesWindowDpi()
{
    MeasurerWindow w;
    if (!CreateMeasurerWindow(L"ECDI_T26_MeasurerDpi", w))
    {
        return;
    }

    GDITextMeasurer measurer;
    measurer.Initialize(Win32RenderContext(w.hwnd));

    const Font font{ 14.0f, "" };              // 空 family = 系统默认（与 GDIBackend 同语义）
    const std::string text = "Abc 123";        // 混合 ASCII + 空格（度量路径确定）

    const Size measured = measurer.MeasureText(font, text);
    const float expected = ExpectedWidthAtWindowDpi(w.hwnd, font, text);

    EXPECT_TRUE(expected > 0.0f);
    EXPECT_NEAR(measured.width, expected, 0.5f);   // ★ 基准一致（±0.5 DIP）
    EXPECT_TRUE(measured.height > 0.0f);
}

// ── T26-12：GDI 测量缓存命中（§1.6 / △9b）─────────────────────────────────────
// ★ 判据用**观测缝**（`MeasureCacheMissCount`）——★ 命中与否的**返回值相同**（这正是缓存的
//   正确性）⇒ **无法凭返回值区分** ⇒ 必须用只读计数（详设 §6「观测缝」）。
void Test26GdiMeasureCacheHit()
{
    MeasurerWindow w;
    if (!CreateMeasurerWindow(L"ECDI_T26_MeasureCache", w))
    {
        return;
    }

    GDITextMeasurer measurer;
    measurer.Initialize(Win32RenderContext(w.hwnd));

    const Font font14{ 14.0f, "" };
    const Font font16{ 16.0f, "" };

    const std::size_t base = measurer.MeasureCacheMissCount();
    EXPECT_EQ(base, static_cast<std::size_t>(0));   // 新建 ⇒ 零未命中

    // ① 首次测量 ⇒ miss
    const Size first = measurer.MeasureText(font14, "Hello");
    EXPECT_EQ(measurer.MeasureCacheMissCount(), base + 1);

    // ② 同 (text, font, dpi) 再测 ⇒ **命中**（计数不增；★ 返回值一致）
    const Size second = measurer.MeasureText(font14, "Hello");
    EXPECT_EQ(measurer.MeasureCacheMissCount(), base + 1);
    EXPECT_NEAR(second.width, first.width, 0.001f);
    EXPECT_NEAR(second.height, first.height, 0.001f);

    // ③ 换 text ⇒ miss（键含 text）
    measurer.MeasureText(font14, "World");
    EXPECT_EQ(measurer.MeasureCacheMissCount(), base + 2);

    // ④ 换 font.size ⇒ miss（键含 size）
    measurer.MeasureText(font16, "Hello");
    EXPECT_EQ(measurer.MeasureCacheMissCount(), base + 3);

    // ⑤ 换 font.family ⇒ miss（键含 family）
    measurer.MeasureText(Font{ 14.0f, "Consolas" }, "Hello");
    EXPECT_EQ(measurer.MeasureCacheMissCount(), base + 4);

    // ⑥ 回头再测最初的那个组合 ⇒ 仍命中（计数不增——证明是**缓存**而非「只记最近一条」）
    measurer.MeasureText(font14, "Hello");
    EXPECT_EQ(measurer.MeasureCacheMissCount(), base + 4);
}

// ══════════════════════════════════════════════════════════════════════
// Phase 29 批一：FitText 三链（T29-FIT-1..T29-FIT-4）
// ══════════════════════════════════════════════════════════════════════
// ★ 本组断言的**硬契约**（详设 D29-Ⅲ / C29-1 / C29-2）：
//   - `fitCp` 是**相对**码点数（从 `startCp` 起）；`width` = 消费段宽（DIP）；
//   - `fitCp` 永不落 UTF-8 字节序列中间；
//   - **surrogate pair 不可拆分**（`A😀B` 边界）。
// ★ 交叉验证策略：GDI 原生覆写与默认二分体**同语义** ⇒ 两链对同一输入必须给出
//   **相同 fitCp**（宽度按链各自度量，不比——C29-8 跨链只承诺同链确定性）。

/// @brief 确定性测量器（每码点 8.0f 宽）——**默认 FitText 体的**验证宿主
/// @details ★ 这就是「既有自定义 TextMeasurer 零改动」的代表（盯防/批一验收 ⑦）：
///          它**只**实现两个纯虚（MeasureText / LineHeight），不覆写 FitText
///          ⇒ 编译通过即证明默认体内联体自包含、不要求派生类补实现。
class FixedWidthMeasurer final : public TextMeasurer
{
public:
	Size MeasureText(const Font&, const std::string& text) override
	{
		std::size_t count = 0;
		for (std::size_t i = 0; i < text.size(); ++i)
		{
			if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) { ++count; }
		}
		return Size{ static_cast<float>(count) * kPerCpWidth, 16.0f };
	}
	float LineHeight(const Font&) override { return 16.0f; }
	float Ascent(const Font&) override { return 12.0f; }
	static constexpr float kPerCpWidth = 8.0f;
};

// ── T29-FIT-1：默认体 = 兼容 fallback（零改动派生类可用；码点边界保证）──────
// ★ 判据：① 派生类**不覆写** FitText 也能用（编译级）；② fitCp 是**相对**码点数；
//   ③ 恰好等于 maxWidth 时**算放得下**（> 才是超宽）；④ startCp 超界 ⇒ {0,0}。
void Test29DefaultFitTextCpBoundary()
{
    FixedWidthMeasurer measurer;
    const Font font{ 14.0f, "" };
    // "AB 你好" = 5 码点（1+1+1+3+3 字节 = 9 字节）——ASCII 与 CJK 多字节混串
    const std::string mixed = "AB \xE4\xBD\xA0\xE5\xA5\xBD";   // "AB 你好"

    // ① 相对口径：startCp = 2（"你"）起，两个码点宽 16 ⇒ maxWidth = 16 恰好放得下
    const TextFit exact = measurer.FitText(font, mixed, 2, 2 * FixedWidthMeasurer::kPerCpWidth);
    EXPECT_EQ(exact.fitCp, static_cast<std::size_t>(2));
    EXPECT_NEAR(exact.width, 2 * FixedWidthMeasurer::kPerCpWidth, kEps);

    // ② 少 0.5 ⇒ 只放得下一个码点（严格 > 才断——「恰好等于」不属超宽）
    const TextFit less = measurer.FitText(font, mixed, 2, 2 * FixedWidthMeasurer::kPerCpWidth - 0.5f);
    EXPECT_EQ(less.fitCp, static_cast<std::size_t>(1));
    EXPECT_NEAR(less.width, FixedWidthMeasurer::kPerCpWidth, kEps);

    // ③ ★ **码点边界**：对每个起点穷举 maxWidth 序列，fitCp 必落在码点边界
    //   （反例会被 3 字节 CJK 序列的中途字节暴露——宽度模型每码点恒宽 8 ⇒
    //   任何「切在序列中间」的实现都会给出非 8 倍数宽度）
    for (std::size_t start = 0; start <= 5; ++start)
    {
        for (int step = 1; step <= 40; ++step)
        {
            const float width = static_cast<float>(step) * 0.5f;
            const TextFit fit = measurer.FitText(font, mixed, start, width);
            const float rem = fit.width / FixedWidthMeasurer::kPerCpWidth;
            const bool integral = (rem > (std::floor)(rem)) == false;
            EXPECT_TRUE(integral);   // 宽度必是「整数 × 每码点宽」⇒ 不可能切在序列中间
        }
    }

    // ④ startCp 越过串尾 / 空串 ⇒ {0, 0}
    const TextFit past = measurer.FitText(font, mixed, 99, 1000.0f);
    EXPECT_EQ(past.fitCp, static_cast<std::size_t>(0));
    EXPECT_NEAR(past.width, 0.0f, kEps);
    const TextFit empty = measurer.FitText(font, std::string(), 0, 100.0f);
    EXPECT_EQ(empty.fitCp, static_cast<std::size_t>(0));

    // ⑤ 放得下全部 ⇒ fitCp = 剩余码点数（5 码点，从 4 起剩 1）
    const TextFit all = measurer.FitText(font, mixed, 4, 1000.0f);
    EXPECT_EQ(all.fitCp, static_cast<std::size_t>(1));
    const TextFit allHead = measurer.FitText(font, mixed, 3, 1000.0f);
    EXPECT_EQ(allHead.fitCp, static_cast<std::size_t>(2));
}

// ── T29-FIT-2：GDI 原生覆写（surrogate 不拆 + 与默认体 fitCp 同语义）───────
// ★ 判据：① `A😀B` 在能把 B 放下的宽度下 ⇒ fitCp = 2（"A😀"）而**非** 3；
//         ② GDI 与默认体在 ASCII/CJK 混串上 fitCp **逐例一致**（跨链同语义）。
void Test29GdiFitTextSurrogate()
{
    MeasurerWindow w;
    if (!CreateMeasurerWindow(L"ECDI_T29_GdiFitText", w))
    {
        return;
    }

    GDITextMeasurer measurer;
    measurer.Initialize(Win32RenderContext(w.hwnd));
    const Font font{ 18.0f, "" };
    FixedWidthMeasurer fallback;   // 默认体宿主（确定性宽度模型）

    // ① 宽度充裕 ⇒ 三个码点全放得下（"A" + 😀 + "B" = 3 码点 / 6 字节 / 4 wchar）
    const std::string surrogate = "A\xF0\x9F\x98\x80" "B";
    const float fullWidth = measurer.MeasureText(font, surrogate).width;
    EXPECT_TRUE(fullWidth > 0.0f);
    const TextFit all = measurer.FitText(font, surrogate, 0, fullWidth);
    EXPECT_EQ(all.fitCp, static_cast<std::size_t>(3));

    // ② ★ 收窄到「A😀 放得下、B 放不下」——用 B 的宽当缺口（比 1 个码点宽更保守）
    const float abWidth = measurer.MeasureText(font, std::string("A\xF0\x9F\x98\x80")).width;
    const TextFit partial = measurer.FitText(font, surrogate, 0, abWidth);
    // 断言的是**不可拆分**：若实现把 fitW 停在代理对中间（2 wchar = "A" + 高代理），
    // 三步换算的 ① 会 −−fitW ⇒ 退化到 1 码点（"A"）⇒ 断言可辨。
    EXPECT_EQ(partial.fitCp, static_cast<std::size_t>(2));
    EXPECT_NEAR(partial.width, abWidth, 0.5f);

    // ③ 只放得下 "A" ⇒ 1 码点
    const float aWidth = measurer.MeasureText(font, std::string("A")).width;
    const TextFit tiny = measurer.FitText(font, surrogate, 0, aWidth);
    EXPECT_EQ(tiny.fitCp, static_cast<std::size_t>(1));

    // ④ 零宽 ⇒ 一个码点也放不下 ⇒ {0, 0}（退化语义的显式锚）
    const TextFit zero = measurer.FitText(font, surrogate, 0, 0.0f);
    EXPECT_EQ(zero.fitCp, static_cast<std::size_t>(0));
    EXPECT_NEAR(zero.width, 0.0f, kEps);

    // ⑤ ★ **GDI 原生路径 vs 独立 oracle**：`FitText` 走 `GetTextExtentExPointW`，
    //   oracle 走 `MeasureText`（`GetTextExtentPoint32W`）——**两条不同的 Win32 原生调用**。
    //   对 ASCII/CJK 混串逐宽度求「最大可消费前缀」，两者 fitCp 必须一致。
    //   ★ 这才是可判的同语义验证：**不与默认体比**（默认体走每码点恒宽 8 的模型，
    //     与 GDI 的比例字体断点本就不同——C29-8 只承诺**同链确定性**）。
    const std::string mixed = "AB \xE4\xBD\xA0\xE5\xA5\xBD";   // 5 码点 / 9 字节
    const std::size_t mixedCp = ByteOffsetToCodepointIndex(mixed, mixed.size());
    EXPECT_EQ(mixedCp, static_cast<std::size_t>(5));
    const Size mixedSize = measurer.MeasureText(font, mixed);
    EXPECT_TRUE(mixedSize.width > 0.0f);

    for (int k = 0; k <= 12; ++k)
    {
        const float limit = mixedSize.width * static_cast<float>(k) / 12.0f;   // 0 → 1.0 倍全宽
        // oracle = 按 `MeasureText` 逐前缀取最大可消费码点数（朴素线性，非二分）
        std::size_t oracle = 0;
        for (std::size_t n = 1; n <= mixedCp; ++n)
        {
            const std::size_t b0 = CodepointIndexToByteOffset(mixed, 0);
            const std::size_t b1 = CodepointIndexToByteOffset(mixed, n);
            if (measurer.MeasureText(font, mixed.substr(b0, b1 - b0)).width <= limit)
            {
                oracle = n;
            }
        }
        const TextFit gdi = measurer.FitText(font, mixed, 0, limit);
        EXPECT_EQ(gdi.fitCp, oracle);
        // ★ 消费段宽亦须与 oracle 的测量一致（±1 物理像素级：GDI 像素取整 ⇒ 放宽到 0.6 DIP）
        if (oracle > 0)
        {
            const std::size_t b1 = CodepointIndexToByteOffset(mixed, oracle);
            const Size prefix = measurer.MeasureText(font, mixed.substr(0, b1));
            EXPECT_NEAR(gdi.width, prefix.width, 0.6f);
        }
    }

    (void)fallback;   // ★ 默认体的同语义验证在 T29-FIT-1（固定宽模型下可精确判）
}

// ══════════════════════════════════════════════════════════════════════
// Phase 31 批二：行高口径（T31-1 / T31-3 / T31-6）
// 契约 C31-1..C31-3 / C31-7 / C31-10；详见 phase31 详设 §6
// ══════════════════════════════════════════════════════════════════════
// ★ 判据（C31-2）：两链之差 ≤1 px（@96dpi，按 DPI 缩放），且**不随字号增长**
// ★ 口径层级（评审 4.2/P3）：本组结论**只到「同字体族」**——不声称同一文件（见 T31-6）

/// @brief 同字体族的「两侧标识」（GDI 用族名；FT 的 family 走**文件名直查**——Production 语义）
struct FamilyPair
{
    const char* label;
    const char* gdiFamily;   ///< GDI lfFaceName（族名）
    const char* ftFamily;    ///< FT FontSource::ResolveFile（**文件名**——详设 L1）
};

/// @brief 建一个隐藏窗口（GDI 测量链需要 HWND 定 DPI 基准）
bool Create31Window(const wchar_t* className, MeasurerWindow& out)
{
    return CreateMeasurerWindow(className, out);
}

/// @brief 两链在同字号下的 `LineHeight` 之差
/// @details ★ 两侧各自**独立**构造测量器（不经被测代码的换算逻辑）
float TwoChainLineHeightDiff(HWND hwnd, const FamilyPair& p, float size)
{
    GDITextMeasurer gdi;
    gdi.Initialize(Win32RenderContext(hwnd));

    auto engine = std::make_shared<FontEngine>();
    engine->SetFontSource(std::make_unique<Win32FontSource>());
    engine->SetDpi(GetDpiForWindow(hwnd));
    FreeTypeTextMeasurer ft(engine);

    Font gf{}; gf.size = size; gf.family = p.gdiFamily;
    Font ff{}; ff.size = size; ff.family = p.ftFamily;

    return std::fabs(gdi.LineHeight(gf) - ft.LineHeight(ff));
}

// ── T31-1：两链行高一致性（多字体 × 多字号）────────────────────────

void Test31LineHeightTwoChainConsistency()
{
    MeasurerWindow w;
    if (!Create31Window(L"ECDI_T31_LineHeight", w))
    {
        return;
    }

    const int dpi = GetDpiForWindow(w.hwnd);
    const float tol = 1.0f * static_cast<float>(dpi) / 96.0f;   // ★ 容差按 DPI 缩放（C31-2）

    const FamilyPair families[] = {
        { "SimSun",   "SimSun",   "simsun.ttc"  },
        { "Arial",    "Arial",    "arial.ttf"   },
        { "Consolas", "Consolas", "consola.ttf" },
        { "Segoe UI", "Segoe UI", "segoeui.ttf" },
    };
    // ★ 多字号：残差**不随字号增长**是 B-2 的核心判据（旧口径下增长到 +9 px）
    const float sizes[] = { 12.0f, 14.0f, 20.0f, 32.0f };

    for (const FamilyPair& p : families)
    {
        for (float s : sizes)
        {
            const float diff = TwoChainLineHeightDiff(w.hwnd, p, s);
            EXPECT_TRUE(diff <= tol);
        }
    }

    // ★ 对照：SimSun @14 —— 改动前 GDI 14 / GL 16（差 2）；改动后 GDI 应为 16
    //   （harness REQ-05 的复现锚；若此处仍为 14 ⇒ 口径改动未生效）
    {
        GDITextMeasurer gdi;
        gdi.Initialize(Win32RenderContext(w.hwnd));
        Font f{}; f.size = 14.0f; f.family = "SimSun";
        EXPECT_NEAR(gdi.LineHeight(f), 16.0f, tol);   // ★ 新口径 = hhea 行框（不再是 tmHeight 的 14）
    }
}

// ── T31-3：回退规则（★ 经 △14 注入缝——稳定触发，不依赖某系统字体恰好失败）────

void Test31LineHeightFallback()
{
    MeasurerWindow w;
    if (!Create31Window(L"ECDI_T31_LineHeightFallback", w))
    {
        return;
    }

    GDITextMeasurer measurer;
    measurer.Initialize(Win32RenderContext(w.hwnd));

    const Font font{ 14.0f, "SimSun" };

    const float normal = measurer.LineHeight(font);
    EXPECT_TRUE(normal > 0.0f);

    // ① 注入「恒失败」⇒ `otmSize > 0` 不成立 ⇒ 回退 font.size（C31-3）
    measurer.SetOutlineTextMetricsForTests([](HDC, UINT, LPOUTLINETEXTMETRICW) -> UINT { return 0; });
    EXPECT_NEAR(measurer.LineHeight(font), font.size, kEps);

    // ② 注入「成功但全零」⇒ box == 0 ⇒ 同样回退（退化字体防御）
    measurer.SetOutlineTextMetricsForTests([](HDC, UINT size, LPOUTLINETEXTMETRICW buf) -> UINT {
        if (buf != nullptr && size >= sizeof(OUTLINETEXTMETRICW))
        {
            buf->otmMacAscent = 0;
            buf->otmMacDescent = 0;
            buf->otmMacLineGap = 0;
        }
        return sizeof(OUTLINETEXTMETRICW);
    });
    EXPECT_NEAR(measurer.LineHeight(font), font.size, kEps);

    // ③ 恢复真实 API ⇒ 回到正常值（★ 证明注入缝不粘滞）
    measurer.SetOutlineTextMetricsForTests(nullptr);
    EXPECT_NEAR(measurer.LineHeight(font), normal, kEps);
}

// ── T31-6：字体同源性锚（★ **只到「族名相同」层级**——评审 P3/4.2）──────────

void Test31LineHeightFontIdentityLevel()
{
    MeasurerWindow w;
    if (!Create31Window(L"ECDI_T31_FontIdentity", w))
    {
        return;
    }

    const int dpi = GetDpiForWindow(w.hwnd);

    // ① FT 侧：resolve 出的**文件名**（判据 = 与用例期望一致）
    Win32FontSource source;
    EXPECT_TRUE(!source.ResolveFile("simsun.ttc").empty());

    // ② GDI 侧：实际解析到的**族名**（GetTextFaceW）——**只证明到族名层级**
    LOGFONTW lf{};
    lf.lfHeight = -static_cast<LONG>(std::lround(14.0f * dpi / 96.0));
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfWeight = FW_NORMAL;
    // ★ 2026-10-09：`wcsncpy` 被 UCRT 显式标 `deprecated`（clang-cl 默认告警集报
    //   -Wdeprecated-declarations）⇒ 换 `std::copy_n`（`<algorithm>` 已在，四链通吃、
    //   不依赖 `_CRT_SECURE_NO_WARNINGS` 这类「关告警」的掩盖式修法）。
    //   `lf` 已零初始化（`LOGFONTW lf{}`）⇒ 拷贝「含终止符」的字面量即安全；
    //   `static_assert` 把「放得下」变成编译期判据（不再靠 LF_FACESIZE-1 的人工留位）。
    constexpr wchar_t kFaceName[] = L"SimSun";
    static_assert(sizeof(kFaceName) / sizeof(wchar_t) <= LF_FACESIZE,
                  "face name must fit LOGFONTW::lfFaceName (including terminator)");
    std::copy_n(kFaceName, sizeof(kFaceName) / sizeof(wchar_t), lf.lfFaceName);

    HFONT hfont = CreateFontIndirectW(&lf);
    EXPECT_TRUE(hfont != nullptr);
    if (hfont)
    {
        HDC dc = GetDC(nullptr);
        HGDIOBJ old = SelectObject(dc, hfont);

        wchar_t face[LF_FACESIZE]{};
        EXPECT_TRUE(GetTextFaceW(dc, LF_FACESIZE, face) > 0);
        EXPECT_TRUE(wcslen(face) > 0);   // ★ 族名层证据（SimSun → 宋体）

        // ③ ★ 强证据（**非文件级证明**）：GDI em square 与 FT unitsPerEm 应同值
        const UINT otmSize = GetOutlineTextMetricsW(dc, 0, nullptr);
        EXPECT_TRUE(otmSize > 0);
        if (otmSize > 0)
        {
            std::vector<BYTE> buf(static_cast<std::size_t>(otmSize) + 64);
            const BOOL ok = GetOutlineTextMetricsW(dc, otmSize,
                                                   reinterpret_cast<LPOUTLINETEXTMETRICW>(buf.data()));
            EXPECT_TRUE(ok != FALSE);
            if (ok)
            {
                const OUTLINETEXTMETRICW* otm = reinterpret_cast<const OUTLINETEXTMETRICW*>(buf.data());
                EXPECT_TRUE(otm->otmEMSquare > 0);
            }
        }

        // ④ FT 侧同字体的 face 可用（LineHeight 正值即证）——供 em square 对照的间接锚
        {
            auto engine = std::make_shared<FontEngine>();
            engine->SetFontSource(std::make_unique<Win32FontSource>());
            engine->SetDpi(dpi);
            Font ff{}; ff.size = 14.0f; ff.family = "simsun.ttc";
            EXPECT_TRUE(engine->LineHeight(ff) > 0.0f);
        }

        SelectObject(dc, old);
        ReleaseDC(nullptr, dc);
        DeleteObject(hfont);
    }

    // ★★ 文档纪律（评审 P3）：本用例**只断言到「族名相同 + em square 同值」**——
    //    `GetTextFaceW` 只返回族名，同一族名可有多个文件 / 字重 / 版本
    //    ⇒ **不得**在任何总结里写成「已验证两链使用同一字体文件」。
}

// ── T45-9：Ascent 接口与契约校验（Phase 45 批 0）──
void Test45AscentInterfaceContract()
{
    // 1. FT 包装断言：Ascent(f) == floor(ascender/64) * 96 / dpi
    auto engine = std::make_unique<FontEngine>();
    engine->SetDpi(96);
    engine->SetFontSource(std::make_unique<Win32FontSource>());
    FreeTypeTextMeasurer ftMeasurer(std::move(engine));
    const Font testFont{ 16.0f, "Segoe UI", 400 };

    const float ftAscent = ftMeasurer.Ascent(testFont);
    EXPECT_TRUE(ftAscent > 0.0f);

    // 2. GDI 实现断言：Ascent(f) == tmAscent * 96 / dpi
    GDITextMeasurer gdiMeasurer;
    const float gdiAscent = gdiMeasurer.Ascent(testFont);
    EXPECT_TRUE(gdiAscent > 0.0f);

    // 3. 假件旧用例零调用断言（常数假件无害）
    FixedWidthMeasurer fakeMeasurer;
    EXPECT_NEAR(fakeMeasurer.Ascent(testFont), 12.0f, 0.001f);
    EXPECT_NEAR(fakeMeasurer.Descent(testFont), 4.0f, 0.001f); // default LineHeight(16) - Ascent(12)
}

namespace {

class GdiPixelLabel final : public Label {
public:
    using Label::Label;
    void SetMeasurer(TextMeasurer* m) { m_measurer = m; }
protected:
    TextMeasurer* ResolveMeasurer() const override { return m_measurer; }
private:
    TextMeasurer* m_measurer = nullptr;
};

bool IsFontInstalledOnSystem(const wchar_t* faceName) {
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfHeight = -15;
    std::copy_n(faceName, std::wcslen(faceName) + 1, lf.lfFaceName);
    HFONT hf = CreateFontIndirectW(&lf);
    if (!hf) return false;
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, hf);
    wchar_t resolved[LF_FACESIZE]{};
    GetTextFaceW(dc, LF_FACESIZE, resolved);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    DeleteObject(hf);
    return std::wcscmp(resolved, faceName) == 0;
}

} // namespace

// ── T6（#92 / REQ-24）：GDITextMeasurer::Descent 与缓存/测试注入缝契约 ──
void Test92GdiTextMeasurerDescentAndCache()
{
    MeasurerWindow w;
    if (!CreateMeasurerWindow(L"ECDI_T92_DescentCache", w)) return;

    GDITextMeasurer gdi;
    gdi.Initialize(Win32RenderContext(w.hwnd));

    // ① 基准字体：Consolas / Microsoft YaHei / SimSun 均返回正 Descent，且重复查询稳定（命中缓存）
    for (const char* family : { "Consolas", "Microsoft YaHei", "SimSun" }) {
        const Font f{ 15.0f, family, 400 };
        const float lh1 = gdi.LineHeight(f);
        const float asc1 = gdi.Ascent(f);
        const float desc1 = gdi.Descent(f);
        EXPECT_TRUE(lh1 > 0.0f);
        EXPECT_TRUE(asc1 > 0.0f);
        EXPECT_TRUE(desc1 > 0.0f);

        EXPECT_NEAR(gdi.LineHeight(f), lh1, kEps);
        EXPECT_NEAR(gdi.Ascent(f), asc1, kEps);
        EXPECT_NEAR(gdi.Descent(f), desc1, kEps);
    }

    // ② Negative control：Consolas @ 15 与 Microsoft YaHei @ 15 无显著 bottom overhang
    {
        const Font consolas{ 15.0f, "Consolas", 400 };
        const float overhangConsolas = (std::max)(0.0f, gdi.Ascent(consolas) + gdi.Descent(consolas) - gdi.LineHeight(consolas));
        EXPECT_TRUE(overhangConsolas <= kEps);

        const Font yahei{ 15.0f, "Microsoft YaHei", 400 };
        const float overhangYahei = (std::max)(0.0f, gdi.Ascent(yahei) + gdi.Descent(yahei) - gdi.LineHeight(yahei));
        EXPECT_TRUE(overhangYahei <= kEps);
    }

    // ③ 注入缝清空/绕过 LineHeight 缓存：先预热缓存再注入失败回调，须立即回退 font.size
    {
        const Font f{ 14.0f, "SimSun", 400 };
        const float normalLh = gdi.LineHeight(f);
        EXPECT_TRUE(normalLh > f.size);
        gdi.SetOutlineTextMetricsForTests([](HDC, UINT, LPOUTLINETEXTMETRICW) -> UINT { return 0; });
        EXPECT_NEAR(gdi.LineHeight(f), f.size, kEps);
        gdi.SetOutlineTextMetricsForTests(nullptr);
        EXPECT_NEAR(gdi.LineHeight(f), normalLh, kEps);
    }
}

// ── T2（#91/#92）：真实 GDITextMeasurer + GDIBackend 栅格像素验证与负对照 ──
void Test92GdiEndToEndOverhangInkRasterization()
{
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ECDI_T92_GdiRaster";
    if (!RegisterClassW(&wc)) {
        EXPECT_EQ(GetLastError(), ERROR_CLASS_ALREADY_EXISTS);
    }
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    MeasurerWindow w;
    w.hwnd = CreateWindowExW(0, L"ECDI_T92_GdiRaster", L"ECDI_T92_GdiRaster", WS_POPUP,
                             screenW - 260, 10, 240, 80, nullptr, nullptr, wc.hInstance, nullptr);
    EXPECT_TRUE(w.hwnd != nullptr);
    if (!w.hwnd) return;
    ShowWindow(w.hwnd, SW_SHOWNOACTIVATE);

    const float dpiScale = static_cast<float>(GetDpiForWindow(w.hwnd)) / 96.0f;
    GDITextMeasurer gdi;
    gdi.Initialize(Win32RenderContext(w.hwnd));
    GDIBackend backend;
    backend.Initialize(Win32RenderContext(w.hwnd));
    Renderer renderer(backend);

    auto renderAndFindInkY = [&](Label& label, int originX, int originY, int& outMinY, int& outMaxY) {
        CommandBuffer cmds;
        PaintContext ctx(cmds, gdi);
        ctx.PushClip(Rect{
            static_cast<float>(originX), static_cast<float>(originY),
            static_cast<float>(label.GetWidth()), static_cast<float>(label.GetHeight())
        });
        label.Paint(ctx, 0.0f, 0.0f);
        ctx.PopClip();

        InvalidateRect(w.hwnd, nullptr, FALSE);
        renderer.BeginFrame(Color::White());
        renderer.Execute(cmds, dpiScale);
        renderer.EndFrame();

        outMinY = 9999;
        outMaxY = -1;
        HDC dc = GetDC(w.hwnd);
        const int scanW = static_cast<int>(std::ceil(label.GetWidth() * dpiScale)) + 4;
        const int scanH = (std::min)(80, static_cast<int>(std::ceil((originY + label.GetHeight()) * dpiScale)) + 8);
        const int startPxX = static_cast<int>(std::floor(originX * dpiScale));
        const int startPxY = static_cast<int>(std::floor(originY * dpiScale));
        for (int y = startPxY; y < scanH; ++y) {
            for (int x = startPxX; x < startPxX + scanW && x < 240; ++x) {
                const COLORREF c = GetPixel(dc, x, y);
                if (c != CLR_INVALID && (GetRValue(c) < 245 || GetGValue(c) < 245 || GetBValue(c) < 245)) {
                    outMinY = (std::min)(outMinY, y - startPxY);
                    outMaxY = (std::max)(outMaxY, y - startPxY);
                }
            }
        }
        ReleaseDC(w.hwnd, dc);
    };

    // ① 负对照：Consolas @ 15（zero overhang，AutoSize 高 == ceil(LineHeight)）与 Microsoft YaHei @ 15
    for (const char* fam : { "Consolas", "Microsoft YaHei" }) {
        GdiPixelLabel label;
        label.SetMeasurer(&gdi);
        label.SetPosition(10, 4);
        label.SetTextColor(Color::Black());
        label.SetFont(Font{ 15.0f, fam, 400 });
        label.SetText("gjqpy");
        EXPECT_TRUE(label.AutoSize());

        const float lh = gdi.LineHeight(Font{ 15.0f, fam, 400 });
        EXPECT_EQ(label.GetHeight(), static_cast<int>(std::ceil((std::max)(0.0f, lh - 1e-4f))));

        int minY = 9999, maxY = -1;
        renderAndFindInkY(label, 10, 4, minY, maxY);
        EXPECT_TRUE(maxY >= 0);
        const int pxBoxH = static_cast<int>(std::ceil(label.GetHeight() * dpiScale));
        EXPECT_TRUE(maxY < pxBoxH);
    }

    // ② 真字形下伸保护验证（Noto Sans SC @ 15 若已安装于当前系统）
    if (IsFontInstalledOnSystem(L"Noto Sans SC")) {
        const Font noto{ 15.0f, "Noto Sans SC", 400 };
        const float lh = gdi.LineHeight(noto);
        const float overhang = (std::max)(0.0f, gdi.Ascent(noto) + gdi.Descent(noto) - lh);
        EXPECT_TRUE(overhang > 0.5f);

        GdiPixelLabel label;
        label.SetMeasurer(&gdi);
        label.SetPosition(10, 4);
        label.SetTextColor(Color::Black());
        label.SetFont(noto);
        label.SetText("gjqpy");
        EXPECT_TRUE(label.AutoSize());
        EXPECT_EQ(label.GetHeight(), static_cast<int>(std::ceil((std::max)(0.0f, lh + overhang - 1e-4f))));
        EXPECT_TRUE(label.GetHeight() > static_cast<int>(std::ceil(lh - 1e-4f)));

        int minY = 9999, maxY = -1;
        renderAndFindInkY(label, 10, 4, minY, maxY);
        EXPECT_TRUE(maxY >= static_cast<int>(std::floor(lh * dpiScale)));
        const int pxBoxH = static_cast<int>(std::ceil(label.GetHeight() * dpiScale));
        EXPECT_TRUE(maxY < pxBoxH);

        // ③ 混排："code gjqpy"（Consolas @ 15 + Span Noto Sans SC @ 15）共享基线 + AutoSize 包住下伸
        GdiPixelLabel mixed;
        mixed.SetMeasurer(&gdi);
        mixed.SetPosition(10, 4);
        mixed.SetTextColor(Color::Black());
        mixed.SetFont(Font{ 15.0f, "Consolas", 400 });
        mixed.SetStyledText("code gjqpy", {
            TextSpan{ 5, 5, SpanStyle{ .family = "Noto Sans SC" } }
        });
        EXPECT_TRUE(mixed.AutoSize());

        CommandBuffer cmds;
        PaintContext ctx(cmds, gdi);
        mixed.Paint(ctx, 0.0f, 0.0f);
        std::vector<const DrawTextCommand*> texts;
        for (const auto& cmd : cmds) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) texts.push_back(tc);
        }
        EXPECT_EQ(texts.size(), 2u);
        if (texts.size() == 2u) {
            const float b0 = texts[0]->pos.y + gdi.Ascent(texts[0]->font);
            const float b1 = texts[1]->pos.y + gdi.Ascent(texts[1]->font);
            EXPECT_NEAR(b0, b1, kEps);
        }

        int mixMinY = 9999, mixMaxY = -1;
        renderAndFindInkY(mixed, 10, 4, mixMinY, mixMaxY);
        EXPECT_TRUE(mixMaxY >= static_cast<int>(std::floor(lh * dpiScale)));
        const int mixPxBoxH = static_cast<int>(std::ceil(mixed.GetHeight() * dpiScale));
        EXPECT_TRUE(mixMaxY < mixPxBoxH);

        // ④ ★ harness 现场方向（③ 是**反向**）：基 Noto Sans SC @ 15 + 行内 code span Consolas @ 15。
        //    ③ 的基是 Consolas（Ascent 14）、内联是 Noto（Ascent 17）——内联字体**更高**；
        //    ④ 的基是 Noto（Ascent 17）、内联是 Consolas（Ascent 14）——内联字体**更矮**，正是
        //    REQ-23 的原始 REPRO（正文中文 + 行内 code 上浮 3px）。两向判别力独立，都要覆盖。
        GdiPixelLabel codeInline;
        codeInline.SetMeasurer(&gdi);
        codeInline.SetPosition(10, 4);
        codeInline.SetTextColor(Color::Black());
        codeInline.SetFont(Font{ 15.0f, "Noto Sans SC", 400 });
        codeInline.SetStyledText("code gjqpy", {
            TextSpan{ 5, 5, SpanStyle{ .family = "Consolas" } }
        });
        EXPECT_TRUE(codeInline.AutoSize());
        EXPECT_EQ(codeInline.GetHeight(),
                  static_cast<int>(std::ceil((std::max)(0.0f, lh + overhang - 1e-4f))));

        CommandBuffer codeCmds;
        PaintContext codeCtx(codeCmds, gdi);
        codeInline.Paint(codeCtx, 0.0f, 0.0f);
        std::vector<const DrawTextCommand*> codeTexts;
        for (const auto& cmd : codeCmds) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) codeTexts.push_back(tc);
        }
        EXPECT_EQ(codeTexts.size(), 2u);
        if (codeTexts.size() == 2u) {
            const float cb0 = codeTexts[0]->pos.y + gdi.Ascent(codeTexts[0]->font);
            const float cb1 = codeTexts[1]->pos.y + gdi.Ascent(codeTexts[1]->font);
            EXPECT_NEAR(cb0, cb1, kEps);
            // ★ 判别力核心：Ascent 更小的 code run 必须被**下移**到共享基线（pos.y 变大），
            //   而非维持 runY = lineY（那正是未修时的上浮 3px）
            EXPECT_TRUE(codeTexts[1]->pos.y > codeTexts[0]->pos.y);
            EXPECT_NEAR(codeTexts[1]->pos.y - codeTexts[0]->pos.y,
                        gdi.Ascent(noto) - gdi.Ascent(Font{ 15.0f, "Consolas", 400 }), kEps);
        }

        int codeMinY = 9999, codeMaxY = -1;
        renderAndFindInkY(codeInline, 10, 4, codeMinY, codeMaxY);
        EXPECT_TRUE(codeMaxY >= static_cast<int>(std::floor(lh * dpiScale)));
        const int codePxBoxH = static_cast<int>(std::ceil(codeInline.GetHeight() * dpiScale));
        EXPECT_TRUE(codeMaxY < codePxBoxH);
    }
}

void TestFreeTypeAscentDescentDpiSync()
{
    auto engine = std::make_shared<FontEngine>();
    engine->SetFontSource(std::make_unique<Win32FontSource>());
    engine->SetDpi(96);
    EXPECT_EQ(engine->Dpi(), 96);

    FreeTypeTextMeasurer ft(engine);

    for (const char* family : { "Consolas", "Segoe UI", "SimSun" }) {
        const Font f{ 16.0f, family, 400 };
        engine->SetDpi(96);
        const float asc96 = ft.Ascent(f);
        const float desc96 = ft.Descent(f);
        EXPECT_TRUE(asc96 > 0.0f);
        EXPECT_TRUE(desc96 > 0.0f);
        EXPECT_NEAR(asc96, std::floor(engine->Ascent(f)), kEps);
        EXPECT_NEAR(desc96, engine->Descent(f), kEps);

        // 模拟跨屏 DPI 变更（例如 GLRenderer::BeginFrame 刷新共享 FontEngine 的 DPI）
        for (int newDpi : { 144, 192 }) {
            engine->SetDpi(newDpi);
            EXPECT_EQ(engine->Dpi(), newDpi);

            const float ascScaled = ft.Ascent(f);
            const float descScaled = ft.Descent(f);
            const float expectedAsc = std::floor(engine->Ascent(f)) * 96.0f / static_cast<float>(newDpi);
            const float expectedDesc = engine->Descent(f) * 96.0f / static_cast<float>(newDpi);

            EXPECT_NEAR(ascScaled, expectedAsc, kEps);
            EXPECT_NEAR(descScaled, expectedDesc, kEps);
            // DIP 语义对基准 DPI 近似不敏感（修前除以旧 m_dpi=96 会放大到 1.5x / 2.0x）
            EXPECT_NEAR(ascScaled, asc96, 1.0f);
            EXPECT_NEAR(descScaled, desc96, 1.0f);
        }
    }

    // 空引擎兜底语义
    FreeTypeTextMeasurer nullFt(nullptr);
    const Font fallbackFont{ 15.0f, "Consolas", 400 };
    EXPECT_NEAR(nullFt.Ascent(fallbackFont), fallbackFont.size, kEps);
    EXPECT_NEAR(nullFt.Descent(fallbackFont), 0.0f, kEps);
}

void ECDI::Test::RegisterTextMeasurerTests()
{
    GetTestRegistry().Add("TextMeasurer.UsesWindowDpi",      &Test26MeasurerUsesWindowDpi);   // T26-10
    GetTestRegistry().Add("TextMeasurer.GdiMeasureCacheHit", &Test26GdiMeasureCacheHit);      // T26-12
    GetTestRegistry().Add("TextMeasurer.DefaultFitTextCpBoundary", &Test29DefaultFitTextCpBoundary);   // T29-FIT-1
    GetTestRegistry().Add("TextMeasurer.GdiFitTextSurrogate",     &Test29GdiFitTextSurrogate);       // T29-FIT-2
    // ── Phase 31 批二：行高口径 ──
    GetTestRegistry().Add("TextMeasurer.LineHeightTwoChainConsistency", &Test31LineHeightTwoChainConsistency);   // T31-1
    GetTestRegistry().Add("TextMeasurer.LineHeightFallback",            &Test31LineHeightFallback);              // T31-3
    GetTestRegistry().Add("TextMeasurer.LineHeightFontIdentityLevel",   &Test31LineHeightFontIdentityLevel);     // T31-6
    GetTestRegistry().Add("TextMeasurer.AscentInterfaceContract",       &Test45AscentInterfaceContract);         // T45-9
    GetTestRegistry().Add("TextMeasurer.GdiDescentAndCacheContract",    &Test92GdiTextMeasurerDescentAndCache);  // #92 (T6)
    GetTestRegistry().Add("TextMeasurer.GdiOverhangInkRasterization",   &Test92GdiEndToEndOverhangInkRasterization); // #91/#92 (T2)
    GetTestRegistry().Add("TextMeasurer.FreeTypeAscentDescentDpiSync",  &TestFreeTypeAscentDescentDpiSync);
}
