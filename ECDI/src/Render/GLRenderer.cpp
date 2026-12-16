#include "Render/GLRenderer.h"

#include "ECDI/Core/ECDIAssert.h"             // FRAMEWORK_ASSERT（决策 32 同构：Begin/End 严格配对）
#include "ECDI/Core/Logger.h"
#include "Platform/Win32/Win32RenderContext.h"   // ★ 取 HWND（同 GDIBackend / GDITextMeasurer 先例）
#include "Render/ArcCoverage.h"
#include "Render/PathCoverage.h"                   // ★ Phase 33：弧覆盖度生成器（与 LineCoverage 同族）
#include "Render/BackendContract.h"               // ★ 审计 #62：共享契约件（H3 守卫 / M17 吸附）
#include "Render/FontEngine.h"                   // 诊断用（RasterizeCount）
#include "Render/Utf8Decode.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

namespace ECDI{

namespace {

std::pair<std::uint64_t, std::uint64_t> Hash128ActiveRows(const Image& image) noexcept
{
	std::uint64_t h1 = 14695981039346656037ULL;
	std::uint64_t h2 = 0x9E3779B97F4A7C15ULL;
	const std::size_t activeBytes = static_cast<std::size_t>(image.width) * 4u;
	for (int r = 0; r < image.height; ++r)
	{
		const std::uint8_t* p = image.pixels.data() + static_cast<std::ptrdiff_t>(r) * image.stride;
		for (std::size_t i = 0; i < activeBytes; )
		{
			if (i + 8 <= activeBytes)
			{
				std::uint64_t v = 0;
				std::memcpy(&v, p + i, 8);
				h1 ^= v;
				h1 *= 1099511628211ULL;
				h2 += v + (h2 << 6) + (h2 >> 2);
				h2 ^= h2 >> 30;
				h2 *= 0xBF58476D1CE4E5B9ULL;
				i += 8;
			}
			else
			{
				h1 ^= p[i];
				h1 *= 1099511628211ULL;
				h2 = (h2 * 1315423911ULL) ^ p[i];
				++i;
			}
		}
	}
	return { h1, h2 };
}

GLuint CreateImageTexture(const Image& image)
{
	std::vector<std::uint8_t> rgba;
	rgba.reserve(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4u);
	for (int j = 0; j < image.height; ++j)
	{
		const std::uint8_t* const row = image.pixels.data()
		                              + static_cast<std::ptrdiff_t>(j) * image.stride;
		for (int i = 0; i < image.width; ++i)
		{
			rgba.push_back(row[static_cast<std::size_t>(i) * 4 + 2]);   // R <- B
			rgba.push_back(row[static_cast<std::size_t>(i) * 4 + 1]);   // G
			rgba.push_back(row[static_cast<std::size_t>(i) * 4 + 0]);   // B <- R
			rgba.push_back(row[static_cast<std::size_t>(i) * 4 + 3]);   // A
		}
	}

	GLuint texture = 0;
	glGenTextures(1, &texture);
	if (texture == 0)
	{
		return 0;
	}
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0,
	             GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
	return texture;
}

} // namespace

// ★★ GDI 决策 25 的 GL 对应实现：Rect→像素域**逐边截断**（floor）。GDI 的 `DrawRect` 等把
//    `RECT` 四边各自 `static_cast<LONG>`（截断）后填充 `[left, right)` 的整数像素列；
//    GL 的 quad 用原始浮点边渲染时，分数边的边界像素会被**相邻后画的控件**部分覆盖
//    （实测：贴边控件的焦点框被侧边控件盖住、按钮边框残留深色分数细线）。
//    顶点坐标一律 floor 后，quad 恰好覆盖 `[floor(x), floor(x+w))` 的整数像素列——
//    与 GDI 逐位一致 ⇒ 共享边的像素归属唯一确定。
// ★ 审计 #62 / M17：改走**共享契约件**——`BackendContract::SnapVertex`（单一真相源）。
//   修复前本处自写 `std::floor`，与 GDI 的四套取整口径各自独立（审计 M17：「同一矩形四种口径」）。
//   两端从此共用 `QuantizeEdge` 的边规则（详见 `BackendContract.h` 的口径段与已知偏差记账）。
static float Snap(float v)
{
	return BackendContract::SnapVertex(v);
}

GLRenderer::GLRenderer(std::shared_ptr<FontEngine> fontEngine)
	: m_fontEngine(std::move(fontEngine))
{
}

GLRenderer::~GLRenderer()
{
	// ★ 诊断（Phase 26 D26-5 基准的「计数打印」）：退出时一行汇总——供**人工性能对照**读数。
	//   验收口径是 warm 阶段「glyph 不再栅格化」⇒ 关键读数是 `glyphRasterizations` 与 `atlasMiss`
	//   是否**收敛**（不随滚动帧数增长）。★ `Info` 级：无调试器接收时几乎零成本。
	Logger::Log(LogLevel::Info,
	            L"GLRenderer: frames=" + std::to_wstring(m_frames)
	            + L" atlasMiss=" + std::to_wstring(m_atlas ? m_atlas->MissCount() : 0)
	            + L" glyphRasterizations=" + std::to_wstring(m_fontEngine ? m_fontEngine->RasterizeCount() : 0));

	// ★ 释放顺序（详设 §3-⑧ 不变量的**镜像**）：图像缓存 → 图集（均须在 current context 下删纹理）
	//   → context → DC。必须在 `wglDeleteContext` 之前释放一切 GL 纹理。
	ClearImageCache();
	if (m_atlas)
	{
		m_atlas.reset();                 // ⇒ ~GLGlyphAtlas ⇒ glDeleteTextures
	}
	if (m_gl != nullptr)
	{
		wglMakeCurrent(m_dc, nullptr);
		wglDeleteContext(m_gl);
		m_gl = nullptr;
	}
	if (m_dc != nullptr)
	{
		ReleaseDC(m_hwnd, m_dc);
		m_dc = nullptr;
	}
}

void GLRenderer::Initialize(const PlatformRenderContext& context)
{
	// ★ 与 `GDIBackend` 同一接缝：从类型安全上下文取 HWND（体系内约定，非跨层 dynamic_cast）
	const HWND hwnd = static_cast<const Win32RenderContext&>(context).GetHandle();
	if (hwnd == nullptr)
	{
		Logger::Log(LogLevel::Error, L"GLRenderer: null window handle; GL backend disabled");
		return;                          // m_ready 保持 false ⇒ 全部 DrawXxx 静默 no-op（不崩）
	}
	m_hwnd = hwnd;

	m_dc = GetDC(m_hwnd);
	if (m_dc == nullptr)
	{
		Logger::Log(LogLevel::Error, L"GLRenderer: GetDC failed; GL backend disabled");
		return;
	}

#ifndef PFD_SUPPORT_COMPOSITION
#define PFD_SUPPORT_COMPOSITION 0x00008000
#endif

	PIXELFORMATDESCRIPTOR want{};
	want.nSize      = sizeof(want);
	want.nVersion   = 1;
	want.dwFlags    = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER | PFD_SUPPORT_COMPOSITION;
	want.iPixelType = PFD_TYPE_RGBA;
	want.cColorBits = 32;
	want.cAlphaBits = 8;
	want.iLayerType = PFD_MAIN_PLANE;

	int pixelFormat = ChoosePixelFormat(m_dc, &want);
	if (pixelFormat == 0)
	{
		want.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
		pixelFormat = ChoosePixelFormat(m_dc, &want);
	}
	if (pixelFormat == 0 || !SetPixelFormat(m_dc, pixelFormat, &want))
	{
		Logger::Log(LogLevel::Error, L"GLRenderer: pixel format selection failed; GL backend disabled");
		return;
	}

	// 回读真实能力（是否真双缓冲——`EndFrame` 据此选择 SwapBuffers / glFlush）
	PIXELFORMATDESCRIPTOR real{};
	real.nSize = sizeof(real);
	if (DescribePixelFormat(m_dc, pixelFormat, sizeof(real), &real) != 0)
	{
		m_doubleBuffered = (real.dwFlags & PFD_DOUBLEBUFFER) != 0;
	}

	m_gl = wglCreateContext(m_dc);
	if (m_gl == nullptr || !wglMakeCurrent(m_dc, m_gl))
	{
		Logger::Log(LogLevel::Error, L"GLRenderer: WGL context creation failed; GL backend disabled");
		return;
	}

	// 显式状态初始化（不靠默认）：y 翻转投影下四边形环绕反序 ⇒ 关剔除；2D ⇒ 关深度
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);

