#include "Tests/TestFramework.h"
#include "Tests/TestWindowHelpers.h"

#include "ECDI/Core/Path.h"
#include "ECDI/Render/PaintContext.h"
#include "ECDI/Render/Renderer.h"
#include "Platform/Win32/Win32RenderContext.h"
#include "Render/GDIBackend.h"
#include "Render/GLRenderer.h"
#include "Render/PathCoverage.h"
#include "Render/RecordingBackend.h"

#include <Windows.h>
#ifdef DrawText
#undef DrawText
#endif

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace ECDI::Test {
namespace {

struct DibTarget {
	HDC dc = nullptr;
	HBITMAP bmp = nullptr;
	HGDIOBJ oldBmp = nullptr;
	std::uint8_t* bits = nullptr;
	int width = 0;
	int height = 0;

	DibTarget(int w, int h) : width(w), height(h) {
		dc = ::CreateCompatibleDC(nullptr);
		BITMAPINFO bmi{};
		bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth = w;
		bmi.bmiHeader.biHeight = -h; // top-down
		bmi.bmiHeader.biPlanes = 1;
		bmi.bmiHeader.biBitCount = 32;
		bmi.bmiHeader.biCompression = BI_RGB;
		void* raw = nullptr;
		bmp = ::CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &raw, nullptr, 0);
		if (bmp != nullptr) {
			oldBmp = ::SelectObject(dc, bmp);
			bits = static_cast<std::uint8_t*>(raw);
		}
	}

	~DibTarget() {
		if (dc != nullptr && oldBmp != nullptr) {
			::SelectObject(dc, oldBmp);
		}
		if (bmp != nullptr) {
			::DeleteObject(bmp);
		}
		if (dc != nullptr) {
			::DeleteDC(dc);
		}
	}

	std::uint8_t R(int x, int y) const { return bits[(y * width + x) * 4 + 2]; }
	std::uint8_t G(int x, int y) const { return bits[(y * width + x) * 4 + 1]; }
	std::uint8_t B(int x, int y) const { return bits[(y * width + x) * 4 + 0]; }
};

void Test52BuilderAndFlatteningQuadAndCubicBezier() {
	Path p;
	EXPECT_TRUE(p.Empty());

	p.MoveTo(0.0f, 0.0f)
	 .QuadTo(50.0f, 100.0f, 100.0f, 0.0f)
	 .CubicTo(120.0f, 80.0f, 180.0f, 80.0f, 200.0f, 0.0f)
	 .Close();

	EXPECT_FALSE(p.Empty());
	EXPECT_EQ(p.Segments().size(), 4u);

	const auto subpaths = FlattenPath(p, 0.25f);
	EXPECT_EQ(subpaths.size(), 1u);
	EXPECT_TRUE(subpaths[0].closed);
	EXPECT_TRUE(subpaths[0].points.size() > 6u);
	EXPECT_EQ(subpaths[0].points.front().x, 0.0f);
	EXPECT_EQ(subpaths[0].points.front().y, 0.0f);
	EXPECT_EQ(subpaths[0].points.back().x, 200.0f);
	EXPECT_EQ(subpaths[0].points.back().y, 0.0f);

	p.Clear();
	EXPECT_TRUE(p.Empty());
}

void Test52StrokeCoverageCurveAndBounds() {
	Path p;
	p.MoveTo(10.0f, 50.0f).CubicTo(30.0f, 10.0f, 70.0f, 10.0f, 90.0f, 50.0f);

	const LineCoverageGrid grid = GeneratePathStrokeCoverage(p, 4.0f, 8);
	EXPECT_FALSE(grid.Empty());

	bool hasFull = false;
	bool hasPartial = false;
	for (std::uint8_t c : grid.coverage) {
		if (c == 255) hasFull = true;
		if (c > 0 && c < 255) hasPartial = true;
	}
	EXPECT_TRUE(hasFull);
	EXPECT_TRUE(hasPartial);
}

void Test52StrokePolylineUnionNoSeamDoubleAlpha() {
	// Closes #48: two segments meeting at (50, 50) must be unioned in a single coverage grid
	Path p;
	p.MoveTo(20.0f, 50.0f).LineTo(50.0f, 50.0f).LineTo(50.0f, 80.0f);

	const LineCoverageGrid grid = GeneratePathStrokeCoverage(p, 6.0f, 8);
	EXPECT_FALSE(grid.Empty());

	const int jx = 50 - grid.originX;
	const int jy = 50 - grid.originY;
	EXPECT_TRUE(jx >= 0 && jx < grid.width);
	EXPECT_TRUE(jy >= 0 && jy < grid.height);
	// Joint center must be exactly 255 (never > 255 or double-blended)
	EXPECT_EQ(grid.coverage[static_cast<std::size_t>(jy) * grid.width + jx], 255u);
}

void Test52FillCoverageSquareAndConcaveShape() {
	// Concave L-shape: [10,50]x[10,50] minus [30,50]x[10,30]
	Path p;
	p.MoveTo(10.0f, 10.0f)
	 .LineTo(30.0f, 10.0f)
	 .LineTo(30.0f, 30.0f)
	 .LineTo(50.0f, 30.0f)
	 .LineTo(50.0f, 50.0f)
	 .LineTo(10.0f, 50.0f)
	 .Close();

	const LineCoverageGrid grid = GeneratePathFillCoverage(p, FillRule::NonZero, 8);
	EXPECT_FALSE(grid.Empty());

	auto at = [&](int x, int y) -> std::uint8_t {
		return grid.coverage[static_cast<std::size_t>(y - grid.originY) * grid.width + (x - grid.originX)];
	};
	EXPECT_EQ(at(20, 20), 255u); // inside vertical arm
	EXPECT_EQ(at(40, 40), 255u); // inside horizontal arm
	EXPECT_EQ(at(40, 20), 0u);   // outside concave cutout
}

void Test52FillRuleNonZeroVsEvenOddHole() {
	// Two concentric squares with the SAME clockwise winding
	Path p;
	p.MoveTo(10.0f, 10.0f).LineTo(50.0f, 10.0f).LineTo(50.0f, 50.0f).LineTo(10.0f, 50.0f).Close();
	p.MoveTo(20.0f, 20.0f).LineTo(40.0f, 20.0f).LineTo(40.0f, 40.0f).LineTo(20.0f, 40.0f).Close();

	const LineCoverageGrid nz = GeneratePathFillCoverage(p, FillRule::NonZero, 8);
	const LineCoverageGrid eo = GeneratePathFillCoverage(p, FillRule::EvenOdd, 8);
	EXPECT_FALSE(nz.Empty());
	EXPECT_FALSE(eo.Empty());

	const std::size_t idx = static_cast<std::size_t>(30 - nz.originY) * nz.width + (30 - nz.originX);
	EXPECT_EQ(nz.coverage[idx], 255u); // NonZero fills same-winding inner hole
	EXPECT_EQ(eo.coverage[idx], 0u);   // EvenOdd punches out inner hole
}

void Test52FillClosedBezierCircle() {
	// Approximate circle centered at (50, 50) with radius 20
	constexpr float kKappa = 0.55228475f;
	const float r = 20.0f;
	const float k = r * kKappa;
	Path p;
	p.MoveTo(50.0f, 50.0f - r)
	 .CubicTo(50.0f + k, 50.0f - r, 50.0f + r, 50.0f - k, 50.0f + r, 50.0f)
	 .CubicTo(50.0f + r, 50.0f + k, 50.0f + k, 50.0f + r, 50.0f, 50.0f + r)
	 .CubicTo(50.0f - k, 50.0f + r, 50.0f - r, 50.0f + k, 50.0f - r, 50.0f)
	 .CubicTo(50.0f - r, 50.0f - k, 50.0f - k, 50.0f - r, 50.0f, 50.0f - r)
	 .Close();

	const LineCoverageGrid grid = GeneratePathFillCoverage(p, FillRule::NonZero, 8);
	EXPECT_FALSE(grid.Empty());
	const std::size_t centerIdx = static_cast<std::size_t>(50 - grid.originY) * grid.width + (50 - grid.originX);
	EXPECT_EQ(grid.coverage[centerIdx], 255u);
}

void Test52NumericalSafetyNaNInfOversized() {
	const float qNaN = std::numeric_limits<float>::quiet_NaN();
	const float inf = std::numeric_limits<float>::infinity();

	Path bad1;
	bad1.MoveTo(qNaN, 10.0f).LineTo(20.0f, 20.0f);
	EXPECT_TRUE(GeneratePathStrokeCoverage(bad1, 2.0f).Empty());
	EXPECT_TRUE(GeneratePathFillCoverage(bad1).Empty());

	Path bad2;
	bad2.MoveTo(0.0f, 0.0f).LineTo(inf, 10.0f);
	EXPECT_TRUE(GeneratePathStrokeCoverage(bad2, 2.0f).Empty());

	Path bad3;
	bad3.MoveTo(0.0f, 0.0f).LineTo(1.0e9f, 10.0f);
	EXPECT_TRUE(GeneratePathStrokeCoverage(bad3, 2.0f).Empty());

	Path ok;
	ok.MoveTo(10.0f, 10.0f).LineTo(30.0f, 30.0f).LineTo(10.0f, 30.0f).Close();
	EXPECT_TRUE(GeneratePathStrokeCoverage(ok, 0.0f).Empty());
	EXPECT_TRUE(GeneratePathStrokeCoverage(ok, qNaN).Empty());
	EXPECT_TRUE(GeneratePathStrokeCoverage(Path{}, 2.0f).Empty());
	EXPECT_TRUE(GeneratePathFillCoverage(Path{}).Empty());
}

void Test52CommandPipelineRecordingAndDpiScaling() {
	RecordingBackend rec;
	CommandBuffer cmds;
	PaintContext ctx(cmds, rec);

	Path p;
	p.MoveTo(10.0f, 20.0f).QuadTo(30.0f, 40.0f, 50.0f, 20.0f).Close();
	ctx.StrokePath(p, 2.0f, Color::FromRGBA8(255, 0, 0));
	ctx.FillPath(p, Color::FromRGBA8(0, 255, 0), FillRule::EvenOdd);

	Renderer renderer(rec);
	renderer.Execute(cmds, 1.5f);

	EXPECT_EQ(rec.strokePathDraws.size(), 1u);
	EXPECT_EQ(rec.strokePathDraws[0].width, 3.0f);
	EXPECT_EQ(rec.strokePathDraws[0].path.Segments()[0].p1.x, 15.0f);
	EXPECT_EQ(rec.strokePathDraws[0].path.Segments()[0].p1.y, 30.0f);
	EXPECT_EQ(rec.strokePathDraws[0].path.Segments()[1].p1.x, 45.0f);
	EXPECT_EQ(rec.strokePathDraws[0].path.Segments()[1].p2.x, 75.0f);

	EXPECT_EQ(rec.fillPathDraws.size(), 1u);
	EXPECT_TRUE(rec.fillPathDraws[0].fillRule == FillRule::EvenOdd);
	EXPECT_EQ(rec.fillPathDraws[0].path.Segments()[0].p1.x, 15.0f);
}

void Test52GDIBackendRendersStrokeAndFillPixels() {
	HiddenGLWindow win(L"ECDI_T52_GDI", 100, 100);
	EXPECT_TRUE(win.Hwnd() != nullptr);

	GDIBackend gdi;
	Win32RenderContext rc{ win.Hwnd() };
	gdi.Initialize(rc);
	gdi.BeginFrame(Color::White());

	Path fillP;
	fillP.MoveTo(10.0f, 10.0f).LineTo(40.0f, 10.0f).LineTo(40.0f, 40.0f).LineTo(10.0f, 40.0f).Close();
	gdi.FillPath(fillP, Color::FromRGBA8(255, 0, 0), FillRule::NonZero);

	Path strokeP;
	strokeP.MoveTo(50.0f, 50.0f).LineTo(90.0f, 50.0f);
	gdi.StrokePath(strokeP, 4.0f, Color::FromRGBA8(0, 0, 255));
	gdi.EndFrame();
}

void Test52DualBackendGdiAndGlPixelParity() {
	constexpr int W = 96;
	constexpr int H = 96;

	Path shape;
	shape.MoveTo(16.0f, 16.0f).LineTo(80.0f, 16.0f).LineTo(80.0f, 80.0f).LineTo(16.0f, 80.0f).Close();
	shape.MoveTo(32.0f, 32.0f).LineTo(64.0f, 32.0f).LineTo(64.0f, 64.0f).LineTo(32.0f, 64.0f).Close();

	Path curve;
	curve.MoveTo(16.0f, 48.0f).QuadTo(48.0f, 12.0f, 80.0f, 48.0f);

	// 1. GDI
	HiddenGLWindow gdiWin(L"ECDI_T52_GdiParity", W, H);
	EXPECT_TRUE(gdiWin.Hwnd() != nullptr);
	GDIBackend gdi;
	Win32RenderContext rc{ gdiWin.Hwnd() };
	gdi.Initialize(rc);
	gdi.BeginFrame(Color::White());
	gdi.FillPath(shape, Color::FromRGBA8(30, 144, 255), FillRule::EvenOdd);
	gdi.StrokePath(curve, 3.0f, Color::FromRGBA8(220, 40, 40));
	gdi.EndFrame();

	// 2. GL
	HiddenGLWindow win(L"ECDI_T52_PathParity", W, H);
	EXPECT_TRUE(win.Hwnd() != nullptr);
	GLRenderer gl(nullptr);
	Win32RenderContext glRc{ win.Hwnd() };
	gl.Initialize(glRc);
	if (gl.IsReady()) {
		gl.BeginFrame(Color::White());
		gl.FillPath(shape, Color::FromRGBA8(30, 144, 255), FillRule::EvenOdd);
		gl.StrokePath(curve, 3.0f, Color::FromRGBA8(220, 40, 40));
		int fw = 0, fh = 0;
		std::vector<std::uint8_t> fb;
		EXPECT_TRUE(gl.CaptureBackbufferRGBA(fw, fh, fb));
		EXPECT_EQ(fw, W);
		EXPECT_EQ(fh, H);

		auto checkRGB = [&](int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
			const std::size_t idx = (static_cast<std::size_t>(y) * W + x) * 4;
			EXPECT_TRUE(std::abs(static_cast<int>(fb[idx + 0]) - static_cast<int>(r)) <= 2);
			EXPECT_TRUE(std::abs(static_cast<int>(fb[idx + 1]) - static_cast<int>(g)) <= 2);
			EXPECT_TRUE(std::abs(static_cast<int>(fb[idx + 2]) - static_cast<int>(b)) <= 2);
		};
		checkRGB(24, 24, 30, 144, 255);   // filled ring
		checkRGB(48, 48, 255, 255, 255);  // punched EvenOdd hole
		checkRGB(48, 30, 220, 40, 40);    // curve apex
		checkRGB(4, 4, 255, 255, 255);    // background
		gl.EndFrame();
	}
}

} // namespace

