#pragma once

// ⚠️ Win32 宏防护必须先于任何 ECDI 头：Windows.h 可能已通过其他路径（如 WindowMessageHandler.h）
// 先被展开，`#define DrawText DrawTextW` 已生效——若不在 RenderingBackend.h 之前 #undef，
// 基类声明会被污染成 DrawTextW，导致本类 override 不匹配
// （"only virtual member functions can be marked 'override'"）。
#include <Windows.h>
#ifdef DrawText
#undef DrawText   // 本类用 TextOutW，不碰 GDI DrawTextW
#endif

#include"ECDI/Core/Point.h"
#include"ECDI/Core/Image.h"
#include"ECDI/Render/RenderingBackend.h"
#include"Render/CornerCoverageMask.h"

#include<map>
#include<string>
#include<tuple>
#include<vector>
#include <cstdint>

namespace ECDI {

/// @brief GDI 渲染后端（默认实现，双缓冲完全封装，决策 11/14；7.1.4 拆类——渲染专用）
/// @details
/// - 所有权：Window 经 RenderServices 注入（unique_ptr——7.1.4 决策 35 代价解决）
/// - 双缓冲：BeginFrame 懒创建 + 尺寸自检（决策 15/26），先建后替重建（决策 38）
/// - HDC/HBITMAP/BitBlt 全是实现细节，Window/Renderer 零感知（决策 14）
/// - 句柄注入：Initialize(PlatformRenderContext&) → static_cast<Win32RenderContext> 取 HWND
///   （7.1.4——取代 SetHwnd 过渡；体系内约定，非跨层 dynamic_cast）
/// - 文本绘制：DrawText 用 TextOutW + HFONT 缓存（D1/D3）；测量已拆出 GDITextMeasurer（7.1.4）
class GDIBackend : public RenderingBackend {
public:
	GDIBackend();                          ///< 默认构造（hwnd 空——Initialize 注入）
	~GDIBackend() override;                ///< 决策 18/31 + D1：缓冲与字体缓存统一释放

	void Initialize(const PlatformRenderContext& context) override;   ///< 7.1.4：平台句柄注入（取代 SetHwnd）

	void BeginFrame(const Color& background) override;   ///< 决策 16（18 修订）清屏用本帧背景色 + 17 BeginPaint + 15/26 EnsureBackBuffer
	void DrawRect(const Rect& rect, const Color& color) override;   ///< 决策 21-25
	void DrawText(const Point& pos, const std::string& text,
	              const Color& color, const Font& font) override;   ///< D5/D6：TextOutW；Phase 32 K③ 哨兵修补
	void DrawTextImpl(const Point& pos, const std::string& text,
	                  const Color& color, const Font& font);        ///< Phase 32：原 DrawText 本体（批三拆出——K③ 尾部修补）
	void DrawLine(const Point& start, const Point& end,
	              float width, const Color& color) override;        ///< Phase 8 §8.1：lround + 1px 下限
	void DrawArc(const Point& center, float radius,
	             float startAngleDeg, float sweepAngleDeg,
	             float width, const Color& color) override;    ///< Phase 33：覆盖度网格 → PatchSurface（无 legacy 弧降级——L33-1 有意）
	void StrokePath(const Path& path, float width, const Color& color) override;   ///< Phase 52：矢量路径描边
	void FillPath(const Path& path, const Color& color, FillRule fillRule) override;   ///< Phase 52：矢量路径填充
	void DrawRoundedRect(const Rect& rect, float cornerRadius,
	                     const Color& color) override;              ///< Phase 8 §8.2：NULL_PEN + RoundRect
	void DrawImage(const Rect& dest, const Image& image, const Color& color) override;  ///< Phase 8 §8.3 + Phase 49：DIB + 调制 + AlphaBlend
	void PushClip(const Rect& rect) override;                       ///< Phase 8 §8.5：SaveDC + IntersectClipRect
	void PopClip() override;                                        ///< Phase 8 §8.5：栈空防御 + RestoreDC
	void DrawFocusRect(const Rect& rect, float cornerRadius, const Color& color) override;  ///< Phase 8 §8.4 + 9.5 R4 圆角：PS_DOT + NULL_BRUSH（RoundRect 圆角）
	void EndFrame() override;              ///< 决策 17 EndPaint + 27/29 GetClientRect + BitBlt

	/// @brief 设置抗锯齿开关（Phase 8.6；后端级，默认开启）
	/// @details Internal 头内的公有方法——**不属于公共 API**（`include/ECDI` 零改动）。
	///          用途：L2 测试需要「开/关对照」；生产代码无需调用。
	void SetAntiAliasing(bool enabled) noexcept { m_antiAliasing = enabled; }
	bool IsAntiAliasingEnabled() const noexcept { return m_antiAliasing; }