	GLint maxTex = 0;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTex);
	m_maxTextureSize = (maxTex >= 256) ? static_cast<int>(maxTex) : GLGlyphAtlas::kSize;

	// 加载 glBlendFuncSeparate（OpenGL 1.4+ / EXT）：衬底模式下保持正确的预乘目标 alpha 合成
	void* blendSepProc = reinterpret_cast<void*>(wglGetProcAddress("glBlendFuncSeparate"));
	if (blendSepProc == nullptr)
	{
		blendSepProc = reinterpret_cast<void*>(wglGetProcAddress("glBlendFuncSeparateEXT"));
	}
	m_blendFuncSeparate = reinterpret_cast<BlendFuncSeparateFn>(blendSepProc);

	// ★★ 创建顺序不变量（详设 §3-⑧）：① context current → ② 图集初始化 → ③ ready
	m_atlas = std::make_unique<GLGlyphAtlas>(m_pendingAtlasMaxPages);
	m_atlas->Initialize();
	if (!m_atlas->IsReady())
	{
		Logger::Log(LogLevel::Error, L"GLRenderer: glyph atlas init failed; GL backend disabled");
		return;
	}

	// 1×1 全亮单元：所有实心 quad 都走图集 ⇒ **整帧只绑一张纹理**（攒批友好，M-5）
	m_solid = m_atlas->Allocate(1, 1);
	if (m_solid.valid)
	{
		const std::vector<std::uint8_t> white(1, 255);
		m_atlas->Upload(m_solid, white);
	}
	m_boundTexture = 0;

	m_ready = true;
}

void GLRenderer::SetBackdropSurface(BackdropMode actual, std::uint32_t clearABGR)
{
	m_backdropActual = actual;
	m_backdropClearABGR = clearABGR;
}

void GLRenderer::RestoreDefaultBlendFunc() const
{
	if (m_backdropActual != BackdropMode::None && m_blendFuncSeparate != nullptr)
	{
		// 衬底模式（Acrylic / Degraded）：RGB 按源 alpha 混合，目标 A 按 Porter-Duff SRC_OVER 累积
		m_blendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
		                    GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	}
	else
	{
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	}
}

void GLRenderer::BeginFrame(const Color& background)
{
	if (!m_ready)
	{
		// ★ #72-①：失败态仍须**验证更新区域**——空白帧的 BeginPaint/EndPaint 对。
		//   跳过验证 ⇒ WM_PAINT 队列一空即重生成（正是下方注释预言的风暴）⇒ WM_TIMER
		//   永不投递 ⇒ 一切定时器饿死（探针实测 4s 内 595571 帧重绘、0 tick——
		//   `.workbuddy/spike/p72/readout-A-defect.txt`）。绘制弃用——此对仅承担
		//   「验证」职责（与下方成功路径的 BeginPaint 同一理由）。
		if (m_hwnd != nullptr)
		{
			PAINTSTRUCT ps;
			BeginPaint(m_hwnd, &ps);
			EndPaint(m_hwnd, &ps);
		}
		return;
	}

	// 决策 32 同构：Begin/End 严格配对
	FRAMEWORK_ASSERT(!m_inFrame);
	m_inFrame = true;

	// ★★★ **更新区域验证**（与 `GDIBackend` 决策 17 同构）——**这不是可选的礼节，是正确性前提**：
	//   不验证更新区域 ⇒ `WM_PAINT` 在消息队列一空就被**重新生成** ⇒ 队列**永不空闲**
	//   ⇒ 而 `WM_TIMER` 只在队列空闲时才被投递 ⇒ **一切定时器饿死**
	//   （回放 tick / auto-close / 光标闪烁 / 动画 tick / ModelProbe 轮询全失效）。
	//   诊断：同一二进制下 GDI 后端定时器正常，GL 后端 7 秒内 `OnTimer` 一次未进。
	//   ★ 渲染仍走 `Initialize` 缓存的 `m_dc`（WGL context 绑定其上，改 DC 会使 context 失效）；
	//     `BeginPaint` 的返回值**弃用**——它在此**只承担「验证更新区域」这一个职责**。
	BeginPaint(m_hwnd, &m_ps);
	m_paintBegun = true;

	// ★ resize = **per-frame 自省**（详设 §3-⑧ / N7：不实现 OnTargetResized 接缝）
	++m_frames;
	RECT rc{};
	GetClientRect(m_hwnd, &rc);
	m_w = rc.right - rc.left;
	m_h = rc.bottom - rc.top;

	// ★★ 审计 #62 / H4：**每帧刷新共享 `FontEngine` 的 DPI**（修复前永不刷新）。
	//   缺陷：本链的 DPI 只在 `FreeTypeTextMeasurer::Initialize` 注入**一次**
	//     （`FreeTypeTextMeasurer.cpp:30` 是全库唯一的生产 `SetDpi` 调用点）⇒ 把窗口拖到
	//     不同 DPI 的显示器后（`WM_DPICHANGED` 只更新了翻译器/几何），**几何按新 DPI 缩放、
	//     字号与 advance 停在旧 DPI** ⇒ 每行 advance 与缩放后布局不匹配
	//     （裁剪 / 光标漂移 / 字形大小错），**直到重启**。
	//   ★ **对照 GDI**：`GDIBackend.cpp:875` 与 `GDITextMeasurer.cpp:89` **每次调用**都读
	//     `GetDpiForWindow` ⇒ GDI 无此缺陷。本处是 GL 侧的对等实现。
	//   ★ **落点选择**：`BeginFrame` 是每帧唯一必经点（与上面 `GetClientRect` 的 per-frame
	//     自省同款）——不新增接缝、不改 `WM_DPICHANGED` 链（那里只更新翻译器，是既有契约）。
	//   ★ **`FontEngine` 是共享对象**（`CreateGLRenderServices` 里 renderer 与 measurer 共用
	//     同一个）⇒ 在此刷新**同时**修正了渲染链与测量链，正是 Phase 26「同源」目标
	//     （S6）的落地；且 `FontEngine` 的各级缓存**键含 dpi**（`GlyphKey.pixelSize` /
	//     `measureCache` 的 dpi 维）⇒ 换 DPI 自然不命中旧缓存，**无需显式清理**。
	if (m_fontEngine)
	{
		const int dpi = GetDpiForWindow(m_hwnd);
		if (dpi > 0)
		{
			m_fontEngine->SetDpi(dpi);   // 幂等赋值；同值调用零代价（缓存键不变 ⇒ 全命中）
		}
	}

	glViewport(0, 0, m_w, m_h);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0.0, static_cast<double>(m_w), static_cast<double>(m_h), 0.0, -1.0, 1.0);   // y 向下（与框架同向）
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();

	if (m_backdropActual != BackdropMode::None)
	{
		// Phase 32 衬底清屏：clearABGR 为小端 BGRA 字节序（B=0..7, G=8..15, R=16..23, A=24..31）
		const float b = static_cast<float>(m_backdropClearABGR & 0xFFu) / 255.0f;
		const float g = static_cast<float>((m_backdropClearABGR >> 8) & 0xFFu) / 255.0f;
		const float r = static_cast<float>((m_backdropClearABGR >> 16) & 0xFFu) / 255.0f;
		const float a = static_cast<float>((m_backdropClearABGR >> 24) & 0xFFu) / 255.0f;
		glClearColor(r, g, b, a);
	}
	else
	{
		glClearColor(background.r, background.g, background.b, 1.0f);
	}
	glClear(GL_COLOR_BUFFER_BIT);

	glEnable(GL_BLEND);
	RestoreDefaultBlendFunc();
	glEnable(GL_TEXTURE_2D);
	if (m_atlas)
	{
		m_atlas->BeginFrame();
	}
	m_boundTexture = 0;
	BindTexture(m_solid.texture != 0 ? m_solid.texture : (m_atlas ? m_atlas->Texture() : 0));

	m_clipStack.clear();
	glDisable(GL_SCISSOR_TEST);
}