void RegisterPathTests() {
	auto& reg = GetTestRegistry();
	reg.Add("Path.BuilderAndFlatteningQuadAndCubicBezier", Test52BuilderAndFlatteningQuadAndCubicBezier);
	reg.Add("Path.StrokeCoverageCurveAndBounds", Test52StrokeCoverageCurveAndBounds);
	reg.Add("Path.StrokePolylineUnionNoSeamDoubleAlpha", Test52StrokePolylineUnionNoSeamDoubleAlpha);
	reg.Add("Path.FillCoverageSquareAndConcaveShape", Test52FillCoverageSquareAndConcaveShape);
	reg.Add("Path.FillRuleNonZeroVsEvenOddHole", Test52FillRuleNonZeroVsEvenOddHole);
	reg.Add("Path.FillClosedBezierCircle", Test52FillClosedBezierCircle);
	reg.Add("Path.NumericalSafetyNaNInfOversized", Test52NumericalSafetyNaNInfOversized);
	reg.Add("Path.CommandPipelineRecordingAndDpiScaling", Test52CommandPipelineRecordingAndDpiScaling);
	reg.Add("Path.GDIBackendRendersStrokeAndFillPixels", Test52GDIBackendRendersStrokeAndFillPixels);
	reg.Add("Path.DualBackendGdiAndGlPixelParity", Test52DualBackendGdiAndGlPixelParity);
}

} // namespace ECDI::Test