	// ── Phase 32：窗口衬底（详设 D32-E/R；批一 = 缓冲地基）────────────────

	/// @brief 衬底状态下达（override——签名 = 既有公共枚举 + 原语，外部评审 P1-1）
	/// @details 帧外调用（Window→Renderer→backend），下一帧起整体一致；
	///          提交机制映射 = 本类私有：None/Acrylic → BitBlt 逐字节含 alpha（C32-9），
	///          Degraded → AlphaBlend 预乘源（P4/P5 实证形态）。
	void SetBackdropSurface(BackdropMode actual, std::uint32_t clearABGR) override;

	/// @brief 内部观测缝（Internal 头内的公有方法——**不属于公共 API**，同 SetAntiAliasing 先例）
	/// @details 返回 32bpp top-down DIB 的位指针（BGRA，行距 = width×4）；T32 缓冲级断言用。
	void* DebugBackBufferBits() const noexcept { return m_dibBits; }

	/// @brief 内部观测缝：当前提交分支是否为 AlphaBlend（T32-4 断言用——同上非公共 API）
	bool DebugCommitUsesAlphaBlend() const noexcept { return m_backdropActual == BackdropMode::Degraded; }

private:
	void EnsureBackBuffer();               ///< 决策 15/19/26/38：懒创建 + 尺寸自检 + 先建后替
	void ReleaseBackBuffer();              ///< 决策 20/31：SelectObject(old)→DeleteObject→DeleteDC
	HFONT GetOrCreateFont(const Font& font);   ///< D1+D3+Phase20：缓存取/建 HFONT（键 = size+family+**dpi**；按**窗口 DPI** 把 DIP 字号换算为**物理** lfHeight）
	static COLORREF ToColorRef(const Color& color);   ///< 决策 21/23：ToByte Clamp（DrawRect/DrawText 共用）

	/// @brief 文本发射统一口（★ #71ⓐ：a<1 走字形覆盖度合成；a=1 原样 `TextOutW` 逐位不变）
	/// @details x,y/count 语义与 `TextOutW` 完全一致（TA_LEFT|TA_TOP——`DrawTextImpl` 的
	///          四个发射点共用）。a<1 分支 = 临时白墨黑底光栅 → luminance 覆盖度 →
	///          `BlendCoverageSolid`（与 GL 链「字形光栅 × alpha」的合成语义对齐）。
	void EmitText(LONG x, LONG y, const wchar_t* text, int count, const Color& color, HFONT hfont);

	// ── Phase 32 批三：每命令 alpha 修补（K①..K④——仅衬底模式激活，None 零开销直返）──

	/// @brief 修补矩形 = 命令矩形 ∩ 当前裁剪盒（C32-3；无效/空交集返回 false）
	bool IntersectClipBoxForFixup(RECT& rect) const noexcept;

	/// @brief K①：矩形级 A=255（实心填充——外接矩形 = 覆盖域的唯一命令族）
	void ForceRectAlphaFrosted(const RECT& rect);

	/// @brief K③：哨兵扫描（A=0 且 RGB≠清屏 ⇒ A=255——**按 B,G,R 字节序比对**，C32-11）
	void FixupSentinelFrosted(const RECT& rect);

	/// @brief K②：圆角矩形覆盖率**预乘直写**（三带 cov=1 + 四角 mask；RGB=color×cov×a、
	/// A=255×cov×a——a<1 的半透明填充在预乘表示下与材质天然正确合成；不跑 GDI 绘制）
	void WriteRoundedRectPremultiplied(const Rect& rect, int R, const Color& color,
	                                   const CornerCoverageMask& mask);

	HWND m_hwnd = nullptr;
	PAINTSTRUCT m_ps{};                    ///< 决策 17：帧状态（BeginPaint/EndPaint 配对）
	HDC m_windowDC = nullptr;              ///< BeginPaint 返回值，EndFrame BitBlt 目标
	HDC m_memoryDC = nullptr;
	HBITMAP m_bitmap = nullptr;
	HBITMAP m_oldBitmap = nullptr;         ///< 决策 20：SelectObject 返回值
	int m_bitmapWidth = 0;                 ///< 尺寸自检（决策 26）
	int m_bitmapHeight = 0;
	void* m_dibBits = nullptr;             ///< Phase 32（D32-E）：32bpp top-down DIB 位指针（BGRA）
	BackdropMode m_backdropActual = BackdropMode::None;   ///< Phase 32：衬底实际态（帧外下达）
	std::uint32_t m_backdropClearABGR = 0;                ///< Phase 32：衬底清屏色（AABBGGRR）
	bool m_inFrame = false;                ///< 决策 32：Begin/End 配对断言