void GLRenderer::DrawRect(const Rect& rect, const Color& color)
{
	if (!m_ready)
	{
		return;
	}
	Shade(color);
	TexturedQuad(m_solid.texture, m_solid.x, m_solid.y, 1, 1, rect.x, rect.y, rect.width, rect.height);
}

void GLRenderer::DrawText(const Point& pos, const std::string& text,
                          const Color& color, const Font& font)
{
	if (!m_ready || !m_fontEngine)
	{
		return;
	}

	// ★ 契约：pos = 物理像素（Renderer 已折）；font.size = DIP ⇒ 经 FontEngine 换算（D26-2 唯一路径）
	const int pixelSize = m_fontEngine->PixelSize(font);
	const FaceId faceId = m_fontEngine->FaceIdFor(font.family, font.weight, font.italic);   // Phase 36 批二：显式传参（详设 PD36-8）
	if (faceId == 0)
	{
		return;                          // 无可用 face（FontEngine 已告警）
	}

	// ★★ `pos.y` = **字符单元顶边**（不是基线！）——`GDIBackend::DrawText` 用 `TextOutW`，
	//    其默认对齐 `TA_LEFT | TA_TOP` 把 y 解释为单元顶边。⇒ 基线 = 行顶 + ascent。
	//    ★ 缺这一项会让**整行文字上移一个 ascent**（20px 字号约 21px）——实测与 GDI 差 21px。
	// ★★ 文字**整数吸附**（v1.1 修「文字污染」）：GDI 的 `TextOutW` 只收**整数**坐标
	//    （`static_cast<LONG>` 截断），字形永远落在整数像素网格上；GL 若用分数 pen/baseline，
	//    **hinted 位图会在分数相位下采样**——笔画错相、粗细不一（实测「些许污染」）。
	//    ⇒ pen / baseline 一律 floor 吸附；此后 advance / bearingX / bearingY 全为整数
	//      （FreeType `advance.x >> 6` / `bitmap_left` / `bitmap_top`）⇒ 整行逐字对齐像素网格。
	const float topY = std::floor(pos.y);
	const float ascentPx = std::floor(m_fontEngine->Ascent(font));
	const float descentPx = m_fontEngine->Descent(font);
	const float baseline = topY + ascentPx;

	// ★ 裁剪提前剔除（与 GDIBackend Phase 28 长文本裁剪对齐）：
	//   完全落在裁剪区外或空裁剪区直接返回；水平方向跳过裁剪区左侧字形（不上传图集），超右界即早停
	const bool hasClip = !m_clipStack.empty();
	RECT activeClip{};
	if (hasClip)
	{
		activeClip = m_clipStack.back();
		if (activeClip.left >= activeClip.right || activeClip.top >= activeClip.bottom)
		{
			return;
		}
		const float lineHeightPx = m_fontEngine->LineHeight(font)
			* static_cast<float>(m_fontEngine->Dpi()) / 96.0f;
		const float inkSpanPx = (std::max)(lineHeightPx, ascentPx + descentPx);
		if (topY - 2.0f >= static_cast<float>(activeClip.bottom)
		    || topY + inkSpanPx + 2.0f <= static_cast<float>(activeClip.top))
		{
			return;
		}
	}

	float pen = std::floor(pos.x);
	Shade(color);

	constexpr float kClipLeftMargin = 4.0f;    // 保护斜体/负 bearingX 悬垂
	constexpr float kClipRightMargin = 2.0f;   // 保护右界跨界字形

	for (const char32_t cp : DecodeUtf8(text))
	{
		if (hasClip && pen >= static_cast<float>(activeClip.right) + kClipRightMargin)
		{
			break;   // 后续字形均在裁剪区右侧之外，提前终止
		}

		if (hasClip && pen < static_cast<float>(activeClip.left))
		{
			long advancePx = 0;
			if (m_fontEngine->AdvancePx(font, cp, advancePx))
			{
				if (pen + static_cast<float>(advancePx) + kClipLeftMargin < static_cast<float>(activeClip.left))
				{
					pen += static_cast<float>(advancePx);
					continue;   // 完全位于裁剪区左侧之外，仅推进笔位、不触发字形栅格化与图集上传
				}
			}
		}

		const FontEngine::ResolvedGlyph resolved = m_fontEngine->ResolveGlyph(font, cp);
		if (resolved.faceId == 0 || resolved.glyphIndex == 0)
		{
			// ★★ 审计 #62 / H2：主 face 与回退链均缺字形时仍须推进笔位（与测量链同源）。
			long advancePx = 0;
			if (m_fontEngine->AdvancePx(font, cp, advancePx))
			{
				pen += static_cast<float>(advancePx);   // ★ 位置推进（不绘制——主 face 与回退链均无此字形）
			}
			continue;
		}

		const GlyphKey key{ resolved.faceId, resolved.glyphIndex, pixelSize,
		                    static_cast<std::uint8_t>(HintingMode::Normal) };
		const std::size_t missBefore = m_atlas->MissCount();
		const GlyphSlot slot = m_atlas->GetOrCreate(key, *m_fontEngine);
		if (m_atlas->MissCount() != missBefore)
		{
			m_boundTexture = 0;   // Upload 可能切页绑定纹理，保守失效缓存态防脱耦
		}

		// ★ FreeType 位图行序 = **top-down** ⇒ 常规 UV（低 v → quad 顶），**不翻转**
		//   （spike 的 `TexturedQuadYUp` 是给其自带 bottom-up 光栅器用的——此处不适用）
		if (slot.valid && slot.w > 0 && slot.h > 0)
		{
			TexturedQuad(slot.texture, slot.x, slot.y, slot.w, slot.h,
			             pen + slot.bearingX,                 // 左端 = 笔位 + bitmap_left
			             baseline - slot.bearingY,            // 顶端 = 基线 − bitmap_top（bearingY 向上量）
			             static_cast<float>(slot.w), static_cast<float>(slot.h));
		}

		// ★★ 无论 valid 与否都推进笔位（详设 §1.4：图集失败只影响可见性、不影响排版位置）
		pen += slot.advance;
	}
}

