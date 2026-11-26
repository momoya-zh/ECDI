#include <cmath>
#include "Render/FreeTypeTextMeasurer.h"

#include "ECDI/Core/UTF8.h"   // ★ Phase 29 △4：无 engine 兜底路径的码点数上界换算
#include "Platform/Win32/Win32RenderContext.h"   // ★ 取 HWND（同 GDIBackend / GDITextMeasurer 先例）

#include <limits>   // ★ Phase 29 △4：numeric_limits（码点数上界探测）
#include <utility>

namespace ECDI{

FreeTypeTextMeasurer::FreeTypeTextMeasurer(std::shared_ptr<FontEngine> engine)
	: m_engine(std::move(engine))
{
}

void FreeTypeTextMeasurer::Initialize(const PlatformRenderContext& context)
{
	// ★ Phase 26：与 GDITextMeasurer::Initialize 同法——取窗口句柄并注入初始窗口 DPI 到共享的 FontEngine
	//   ⇒ 测量基准 = 窗口 DPI = GL 渲染链基准（D-8 在 GL 侧的闭合）。
	const HWND hwnd = static_cast<const Win32RenderContext&>(context).GetHandle();
	m_nativeWindow = hwnd;

	int dpi = (hwnd != nullptr) ? GetDpiForWindow(hwnd) : 0;
	if (dpi <= 0)
	{
		dpi = 96;   // fail-safe（无窗口 / 失败——与 DpiConversion 一致）
	}

	if (m_engine)
	{
		m_engine->SetDpi(dpi);
	}
}

int FreeTypeTextMeasurer::SyncDpi() const
{
	if (m_nativeWindow != nullptr)
	{
		const int winDpi = GetDpiForWindow(static_cast<HWND>(m_nativeWindow));
		if (winDpi > 0 && m_engine)
		{
			m_engine->SetDpi(winDpi);
		}
	}
	return m_engine ? m_engine->Dpi() : 96;
}

Size FreeTypeTextMeasurer::MeasureText(const Font& font, const std::string& text)
{
	// ★ 返回值恒为 **DIP**（`FontEngine` 内部折好——见其 `MeasureText` 注释）
	if (!m_engine)
	{
		return Size{};
	}
	(void)SyncDpi();
	return m_engine->MeasureText(font, text);
}

TextFit FreeTypeTextMeasurer::FitText(const Font& font, const std::string& text,
                                      std::size_t startCp, float maxWidth)
{
	// ★ Phase 29 △4：FT 生产路径 = 转发 `FontEngine::FitText`（advance memo 累积，O(n)——
	//   **不走** `TextMeasurer.h` 的默认二分体）。★ 无 engine ⇒ 放行全串（宽度 0）——
	//   与 `MeasureText` 返回 `Size{}` 的无 engine 口径同族（调用方自行收敛）。
	if (!m_engine)
	{
		const std::size_t totalCp = ByteOffsetToCodepointIndex(text, text.size());
		return TextFit{ (startCp < totalCp) ? (totalCp - startCp) : 0, 0.0f };
	}
	(void)SyncDpi();
	return m_engine->FitText(font, text, startCp, maxWidth);
}

TextFit FreeTypeTextMeasurer::FitText(const Font& font, const std::string& text,
                                      std::size_t startCp, float maxWidth,
                                      const std::vector<char32_t>& cps,
                                      const std::vector<std::uint32_t>& byteOffsets)
{
	// ★ Phase 40：表感知重载——生产路径直接转发 `FontEngine` 的 5 参（复用入参 `cps`，零分配）。
	if (!m_engine)
	{
		// 无 engine ⇒ 放行全串、宽 0（与 4 参 `:46-49` 同口径），但码点数取表 = O(1)
		if (byteOffsets.size() < 2)
		{
			return TextFit{ 0, 0.0f };
		}
		const std::size_t totalCp = byteOffsets.size() - 1;
		return TextFit{ (startCp < totalCp) ? (totalCp - startCp) : 0, 0.0f };
	}
	(void)SyncDpi();
	return m_engine->FitText(font, text, startCp, maxWidth, cps, byteOffsets);
}

float FreeTypeTextMeasurer::LineHeight(const Font& font)
{
	if (!m_engine)
	{
		return font.size;
	}
	(void)SyncDpi();
	return m_engine->LineHeight(font);
}

float FreeTypeTextMeasurer::Ascent(const Font& font)
{
	if (!m_engine)
	{
		return font.size;
	}
	const int effectiveDpi = SyncDpi();
	return std::floor(m_engine->Ascent(font)) * 96.0f / static_cast<float>(effectiveDpi);
}

float FreeTypeTextMeasurer::Descent(const Font& font)
{
	if (!m_engine)
	{
		return 0.0f;
	}
	const int effectiveDpi = SyncDpi();
	return m_engine->Descent(font) * 96.0f / static_cast<float>(effectiveDpi);
}

}