	std::vector<int> m_clipStack;          ///< Phase 8 §8.5：SaveDC 返回值栈（Push 时入、Pop 时出）

	// ★ Phase 20（△20）：缓存键**含 DPI** ⇒ 跨屏后旧 DPI 的 HFONT 自然不命中
	//   （需求 D3 的"清字体缓存"由**键隔离**达成——零新增 API，且比显式清理更强：
	//    旧项仍在，只是永不命中）。键 = (weight, size, family, dpi)——Phase 36 C36-2：键一律含 weight。
	std::map<std::tuple<std::uint16_t, float, std::string, bool, int>, HFONT> m_fontCache;   ///< D1+Phase20：Font→HFONT 缓存（键含 DPI；测量缓存归 GDITextMeasurer）

	// ── Phase 8.6：圆角覆盖度抗锯齿 ─────────────────────────────────

	/// @brief 角/线补丁绘制面（Phase 8.6 · Phase 24 矩形化）：32bpp 顶降**预乘** DIB，单个复用、**两维各自只增不减**
	/// @details ⚠️ 仅用于同步、顺序的 GDIBackend 绘制流程；**不保证并发/重入安全**。
	/// 角路径有效区域仅 `[0, R) × [0, R)`（R = 本次调用半径）——`width - R` / `height - R`
	/// 范围内的历史像素**无语义要求**，调用方不得读取或混合该区域；线段路径有效区域 =
	/// 本次覆盖度网格的 `width × height`（原点由网格的 originX/originY 携带）。
	struct PatchSurface {

		HDC dc = nullptr;
		HBITMAP bitmap = nullptr;
		HBITMAP oldBitmap = nullptr;   ///< SelectObject 返回值（释放时先恢复再删——GDI 铁律）
		void* bits = nullptr;
		int width = 0;                 ///< 当前宽（Phase 24 矩形化：只增不减）
		int height = 0;                ///< 当前高（只增不减）
		bool areaWarned = false;       ///< O2：面积诊断 one-shot（2M 像素阈值）

		/// @brief 确保宽/高各自 >= 要求（任一不足则重建为两维 max；成功返回 true）
		bool Ensure(HDC reference, int requiredWidth, int requiredHeight);

		/// @brief 释放（严格逆序：恢复 oldBitmap → DeleteObject → DeleteDC）
		void Release();

	};

	/// @brief 既有两条分支的搬移（行为逐位不变）——R == 0 或 AA 关闭时走此路
	void DrawRoundedRectLegacy(const Rect& rect, float cornerRadius, const Color& color);

	/// @brief a == 1 的 AA 路径：3 条带 FillRect + 4 角补丁（详细设计 §5.3）
	void DrawRoundedRectOpaqueAA(const Rect& rect, int radius, const Color& color,
	                             const CornerCoverageMask& mask);

	/// @brief a < 1 的 AA 路径：全矩形 DIB + 覆盖度（详细设计 §5.4）
	void DrawRoundedRectBlendedAA(const Rect& rect, int radius, const Color& color,
	                              const CornerCoverageMask& mask);

	/// @brief 把掩码 + 颜色按角方向写入 PatchSurface（预乘 BGRA）
	void FillPatchFromMask(const CornerCoverageMask& mask, const Color& color, CornerId corner);

	/// @brief 把 PatchSurface 的 width×height 区域 AlphaBlend 到目标 (x, y)
	void BlendPatch(HDC target, int x, int y, int width, int height);

	/// @brief Phase 24：线段覆盖度路径（AA 开且非「a≥1 轴对齐」时由 DrawLine 进入）
	/// @details 覆盖度生成（`Render/LineCoverage.h`，纯几何）→ `RasterizeMask`（预乘合成）
	///          → 复用 `m_patchSurface` → `BlendPatch`。坐标 **float 直入零取整**（R7）；
	///          失败 fail-safe 落 legacy（沿圆角路径先例：宁可无 AA，不可缺绘制）。
	void DrawLineCoverage(const Point& start, const Point& end, float width, const Color& color);

	/// @brief Phase 24：legacy 线段路径——**原 `DrawLine` 函数体逐字搬入，一字不改**
	/// @details R3/R4 的逐位回归锚：AA 关闭、或 a≥1 且 round 后轴对齐（含退化）时走此路。
	void DrawLineLegacy(const Point& start, const Point& end, float width, const Color& color);

	CornerMaskCache m_cornerMaskCache;   ///< Phase 8.6：覆盖度掩码缓存（键 = effective 整数半径）
	PatchSurface m_patchSurface;         ///< Phase 8.6：角补丁绘制面（复用，只增不减）
	bool m_antiAliasing = true;          ///< Phase 8.6：AA 开关（后端级；默认开）
};

}