void GLRenderer::DrawLine(const Point& start, const Point& end, float width, const Color& color)
{
	if (!m_ready)
	{
		return;
	}

	// ★ 覆盖度复用（S2）：与 GDI 侧**同一个平台无关生成器**（`Render/LineCoverage.h`）
	const LineCoverageGrid grid = GenerateLineCoverage(start.x, start.y, end.x, end.y, width);
	if (grid.Empty())
	{
		return;
	}

	if (grid.width > GLGlyphAtlas::kSize || grid.height > GLGlyphAtlas::kSize)
	{
		if (DrawCoverageGridDirect(grid, color))
		{
			return;
		}
		const float halfWidth = (std::max)(0.5f, static_cast<float>(std::lround(width)) * 0.5f);
		Shade(color);
		SolidSegment(start.x, start.y, end.x, end.y, halfWidth);
		return;
	}

	const GlyphSlot slot = LineSlot(grid, start.x, start.y, end.x, end.y, width);
	if (!slot.valid)
	{
		if (DrawCoverageGridDirect(grid, color))
		{
			return;
		}
		const float halfWidth = (std::max)(0.5f, static_cast<float>(std::lround(width)) * 0.5f);
		Shade(color);
		SolidSegment(start.x, start.y, end.x, end.y, halfWidth);
		return;
	}

	Shade(color);
	TexturedQuad(slot.texture, slot.x, slot.y, grid.width, grid.height,
	             static_cast<float>(grid.originX), static_cast<float>(grid.originY),
	             static_cast<float>(grid.width), static_cast<float>(grid.height));
}

void GLRenderer::DrawArc(const Point& center, float radius,
                         float startAngleDeg, float sweepAngleDeg,
                         float width, const Color& color)
{
	// ★ C33-4 全表在 `NormalizeArc` 内一次判完（**唯一实现**——两端同符号调用）
	const BackendContract::ArcParams p =
		BackendContract::NormalizeArc(center.x, center.y, radius,
		                              startAngleDeg, sweepAngleDeg, width);
	if (!p.drawable || !m_ready)
	{
		return;   // 非就绪 = 全部绘制静默 no-op（既有形态）
	}

	// ★ 覆盖度复用：与 GDI 侧**同一个平台无关生成器**（`Render/ArcCoverage.h`）。
	//   GL 侧采样密度固定 8 = `GenerateLineCoverage` 的既有默认（`GLRenderer` 没有
	//   角缓存旋钮）⇒ 与 `DrawLine` 的既有一致性状态**相同**，非本 Phase 新引入的分歧（O33-1）。
	const LineCoverageGrid grid = GenerateArcCoverage(center.x, center.y, radius,
	                                                  startAngleDeg, sweepAngleDeg,
	                                                  width);
	if (grid.Empty())
	{
		return;
	}

	if (grid.width > GLGlyphAtlas::kSize || grid.height > GLGlyphAtlas::kSize)
	{
		if (!DrawCoverageGridDirect(grid, color))
		{
			Logger::Log(LogLevel::Warning,
			            L"GLRenderer: oversized arc direct upload failed - arc skipped");
		}
		return;
	}

	GlyphSlot slot = ArcSlot(grid, p, /*binarize=*/false);
	if (!slot.valid)
	{
		slot = ArcSlot(grid, p, true);
		if (!slot.valid)
		{
			if (DrawCoverageGridDirect(grid, color))
			{
				return;
			}
			Logger::Log(LogLevel::Warning,
			            L"GLRenderer: glyph atlas full - arc skipped");
			return;
		}
	}

	Shade(color);
	TexturedQuad(slot.texture, slot.x, slot.y, grid.width, grid.height,
	             static_cast<float>(grid.originX), static_cast<float>(grid.originY),
	             static_cast<float>(grid.width), static_cast<float>(grid.height));
}

void GLRenderer::StrokePath(const Path& path, float width, const Color& color)
{
	if (!m_ready)
	{
		return;
	}
	const LineCoverageGrid grid = GeneratePathStrokeCoverage(path, width);
	if (grid.Empty())
	{
		return;
	}
	if (!DrawCoverageGridDirect(grid, color))
	{
		Logger::Log(LogLevel::Warning,
		            L"GLRenderer: path stroke direct upload failed - path skipped");
	}
}

void GLRenderer::FillPath(const Path& path, const Color& color, FillRule fillRule)
{
	if (!m_ready)
	{
		return;
	}
	const LineCoverageGrid grid = GeneratePathFillCoverage(path, fillRule);
	if (grid.Empty())
	{
		return;
	}
	if (!DrawCoverageGridDirect(grid, color))
	{
		Logger::Log(LogLevel::Warning,
		            L"GLRenderer: path fill direct upload failed - path skipped");
	}
}

void GLRenderer::DrawRoundedRect(const Rect& rect, float cornerRadius, const Color& color)
{
	if (!m_ready)
	{
		return;
	}

	// 契约层对齐 GDI 侧（GDIBackend.cpp:1147）：空/负矩形 no-op，防 maxRadius 负值违反 std::clamp 前置条件
	if (rect.width <= 0.0f || rect.height <= 0.0f)
	{
		return;
	}

	// ★ Phase 34 统一边量化口径（与 GDIBackend::DrawRoundedRect 的 ToPixelBox 逐字同源）：
	//   边取 QuantizeEdge(floor)，宽高由右/下边减左/上边导出，杜绝分数尺寸截断少 1px
	const int left   = BackendContract::QuantizeEdge(rect.x);
	const int top    = BackendContract::QuantizeEdge(rect.y);
	const int right  = BackendContract::QuantizeEdge(rect.x + rect.width);
	const int bottom = BackendContract::QuantizeEdge(rect.y + rect.height);
	const int w = right - left;
	const int h = bottom - top;
	if (w <= 0 || h <= 0)
	{
		return;
	}
	const int roundedRadius   = static_cast<int>(std::lround(cornerRadius));
	const int maxRadius       = (std::min)(w, h) / 2;
	const int radius          = std::clamp(roundedRadius, 0, maxRadius);
	if (radius <= 0)
	{
		DrawRect(rect, color);
		return;
	}

	const float x = static_cast<float>(left);
	const float y = static_cast<float>(top);
	const float fw = static_cast<float>(w);
	const float fh = static_cast<float>(h);
	const float fr = static_cast<float>(radius);
	Shade(color);

	// ★ 三条**互不重叠**的实心带（与 GDI 的 `DrawRoundedRectOpaqueAA` 同款几何）
	TexturedQuad(m_solid.texture, m_solid.x, m_solid.y, 1, 1, x, y + fr, fw, fh - 2.0f * fr);            // 中带（全宽）
	TexturedQuad(m_solid.texture, m_solid.x, m_solid.y, 1, 1, x + fr, y, fw - 2.0f * fr, fr);           // 上带
	TexturedQuad(m_solid.texture, m_solid.x, m_solid.y, 1, 1, x + fr, y + fh - fr, fw - 2.0f * fr, fr); // 下带

	const GlyphSlot corner = CornerSlot(radius);
	if (!corner.valid)
	{
		// ★★ 审计 #62 / L10（第二个落点）：图集满 ⇒ 补上四角的**实心降级**，不留四个黑洞。
		TexturedQuad(m_solid.texture, m_solid.x, m_solid.y, 1, 1, x,          y,          fr, fr);   // TL
		TexturedQuad(m_solid.texture, m_solid.x, m_solid.y, 1, 1, x + fw - fr, y,          fr, fr);   // TR
		TexturedQuad(m_solid.texture, m_solid.x, m_solid.y, 1, 1, x,          y + fh - fr, fr, fr);   // BL
		TexturedQuad(m_solid.texture, m_solid.x, m_solid.y, 1, 1, x + fw - fr, y + fh - fr, fr, fr);   // BR
		return;
	}

	// 四角复用**同一份 canonical 掩码**，靠 UV 翻转取向（分 4 次调用 —— 与 GDI 的角索引变换等价）
	TexturedQuadUV(corner.texture, corner.x, corner.y, radius, radius, x,          y,          fr, fr, false, false); // TL
	TexturedQuadUV(corner.texture, corner.x, corner.y, radius, radius, x + fw - fr, y,          fr, fr, true,  false); // TR
	TexturedQuadUV(corner.texture, corner.x, corner.y, radius, radius, x,          y + fh - fr, fr, fr, false, true);  // BL
	TexturedQuadUV(corner.texture, corner.x, corner.y, radius, radius, x + fw - fr, y + fh - fr, fr, fr, true,  true);  // BR
}

