#include "RunAllTests.h"
#include "TestFramework.h"

#include "ECDI/Application/Application.h"
#include "ECDI/Core/Path.h"
#include "ECDI/Layout/VerticalLayout.h"
#include "ECDI/Render/PaintContext.h"
#include "ECDI/Render/RenderCommand.h"
#include "ECDI/Widget/Widget.h"
#include "ECDI/Window/Window.h"
#include "Platform/Win32/Win32PlatformWindow.h"
#include "Render/RecordingBackend.h"

#include <memory>
#include <string>
#include <variant>

using namespace ECDI;

namespace {

struct ShellCallRecord {
	std::wstring verb;
	std::wstring file;
	std::wstring params;
	int showCmd = 0;
	INT_PTR returnCode = 42;
};

ShellCallRecord g_lastShellCall;

INT_PTR StubShellExecute(HWND, const wchar_t* verb, const wchar_t* file,
                         const wchar_t* params, int showCmd)
{
	g_lastShellCall.verb = verb ? verb : L"";
	g_lastShellCall.file = file ? file : L"";
	g_lastShellCall.params = params ? params : L"";
	g_lastShellCall.showCmd = showCmd;
	return g_lastShellCall.returnCode;
}

void TestBuildRevealExplorerArgs()
{
	EXPECT_EQ(Win32PlatformWindow::BuildRevealExplorerArgs("D:/Project/ECDI/README.md"),
	          std::wstring(L"/select,\"D:\\Project\\ECDI\\README.md\""));
	EXPECT_TRUE(Win32PlatformWindow::BuildRevealExplorerArgs("").empty());
	EXPECT_TRUE(Win32PlatformWindow::BuildRevealExplorerArgs("bad\"quote.txt").empty());
	EXPECT_TRUE(Win32PlatformWindow::BuildRevealExplorerArgs("bad\nline.txt").empty());
}

void TestRevealAndOpenExternalViaStub()
{
	Application app;
	RenderServices services = CreateDefaultRenderServices();
	Window& window = app.Create("ECDI_P53_Shell", 300, 200, std::move(services));

	auto& win32 = static_cast<Win32PlatformWindow&>(window.GetPlatformWindow());
	win32.SetShellExecuteForTests(&StubShellExecute);

	g_lastShellCall = {};
	g_lastShellCall.returnCode = 42;
	EXPECT_TRUE(window.RevealInFileManager("D:/tmp/test.txt"));
	EXPECT_EQ(g_lastShellCall.file, std::wstring(L"explorer.exe"));
	EXPECT_EQ(g_lastShellCall.params, std::wstring(L"/select,\"D:\\tmp\\test.txt\""));

	g_lastShellCall.returnCode = 2; // <= 32 表示失败
	EXPECT_FALSE(window.RevealInFileManager("D:/tmp/test.txt"));

	g_lastShellCall.returnCode = 42;
	EXPECT_TRUE(window.OpenExternal("https://example.com"));
	EXPECT_EQ(g_lastShellCall.file, std::wstring(L"https://example.com"));
	EXPECT_TRUE(g_lastShellCall.params.empty());
	EXPECT_FALSE(window.OpenExternal("https://bad\nurl"));

	win32.SetShellExecuteForTests(nullptr);
	window.Release();
}

class OpacityProbeWidget final : public Widget {
protected:
	void OnPaint(PaintContext& ctx, int x, int y) override
	{
		ctx.DrawRect(Rect{ static_cast<float>(x), static_cast<float>(y), 20.0f, 20.0f }, Color::White());
		Path p;
		p.MoveTo(static_cast<float>(x), static_cast<float>(y));
		p.LineTo(static_cast<float>(x + 10), static_cast<float>(y + 10));
		ctx.StrokePath(p, 2.0f, Color::White());
	}
};

void TestOpacityStackNestedAndAllCommands()
{
	Widget root;
	root.SetSize(100, 100);
	root.SetOpacity(0.5f);

	auto child = std::make_unique<OpacityProbeWidget>();
	child->SetSize(40, 40);
	child->SetOpacity(0.5f);
	root.AddChild(std::move(child));

	RecordingBackend measurer;
	CommandBuffer cmds;
	PaintContext ctx(cmds, measurer);
	root.Paint(ctx, 0, 0);

	float rectAlpha = -1.0f;
	float pathAlpha = -1.0f;
	for (const auto& cmd : cmds) {
		if (const auto* r = std::get_if<DrawRectCommand>(&cmd)) {
			rectAlpha = r->color.a;
		} else if (const auto* s = std::get_if<StrokePathCommand>(&cmd)) {
			pathAlpha = s->color.a;
		}
	}
	EXPECT_NEAR(rectAlpha, 0.25f, 1e-4);
	EXPECT_NEAR(pathAlpha, 0.25f, 1e-4);
}

void TestTranslationVisualOnlyNoLayoutDirty()
{
	Widget root;
	root.SetSize(100, 100);
	root.SetLayout(std::make_unique<VerticalLayout>(0, true));

	auto childOwned = std::make_unique<OpacityProbeWidget>();
	Widget* child = childOwned.get();
	child->SetSize(40, 20);
	root.AddChild(std::move(childOwned));
	root.Arrange();
	EXPECT_FALSE(root.NeedsLayout());

	child->SetTranslation(7.0f, 11.0f);
	EXPECT_FALSE(root.NeedsLayout());

	RecordingBackend measurer;
	CommandBuffer cmds;
	PaintContext ctx(cmds, measurer);
	root.Paint(ctx, 0, 0);

	float rectX = -1.0f;
	float rectY = -1.0f;
	for (const auto& cmd : cmds) {
		if (const auto* r = std::get_if<DrawRectCommand>(&cmd)) {
			rectX = r->rect.x;
			rectY = r->rect.y;
		}
	}
	EXPECT_NEAR(rectX, 7.0f, 1e-4);
	EXPECT_NEAR(rectY, 11.0f, 1e-4);
}

} // anonymous namespace

void ECDI::Test::RegisterShellAndVisualTests()
{
	GetTestRegistry().Add("PlatformShell.BuildRevealExplorerArgs", &TestBuildRevealExplorerArgs);
	GetTestRegistry().Add("PlatformShell.RevealAndOpenExternalViaStub", &TestRevealAndOpenExternalViaStub);
	GetTestRegistry().Add("WidgetVisual.OpacityStackNestedAndAllCommands", &TestOpacityStackNestedAndAllCommands);
	GetTestRegistry().Add("WidgetVisual.TranslationVisualOnlyNoLayoutDirty", &TestTranslationVisualOnlyNoLayoutDirty);
}
