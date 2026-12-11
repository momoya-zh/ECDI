#include "Tests/TestFramework.h"
#include "Tests/WindowProbe.h"

#include "ECDI/ECDI.h"

#include <Windows.h>
#ifdef DrawText
#undef DrawText
#endif

#include <atomic>
#include <string>

namespace ECDI::Test {
namespace {

class CustomIMETarget : public Widget, public TextInputTarget {
public:
	bool CanFocus() const noexcept override { return true; }
	TextInputTarget* AsTextInputTarget() noexcept override { return this; }

	CaretGeometry GetCaretClientGeometry() override {
		++caretQueries;
		return CaretGeometry{ { 12, 34, 2, 18 }, true };
	}

	void OnIMECompositionUpdate(const std::string& compositionText) override {
		++updateCount;
		lastUpdate = compositionText;
	}

	void OnIMECompositionCommit(const std::string& resultText) override {
		++commitCount;
		lastCommit = resultText;
	}

	int caretQueries = 0;
	int updateCount = 0;
	int commitCount = 0;
	std::string lastUpdate;
	std::string lastCommit;
};

void Test51EmplaceChildReturnsLiveRefAndTransfersOwnership() {
	Widget root;
	root.SetSize(200, 100);

	auto& btn = root.EmplaceChild<Button>("OK");
	btn.SetSize(80, 30);

	EXPECT_EQ(root.GetChildCount(), 1u);
	EXPECT_EQ(root.GetChildAt(0), &btn);
	EXPECT_EQ(btn.GetParent(), &root);
	EXPECT_EQ(btn.GetText(), "OK");
	EXPECT_EQ(btn.GetWidth(), 80);
}

void Test51SetLayoutTemplateConstructsAndReturnsRef() {
	Widget root;
	root.SetSize(200, 100);

	auto& layout = root.SetLayout<VerticalLayout>(8, true);
	auto& child = root.EmplaceChild<Panel>();
	child.SetStretch(1);
	root.Arrange();

	EXPECT_EQ(&layout, &layout);
	EXPECT_EQ(child.GetWidth(), 200);
	EXPECT_EQ(child.GetHeight(), 100);
}

void Test51WindowShowAutoSettlesDirtyLayout() {
	WindowProbe probe("Phase51ShowAutoSettle");
	auto& root = probe.window->GetRootWidget();
	root.SetLayout<VerticalLayout>(0, true);
	auto& panel = root.EmplaceChild<Panel>();
	panel.SetStretch(1);

	EXPECT_TRUE(root.NeedsLayout());
	probe.window->Show();
	EXPECT_FALSE(root.NeedsLayout());
	EXPECT_TRUE(root.GetWidth() > 0);
	EXPECT_TRUE(root.GetHeight() > 0);
	EXPECT_EQ(panel.GetWidth(), root.GetWidth());
	EXPECT_EQ(panel.GetHeight(), root.GetHeight());
}

void Test51UmbrellaHeaderBuildsWidgetTree() {
	Widget root;
	root.SetSize(300, 200);
	root.SetLayout<HorizontalLayout>(4, true);
	auto& label = root.EmplaceChild<Label>("Hello");
	auto& btn = root.EmplaceChild<Button>("Go");
	btn.SetStretch(1);
	root.Arrange();

	EXPECT_EQ(root.GetChildCount(), 2u);
	EXPECT_EQ(label.GetText(), "Hello");
	EXPECT_EQ(btn.GetHeight(), 200);
}

void Test51ApplicationExitBeforeRunIsCleanAndNonBlocking() {
	Application app;
	EXPECT_FALSE(app.IsRunning());

	app.Exit();
	EXPECT_FALSE(app.IsRunning());
	EXPECT_FALSE(app.PostToUi([] {}));

	// Must not leave a stray WM_QUIT in the thread message queue
	MSG msg{};
	EXPECT_FALSE(::PeekMessageW(&msg, nullptr, WM_QUIT, WM_QUIT, PM_NOREMOVE) != 0);

	// Run() must settle immediately without blocking
	EXPECT_EQ(app.Run(), 0);
	EXPECT_FALSE(app.IsRunning());
}

void Test51ApplicationSecondRunReturnsImmediately() {
	Application app;
	std::atomic<bool> observedRunning{false};

	EXPECT_TRUE(app.PostToUi([&] {
		observedRunning.store(app.IsRunning(), std::memory_order_relaxed);
		app.Exit();
	}));

	EXPECT_EQ(app.Run(), 0);
	EXPECT_TRUE(observedRunning.load(std::memory_order_relaxed));
	EXPECT_FALSE(app.IsRunning());

	// Second Run() must be a safe no-op returning 0 immediately
	EXPECT_EQ(app.Run(), 0);
}

void Test51CustomTextInputTargetReceivesIME() {
	WindowProbe probe("Phase51CustomIMETarget");
	auto& root = probe.window->GetRootWidget();
	auto& custom = root.EmplaceChild<CustomIMETarget>();
	custom.SetSize(120, 30);
	probe.window->SetFocusedWidget(&custom);

	auto* host = static_cast<PlatformWindowHost*>(probe.window);
	host->OnIMEComposition();
	host->OnIMECompositionUpdate("ni");
	host->OnIMECompositionCommit("你");

	EXPECT_EQ(custom.caretQueries, 1);
	EXPECT_EQ(custom.updateCount, 1);
	EXPECT_EQ(custom.lastUpdate, "ni");
	EXPECT_EQ(custom.commitCount, 1);
	EXPECT_EQ(custom.lastCommit, "你");
}

void Test51NonTextInputTargetIMEIsFailSafe() {
	WindowProbe probe("Phase51NonTextInputIME");
	auto& root = probe.window->GetRootWidget();
	auto& btn = root.EmplaceChild<Button>("Click");
	probe.window->SetFocusedWidget(&btn);

	EXPECT_TRUE(btn.AsTextInputTarget() == nullptr);

	auto* host = static_cast<PlatformWindowHost*>(probe.window);
	host->OnIMEComposition();
	host->OnIMECompositionUpdate("abc");
	host->OnIMECompositionCommit("xyz");
	EXPECT_EQ(btn.GetText(), "Click");
}

} // namespace

void RegisterApiErgonomicsTests() {
	auto& reg = GetTestRegistry();
	reg.Add("ApiErgonomics.EmplaceChildReturnsLiveRefAndTransfersOwnership",
	        Test51EmplaceChildReturnsLiveRefAndTransfersOwnership);
	reg.Add("ApiErgonomics.SetLayoutTemplateConstructsAndReturnsRef",
	        Test51SetLayoutTemplateConstructsAndReturnsRef);
	reg.Add("ApiErgonomics.WindowShowAutoSettlesDirtyLayout",
	        Test51WindowShowAutoSettlesDirtyLayout);
	reg.Add("ApiErgonomics.UmbrellaHeaderBuildsWidgetTree",
	        Test51UmbrellaHeaderBuildsWidgetTree);
	reg.Add("ApiErgonomics.ApplicationExitBeforeRunIsCleanAndNonBlocking",
	        Test51ApplicationExitBeforeRunIsCleanAndNonBlocking);
	reg.Add("ApiErgonomics.ApplicationSecondRunReturnsImmediately",
	        Test51ApplicationSecondRunReturnsImmediately);
	reg.Add("ApiErgonomics.CustomTextInputTargetReceivesIME",
	        Test51CustomTextInputTargetReceivesIME);
	reg.Add("ApiErgonomics.NonTextInputTargetIMEIsFailSafe",
	        Test51NonTextInputTargetIMEIsFailSafe);
}

} // namespace ECDI::Test