void GLRenderer::DrawImage(const Rect& dest, const Image& image, const Color& color)
{
	// ★ 审计 L14：dest 非正尺寸**不再绘制**
	if (dest.width <= 0.0f || dest.height <= 0.0f)
	{
		return;
	}

	// ★★ 审计 #62 / H3：源数据完整性守卫
	if (!m_ready || !BackendContract::ImageIsDrawable(image))
	{
		return;
	}

	// Phase 49（D49-1A）：先逐分量 Clamp 到 [0,1] 再早退，严禁在纹理绑定或缓存查询之后早退
	const float cr = std::clamp(color.r, 0.0f, 1.0f);
	const float cg = std::clamp(color.g, 0.0f, 1.0f);
	const float cb = std::clamp(color.b, 0.0f, 1.0f);
	const float ca = std::clamp(color.a, 0.0f, 1.0f);
	if (ca <= 0.0f)
	{
		return;
	}

	// ★ 保守失效：DrawImage 需要临时切换图像纹理，退出前统一重同步至图集纹理
	m_boundTexture = 0;

	const std::size_t byteSize = static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4u;
	GLuint transientTexture = 0;
	GLuint drawTexture = 0;

	if (byteSize > m_maxSingleCachedImageBytes || m_maxImageCacheEntries == 0)
	{
		transientTexture = CreateImageTexture(image);
		if (transientTexture == 0)
		{
			BindTexture(m_solid.texture);
			return;
		}
		drawTexture = transientTexture;
		BindTexture(drawTexture);
	}
	else
	{
		const auto [hLo, hHi] = Hash128ActiveRows(image);
		const ImageCacheKey key{ image.width, image.height, hLo, hHi };
		const auto cached = m_imageCache.find(key);
		if (cached != m_imageCache.end())
		{
			++m_imageCacheHits;
			cached->second.lastUsedTick = ++m_imageCacheTick;
			drawTexture = cached->second.texture;
			BindTexture(drawTexture);
		}
		else
		{
			++m_imageCacheMisses;
			EvictImageCacheFor(byteSize);
			drawTexture = CreateImageTexture(image);
			if (drawTexture == 0)
			{
				BindTexture(m_solid.texture);
				return;
			}
			m_boundTexture = drawTexture;
			m_imageCache.emplace(key, CachedImageEntry{ drawTexture, byteSize, ++m_imageCacheTick });
			m_imageCacheBytes += byteSize;
		}
	}

	// ★ `Image` 契约 = **premultiplied**（`Image.h`）⇒ 用 premult 混合；数据 top-down ⇒ 顶边取 v = 0
	// ★ 预乘混合路径必须传 premultiplied 调制色 (cr*ca, cg*ca, cb*ca, ca)；严禁复用 Shade(color)
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glColor4f(cr * ca, cg * ca, cb * ca, ca);
	glBegin(GL_QUADS);
	glTexCoord2f(0.0f, 0.0f); glVertex2f(Snap(dest.x), Snap(dest.y));
	glTexCoord2f(1.0f, 0.0f); glVertex2f(Snap(dest.x + dest.width), Snap(dest.y));
	glTexCoord2f(1.0f, 1.0f); glVertex2f(Snap(dest.x + dest.width), Snap(dest.y + dest.height));
	glTexCoord2f(0.0f, 1.0f); glVertex2f(Snap(dest.x), Snap(dest.y + dest.height));
	glEnd();

	RestoreDefaultBlendFunc();
	if (transientTexture != 0)
	{
		glDeleteTextures(1, &transientTexture);
	}
	m_boundTexture = 0;
	BindTexture(m_solid.texture != 0 ? m_solid.texture : (m_atlas ? m_atlas->Texture() : 0));
}

void GLRenderer::PushClip(const Rect& rect)
{
	if (!m_ready)
	{
		return;
	}

	// 与 GDI Phase 34（ToPixelRect = BackendContract::QuantizeEdge）及下方 DrawFocusRect 统一走 floor 边量化（闭合 #75 ①）
	RECT rc{ static_cast<LONG>(BackendContract::QuantizeEdge(rect.x)),
	         static_cast<LONG>(BackendContract::QuantizeEdge(rect.y)),
	         static_cast<LONG>(BackendContract::QuantizeEdge(rect.x + rect.width)),
	         static_cast<LONG>(BackendContract::QuantizeEdge(rect.y + rect.height)) };
	if (!m_clipStack.empty())
	{
		const RECT& top = m_clipStack.back();
		rc.left   = (std::max)(rc.left, top.left);
		rc.top    = (std::max)(rc.top, top.top);
		rc.right  = (std::min)(rc.right, top.right);
		rc.bottom = (std::min)(rc.bottom, top.bottom);
	}
	m_clipStack.push_back(rc);
	ApplyScissor();
}

void GLRenderer::PopClip()
{
	if (!m_ready)
	{
		return;
	}
	if (!m_clipStack.empty())
	{
		m_clipStack.pop_back();
	}
	ApplyScissor();
}

void GLRenderer::DrawFocusRect(const Rect& rect, float cornerRadius, const Color& color)
{
	if (!m_ready)
	{
		return;
	}

	// ★★ 与 GDI **同几何**（`GDIBackend::DrawFocusRect` §8.4）：沿「4 直线 + 4 圆弧」周界
	//    连续 **3px 实 + 3px 空**，圆角跟随 `cornerRadius`。
	//    ★ 修正（原实现）：忽略 `cornerRadius` 画方框 ⇒ 圆角控件的焦点框在**四角外凸**，
	//      与 GDI 的圆角焦点框语义不符（契约 C-5：同 `RenderCommand` ⇒ 同语义操作）。
	// 与 GDIBackend::DrawFocusRect / PushClip 统一走 BackendContract::QuantizeEdge（floor）
	const float fLeft   = static_cast<float>(BackendContract::QuantizeEdge(rect.x));
	const float fTop    = static_cast<float>(BackendContract::QuantizeEdge(rect.y));
	const float fRight  = static_cast<float>(BackendContract::QuantizeEdge(rect.x + rect.width) - 1);
	const float fBottom = static_cast<float>(BackendContract::QuantizeEdge(rect.y + rect.height) - 1);

	// 弧心基于**几何边界** [x, x+w) × [y, y+h)——与 `DrawRoundedRect` 的形状语义一致（GDI 同款修正）
	const float gRight  = static_cast<float>(BackendContract::QuantizeEdge(rect.x + rect.width));
	const float gBottom = static_cast<float>(BackendContract::QuantizeEdge(rect.y + rect.height));
	const float r = (std::min)(cornerRadius, (std::min)(gRight - fLeft, gBottom - fTop) * 0.5f);

	struct Seg
	{
		bool  arc = false;
		float x1 = 0.0f, y1 = 0.0f, x2 = 0.0f, y2 = 0.0f;   // 直线端点
		float cx = 0.0f, cy = 0.0f, a1 = 0.0f, a2 = 0.0f;   // 圆弧：圆心 + 起止角
		float len = 0.0f;                                   // 周界弧长
	};
	std::vector<Seg> segs;
	constexpr float kPi = 3.14159265f;
	const auto AddLine = [&segs](float x1, float y1, float x2, float y2)
	{
		const float dx = x2 - x1, dy = y2 - y1;
		segs.push_back(Seg{ false, x1, y1, x2, y2, 0.0f, 0.0f, 0.0f, 0.0f, std::sqrt(dx * dx + dy * dy) });
	};
	const auto AddArc = [&segs, r](float cx, float cy, float a1, float a2)
	{
		segs.push_back(Seg{ true, 0.0f, 0.0f, 0.0f, 0.0f, cx, cy, a1, a2, r * (a2 - a1) });
	};

	// 上 → 右上 → 右 → 右下 → 下 → 左下 → 左 → 左上（沿周界连续顺序）
	if (r <= 0.0f)
	{
		AddLine(fLeft, fTop, fRight, fTop);
		AddLine(fRight, fTop, fRight, fBottom);
		AddLine(fRight, fBottom, fLeft, fBottom);
		AddLine(fLeft, fBottom, fLeft, fTop);
	}
	else
	{
		AddLine(fLeft + r, fTop, gRight - r, fTop);
		AddArc(gRight - r, fTop + r, -kPi * 0.5f, 0.0f);
		AddLine(fRight, fTop + r, fRight, fBottom - r);
		AddArc(gRight - r, gBottom - r, 0.0f, kPi * 0.5f);
		AddLine(gRight - r, fBottom, fLeft + r, fBottom);
		AddArc(fLeft + r, gBottom - r, kPi * 0.5f, kPi);
		AddLine(fLeft, fBottom - r, fLeft, fTop + r);
		AddArc(fLeft + r, fTop + r, kPi, kPi * 1.5f);
	}

	float total = 0.0f;
	for (const Seg& s : segs)
	{
		total += s.len;
	}

	// 周界弧长 → 坐标（★ 同 GDI：clamp 到可见像素范围，避免无 clip 时越界 1px 绘制）
	const auto PointAt = [&](float s)
	{
		float px = fLeft, py = fTop, acc = 0.0f;
		for (const Seg& seg : segs)
		{
			if (s < acc + seg.len + 1e-4f)
			{
				const float u = s - acc;
				if (!seg.arc)
				{
					const float t = (seg.len > 0.0f) ? u / seg.len : 0.0f;
					px = seg.x1 + (seg.x2 - seg.x1) * t;
					py = seg.y1 + (seg.y2 - seg.y1) * t;
				}
				else
				{
					const float a = seg.a1 + u / r;
					px = seg.cx + r * std::cos(a);
					py = seg.cy + r * std::sin(a);
				}
				break;                   // 命中即止
			}
			acc += seg.len;
		}
		return std::pair<float, float>{ (std::min)((std::max)(px, fLeft), fRight),
		                                (std::min)((std::max)(py, fTop), fBottom) };
	};

	Shade(color);
	constexpr float kDash = 3.0f;
	constexpr float kGap  = 3.0f;
	constexpr int   kSub  = 8;           // 实心段细分（弧线平滑——同 GDI）
	float t = 0.0f;
	bool draw = true;
	while (t < total)
	{
		const float t2 = (std::min)(t + (draw ? kDash : kGap), total);
		if (draw)
		{
			auto [px, py] = PointAt(t);
			for (int i = 1; i <= kSub; ++i)
			{
				const auto [qx, qy] = PointAt(t + (t2 - t) * static_cast<float>(i)
				                                / static_cast<float>(kSub));
				// ★ +0.5：把「像素索引」转成**像素中心** ⇒ 1px 宽的划恰好吃满一格（不糊成两格）
				SolidSegment(px + 0.5f, py + 0.5f, qx + 0.5f, qy + 0.5f, 0.5f);
				px = qx;
				py = qy;
			}
		}
		t = t2;
		draw = !draw;
	}
}

void GLRenderer::SolidSegment(float x0, float y0, float x1, float y1, float halfWidth)
{
	BindTexture(m_solid.texture);
	// 以 (x0,y0)-(x1,y1) 为轴、垂直半宽 halfWidth 的**实心**四边形（走 1×1 全亮单元）
	// ★ 顶点同样过 Snap（floor）：分数坐标的弧线段量化到像素网格——与 GDI 的整数像素划一致
	float dx = x1 - x0, dy = y1 - y0;
	const float len = std::sqrt(dx * dx + dy * dy);
	if (len <= 0.0f)
	{
		return;
	}
	dx /= len;
	dy /= len;
	const float nx = -dy * halfWidth;
	const float ny =  dx * halfWidth;

	// ★ 四个顶点取**同一个**实心 texel 的 UV ⇒ 恒定颜色（NEAREST 无插值——几何才是形状）
	const float size = static_cast<float>(GLGlyphAtlas::kSize);
	const float u = static_cast<float>(m_solid.x) / size;
	const float v = static_cast<float>(m_solid.y) / size;

	glBegin(GL_QUADS);
	glTexCoord2f(u, v); glVertex2f(Snap(x0 + nx), Snap(y0 + ny));
	glTexCoord2f(u, v); glVertex2f(Snap(x1 + nx), Snap(y1 + ny));
	glTexCoord2f(u, v); glVertex2f(Snap(x1 - nx), Snap(y1 - ny));
	glTexCoord2f(u, v); glVertex2f(Snap(x0 - nx), Snap(y0 - ny));
	glEnd();
}

void GLRenderer::EndFrame()
{
	if (!m_ready)
	{
		return;
	}

	// 决策 32 同构：Begin/End 严格配对
	FRAMEWORK_ASSERT(m_inFrame);
	m_inFrame = false;

	if (m_doubleBuffered)
	{
		SwapBuffers(m_dc);
	}
	else
	{
		glFlush();
	}

	// ★★★ **更新区域验证的收尾**（见 `BeginFrame` 的说明）——必须**无条件**执行：
	//   漏掉 ⇒ 定时器饿死。★ 与 `m_ready` 无关：即便渲染中途失败，帧边界仍须闭合
	//   （故 `BeginFrame` 里 `!m_ready` 的早退不会与此处产生「Begin 了但没 End」的不配对）。
	if (m_paintBegun)
	{
		m_paintBegun = false;
		EndPaint(m_hwnd, &m_ps);
	}
}

// ══════════════════════════════════════════════════════════════════════════
// 内部：quad 合成 / 覆盖度槽位 / 裁剪
// ══════════════════════════════════════════════════════════════════════════

void GLRenderer::Shade(const Color& color) const
{
	glColor4f(color.r, color.g, color.b, color.a);
}

// ★★ GDI 决策 25 的 GL 对应实现：Rect→像素域**逐边截断**（floor）。GDI 的 `DrawRect` 等把
//    `RECT` 四边各自 `static_cast<LONG>`（截断）后填充 `[left, right)` 的整数像素列；
//    GL 的 quad 用原始浮点边渲染时，分数边的边界像素会被**相邻后画的控件**部分覆盖
//    （实测：贴边控件的焦点框被侧边控件盖住、按钮边框残留深色分数细线）。
//    顶点坐标一律 floor 后，quad 恰好覆盖 `[floor(x), floor(x+w))` 的整数像素列——
//    与 GDI 逐位一致 ⇒ 共享边的像素归属唯一确定。

void GLRenderer::BindTexture(unsigned int tex)
{
	const GLuint glTex = static_cast<GLuint>(tex);
	if (glTex != 0 && m_boundTexture != glTex)
	{
		glBindTexture(GL_TEXTURE_2D, glTex);
		m_boundTexture = glTex;
	}
}

bool GLRenderer::DrawCoverageGridDirect(const LineCoverageGrid& grid, const Color& color)
{
	if (!m_ready || grid.Empty() || grid.width <= 0 || grid.height <= 0)
	{
		return false;
	}

	const int maxTile = (std::max)(256, m_maxTextureSize);
	GLuint tex = 0;
	glGenTextures(1, &tex);
	if (tex == 0)
	{
		return false;
	}

	m_boundTexture = 0;
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	Shade(color);

	if (grid.width <= maxTile && grid.height <= maxTile)
	{
		glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, grid.width, grid.height, 0,
		             GL_ALPHA, GL_UNSIGNED_BYTE, grid.coverage.data());
		const float x0 = Snap(static_cast<float>(grid.originX));
		const float y0 = Snap(static_cast<float>(grid.originY));
		const float x1 = Snap(static_cast<float>(grid.originX + grid.width));
		const float y1 = Snap(static_cast<float>(grid.originY + grid.height));
		glBegin(GL_QUADS);
		glTexCoord2f(0.0f, 0.0f); glVertex2f(x0, y0);
		glTexCoord2f(1.0f, 0.0f); glVertex2f(x1, y0);
		glTexCoord2f(1.0f, 1.0f); glVertex2f(x1, y1);
		glTexCoord2f(0.0f, 1.0f); glVertex2f(x0, y1);
		glEnd();
	}
	else
	{
		std::vector<std::uint8_t> tileBuf;
		for (int ty = 0; ty < grid.height; ty += maxTile)
		{
			const int th = (std::min)(maxTile, grid.height - ty);
			for (int tx = 0; tx < grid.width; tx += maxTile)
			{
				const int tw = (std::min)(maxTile, grid.width - tx);
				tileBuf.resize(static_cast<std::size_t>(tw) * static_cast<std::size_t>(th));
				bool anyNonZero = false;
				for (int row = 0; row < th; ++row)
				{
					const std::uint8_t* src = grid.coverage.data()
						+ static_cast<std::size_t>(ty + row) * static_cast<std::size_t>(grid.width)
						+ static_cast<std::size_t>(tx);
					std::uint8_t* dst = tileBuf.data()
						+ static_cast<std::size_t>(row) * static_cast<std::size_t>(tw);
					std::memcpy(dst, src, static_cast<std::size_t>(tw));
					if (!anyNonZero)
					{
						for (int col = 0; col < tw; ++col)
						{
							if (dst[col] != 0)
							{
								anyNonZero = true;
								break;
							}
						}
					}
				}
				if (!anyNonZero)
				{
					continue;   // 跳过全空分块
				}
				glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, tw, th, 0,
				             GL_ALPHA, GL_UNSIGNED_BYTE, tileBuf.data());
				const float x0 = Snap(static_cast<float>(grid.originX + tx));
				const float y0 = Snap(static_cast<float>(grid.originY + ty));
				const float x1 = Snap(static_cast<float>(grid.originX + tx + tw));
				const float y1 = Snap(static_cast<float>(grid.originY + ty + th));
				glBegin(GL_QUADS);
				glTexCoord2f(0.0f, 0.0f); glVertex2f(x0, y0);
				glTexCoord2f(1.0f, 0.0f); glVertex2f(x1, y0);
				glTexCoord2f(1.0f, 1.0f); glVertex2f(x1, y1);
				glTexCoord2f(0.0f, 1.0f); glVertex2f(x0, y1);
				glEnd();
			}
		}
	}

	glDeleteTextures(1, &tex);
	m_boundTexture = 0;
	BindTexture(m_solid.texture != 0 ? m_solid.texture : (m_atlas ? m_atlas->Texture() : 0));
	return true;
}

void GLRenderer::ClearImageCache()
{
	for (auto& kv : m_imageCache)
	{
		if (kv.second.texture != 0)
		{
			const GLuint tex = kv.second.texture;
			glDeleteTextures(1, &tex);
		}
	}
	m_imageCache.clear();
	m_imageCacheBytes = 0;
	m_boundTexture = 0;
}

void GLRenderer::EvictImageCacheFor(std::size_t incomingBytes)
{
	while ((m_imageCache.size() >= m_maxImageCacheEntries
	        || m_imageCacheBytes + incomingBytes > m_maxImageCacheBytes)
	       && !m_imageCache.empty())
	{
		auto victim = m_imageCache.begin();
		for (auto it = std::next(m_imageCache.begin()); it != m_imageCache.end(); ++it)
		{
			if (it->second.lastUsedTick < victim->second.lastUsedTick)
			{
				victim = it;
			}
		}
		if (victim->second.texture != 0)
		{
			const GLuint tex = victim->second.texture;
			if (m_boundTexture == tex)
			{
				m_boundTexture = 0;
			}
			glDeleteTextures(1, &tex);
		}
		m_imageCacheBytes -= victim->second.byteSize;
		m_imageCache.erase(victim);
		++m_imageCacheEvictions;
	}
}

void GLRenderer::SetAtlasMaxPagesForTests(std::size_t maxPages)
{
	const std::size_t clamped = (maxPages < GLGlyphAtlas::kMinMaxPages)
		? GLGlyphAtlas::kMinMaxPages
		: maxPages;
	m_pendingAtlasMaxPages = clamped;
	if (m_atlas)
	{
		m_atlas->SetMaxPagesForTests(maxPages);
	}
}

void GLRenderer::SetImageCacheLimitsForTests(std::size_t maxEntries, std::size_t maxBytes)
{
	m_maxImageCacheEntries = (maxEntries < 1) ? 1 : maxEntries;
	m_maxImageCacheBytes = maxBytes;
	if (maxBytes == 0)
	{
		m_maxSingleCachedImageBytes = 0;
	}
	else
	{
		m_maxSingleCachedImageBytes = (std::max<std::size_t>)(
			1, (std::min)(maxBytes / 2, kDefaultMaxSingleCachedImageBytes));
	}
	if (m_ready)
	{
		EvictImageCacheFor(0);
	}
}

bool GLRenderer::CaptureBackbufferRGBA(int& outW, int& outH, std::vector<std::uint8_t>& outRgba) const
{
	outW = 0;
	outH = 0;
	outRgba.clear();

	if (!m_ready || !m_inFrame || m_w <= 0 || m_h <= 0)
	{
		Logger::Log(LogLevel::Warning,
		            L"GLRenderer::CaptureBackbufferRGBA: called outside ready active frame");
		return false;
	}

	while (glGetError() != GL_NO_ERROR) { }
	glFinish();
	glReadBuffer(m_doubleBuffered ? GL_BACK : GL_FRONT);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);

	const std::size_t rowBytes = static_cast<std::size_t>(m_w) * 4u;
	std::vector<std::uint8_t> bottomUp(rowBytes * static_cast<std::size_t>(m_h));
	glReadPixels(0, 0, m_w, m_h, GL_RGBA, GL_UNSIGNED_BYTE, bottomUp.data());
	if (glGetError() != GL_NO_ERROR)
	{
		Logger::Log(LogLevel::Warning, L"GLRenderer::CaptureBackbufferRGBA: glReadPixels error");
		return false;
	}

	outRgba.resize(bottomUp.size());
	for (int y = 0; y < m_h; ++y)
	{
		const std::size_t srcRow = static_cast<std::size_t>(m_h - 1 - y) * rowBytes;
		const std::size_t dstRow = static_cast<std::size_t>(y) * rowBytes;
		std::memcpy(outRgba.data() + dstRow, bottomUp.data() + srcRow, rowBytes);
	}
	outW = m_w;
	outH = m_h;
	return true;
}

void GLRenderer::TexturedQuad(unsigned int tex, int ax, int ay, int aw, int ah,
                              float x, float y, float w, float h)
{
	BindTexture(tex);
	const float size = static_cast<float>(GLGlyphAtlas::kSize);
	const float u0 = static_cast<float>(ax) / size;
	const float v0 = static_cast<float>(ay) / size;
	const float u1 = static_cast<float>(ax + aw) / size;
	const float v1 = static_cast<float>(ay + ah) / size;

	const float x0 = Snap(x), y0 = Snap(y);
	const float x1 = Snap(x + w), y1 = Snap(y + h);
	glBegin(GL_QUADS);
	glTexCoord2f(u0, v0); glVertex2f(x0, y0);
	glTexCoord2f(u1, v0); glVertex2f(x1, y0);
	glTexCoord2f(u1, v1); glVertex2f(x1, y1);
	glTexCoord2f(u0, v1); glVertex2f(x0, y1);
	glEnd();
}

void GLRenderer::TexturedQuadUV(unsigned int tex, int ax, int ay, int aw, int ah,
                                float x, float y, float w, float h, bool flipU, bool flipV)
{
	BindTexture(tex);
	const float size = static_cast<float>(GLGlyphAtlas::kSize);
	float u0 = static_cast<float>(ax) / size;
	float v0 = static_cast<float>(ay) / size;
	float u1 = static_cast<float>(ax + aw) / size;
	float v1 = static_cast<float>(ay + ah) / size;
	if (flipU) { std::swap(u0, u1); }
	if (flipV) { std::swap(v0, v1); }

	const float x0 = Snap(x), y0 = Snap(y);
	const float x1 = Snap(x + w), y1 = Snap(y + h);
	glBegin(GL_QUADS);
	glTexCoord2f(u0, v0); glVertex2f(x0, y0);
	glTexCoord2f(u1, v0); glVertex2f(x1, y0);
	glTexCoord2f(u1, v1); glVertex2f(x1, y1);
	glTexCoord2f(u0, v1); glVertex2f(x0, y1);
	glEnd();
}

GlyphSlot GLRenderer::CornerSlot(int radius)
{
	const auto cached = m_cornerSlots.find(radius);
	if (cached != m_cornerSlots.end())
	{
		if (m_atlas->IsSlotAlive(cached->second))
		{
			m_atlas->TouchSlot(cached->second);
			return cached->second;
		}
		m_cornerSlots.erase(cached);
	}

	// ★ 复用 GDI 侧同一份平台无关生成器（`Render/CornerCoverageMask.h`）——覆盖度复用（S2）
	const CornerCoverageMask& mask = m_cornerMasks.Get(radius);
	GlyphSlot slot;
	if (mask.Empty())
	{
		return slot;
	}

	slot = m_atlas->AllocatePaged(mask.radius, mask.radius);
	if (slot.valid)
	{
		m_atlas->Upload(slot, mask.coverage);
		m_boundTexture = 0;
		m_cornerSlots.emplace(radius, slot);
	}
	return slot;
}

GlyphSlot GLRenderer::LineSlot(const LineCoverageGrid& grid,
                               float x0, float y0, float x1, float y1, float width)
{
	// ★ 几何量化到 1/8 px + 网格原点作键（与 ArcSlot 同款：防止跨整数边界时复用旧位图漂移 1px）
	const auto key = std::make_tuple(
		grid.width, grid.height, grid.originX, grid.originY,
		static_cast<int>(std::lround(x0 * 8.0f)), static_cast<int>(std::lround(y0 * 8.0f)),
		static_cast<int>(std::lround(x1 * 8.0f)), static_cast<int>(std::lround(y1 * 8.0f)),
		static_cast<int>(std::lround(width * 8.0f)));

	const auto cached = m_lineSlots.find(key);
	if (cached != m_lineSlots.end())
	{
		if (m_atlas->IsSlotAlive(cached->second))
		{
			m_atlas->TouchSlot(cached->second);
			return cached->second;
		}
		m_lineSlots.erase(cached);
	}

	const GlyphSlot slot = m_atlas->AllocatePaged(grid.width, grid.height);
	if (slot.valid)
	{
		m_atlas->Upload(slot, grid.coverage);
		m_boundTexture = 0;
		m_lineSlots.emplace(key, slot);
	}
	return slot;
}

GlyphSlot GLRenderer::ArcSlot(const LineCoverageGrid& grid,
                              const BackendContract::ArcParams& p, bool binarize)
{
	float startMod = std::fmod(p.startDeg, 360.0f);
	if (startMod < 0.0f)
	{
		startMod += 360.0f;
	}

	const auto key = std::make_tuple(
		grid.width, grid.height, grid.originX, grid.originY,
		static_cast<int>(std::lround(p.cx * 8.0f)),
		static_cast<int>(std::lround(p.cy * 8.0f)),
		static_cast<int>(std::lround(p.radius * 8.0f)),
		static_cast<int>(std::lround(startMod * 8.0f)),
		static_cast<int>(std::lround(p.sweepDeg * 8.0f)),
		static_cast<int>(std::lround(p.halfWidth * 2.0f * 8.0f)),
		binarize ? 1 : 0);

	const auto cached = m_arcSlots.find(key);
	if (cached != m_arcSlots.end())
	{
		if (m_atlas->IsSlotAlive(cached->second))
		{
			m_atlas->TouchSlot(cached->second);
			return cached->second;
		}
		m_arcSlots.erase(cached);
	}

	std::vector<std::uint8_t> pixels = grid.coverage;
	if (binarize)
	{
		for (std::uint8_t& c : pixels)
		{
			c = (c > 0) ? 255 : 0;
		}
	}

	const GlyphSlot slot = m_atlas->AllocatePaged(grid.width, grid.height);
	if (slot.valid)
	{
		m_atlas->Upload(slot, pixels);
		m_boundTexture = 0;
		m_arcSlots.emplace(key, slot);
	}
	return slot;
}

void GLRenderer::ApplyScissor()
{
	// ★ `glScissor` 用 framebuffer 坐标（**y 向上**）—— 必须 y 翻转
	if (m_clipStack.empty())
	{
		glDisable(GL_SCISSOR_TEST);
		return;
	}

	const RECT& rc = m_clipStack.back();

	// ★ 审计 M13：退化/越界守卫。`glScissor` 对负宽高报 `GL_INVALID_VALUE` 且
	// **保留原 scissor 盒** ⇒ 上一级（父）的大 box 继续生效 ⇒ **欠裁剪**
	// （内容溢出到不该画的地方）+ 每帧一个 GL 错误。
	// 可达路径 = M11（TextBox 的 `PushClip` 收到负高文本区，`GetTextAreaHeight()`
	// = height - padding*2 在 `2*padding > height` 时为负）。
	// 修法：把 rc 钳进 framebuffer；钳后若为空（完全在外 / 退化）⇒ 宽高归 0
	// （GL 规定宽高 0 合法且不产错误）——与 GDI 的 `IntersectClipRect` 对空矩形容忍同族语义：
	// **空裁剪区 = 什么都不画**，而不是「残留父裁剪盒」。
	// ⚠️ 类型：rc 是 LONG、m_w/m_h 是 int ⇒ 统一升到 long 再比，避免模板推导冲突。
	const long left   = (std::max)(0L, (std::min)(static_cast<long>(rc.left),   static_cast<long>(m_w)));
	const long right  = (std::max)(0L, (std::min)(static_cast<long>(rc.right),  static_cast<long>(m_w)));
	const long bottom = (std::max)(0L, (std::min)(static_cast<long>(m_h) - static_cast<long>(rc.bottom), static_cast<long>(m_h)));
	const long top    = (std::max)(0L, (std::min)(static_cast<long>(m_h) - static_cast<long>(rc.top),    static_cast<long>(m_h)));
	const long width  = (std::max)(0L, right - left);
	const long height = (std::max)(0L, top - bottom);

	glEnable(GL_SCISSOR_TEST);
	glScissor(static_cast<GLint>(left), static_cast<GLint>(bottom),
	          static_cast<GLsizei>(width), static_cast<GLsizei>(height));
}

}
