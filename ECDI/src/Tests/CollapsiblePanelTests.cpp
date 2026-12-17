#include "RunAllTests.h"
#include "TestFramework.h"
#include "ECDI/Widget/CollapsiblePanel.h"
#include "ECDI/Widget/Label.h"
#include "ECDI/Render/PaintContext.h"
#include "ECDI/Render/RenderCommand.h"
#include "Render/RecordingBackend.h"
// ── 审计 M7（#67）：真窗口动画路径用例所需（本文件此前无有窗口用例）──
#include "ECDI/Application/Application.h"
#include "ECDI/Layout/HorizontalLayout.h"
#include "ECDI/Layout/VerticalLayout.h"
#include "ECDI/Window/Window.h"
#include "ECDI/Animation/AnimationManager.h"
#include "WindowProbe.h"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

using namespace ECDI;

namespace {

// ── 无窗口场景（详细设计 §5：SetExpanded 无 Window 时瞬时切换——测试不依赖平台/动画）──

// 1. 默认状态：构造即收起（2026-08-30 v1.2 变更）、方向默认 Down、内容初始隐藏
void TestDefaultCollapsed()
{
    CollapsiblePanel panel;
    EXPECT_FALSE(panel.IsExpanded());
    EXPECT_EQ(panel.GetExpandDirection(), ExpandDirection::Down);
    EXPECT_FALSE(panel.GetContent()->IsVisible());
}

// 2. Down 折叠：h=0、y 不变、内容 invisible、容器内子控件不命中
//（v1.2 默认收起下：SetSize 即呈现收起，SetExpanded(false) 幂等 no-op——断言不变）
void TestDownCollapse()
{
    CollapsiblePanel panel;
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    panel.GetContent()->AddChild([] {
        auto child = std::make_unique<Widget>();
        child->SetPosition(10, 10);
        child->SetSize(50, 30);
        return child;
    }());

    panel.SetExpanded(false);

    EXPECT_FALSE(panel.IsExpanded());
    EXPECT_EQ(panel.GetWidth(), 300);
    EXPECT_EQ(panel.GetHeight(), 0);
    EXPECT_EQ(panel.GetX(), 100);
    EXPECT_EQ(panel.GetY(), 200);               // top 锚定，y 恒定
    EXPECT_FALSE(panel.GetContent()->IsVisible());
    EXPECT_EQ(panel.HitTest(15, 15), nullptr);  // 内容 invisible → 子树跳过命中
}

// 3. Up 折叠：h=0、底边保持（y 变为 y0+h0）——方向须先于 SetSize（初始化约定，v1.2）
void TestUpCollapse()
{
    CollapsiblePanel panel;
    panel.SetExpandDirection(ExpandDirection::Up);
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    panel.SetExpanded(false);                   // 已收起——幂等 no-op

    EXPECT_EQ(panel.GetHeight(), 0);
    EXPECT_EQ(panel.GetY(), 200 + 400);         // bottom 锚定：底边 y+h 恒为 600
    EXPECT_FALSE(panel.GetContent()->IsVisible());
}

// 4. Right 折叠：w=0、x 不变（left 锚定）——方向须先于 SetSize（初始化约定，v1.2）
void TestRightCollapse()
{
    CollapsiblePanel panel;
    panel.SetExpandDirection(ExpandDirection::Right);
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    panel.SetExpanded(false);                   // 已收起——幂等 no-op

    EXPECT_EQ(panel.GetWidth(), 0);
    EXPECT_EQ(panel.GetX(), 100);
    EXPECT_EQ(panel.GetHeight(), 400);          // 非动画轴：高度保持 SetSize 给出值（硬契约）
    EXPECT_FALSE(panel.GetContent()->IsVisible());
}

// 5. Left 折叠：w=0、右边保持（x 变为 x0+w0）——方向须先于 SetSize（初始化约定，v1.2）
void TestLeftCollapse()
{
    CollapsiblePanel panel;
    panel.SetExpandDirection(ExpandDirection::Left);
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    panel.SetExpanded(false);                   // 已收起——幂等 no-op

    EXPECT_EQ(panel.GetWidth(), 0);
    EXPECT_EQ(panel.GetX(), 100 + 300);         // right 锚定：右边 x+w 恒为 400
    EXPECT_FALSE(panel.GetContent()->IsVisible());
}

// 6. 展开恢复：几何回 m_expandedRect、内容可见
void TestExpandRestoresRect()
{
    CollapsiblePanel panel;
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);
    panel.SetExpandDirection(ExpandDirection::Up);

    panel.SetExpanded(false);                   // 折叠（记 100,200,300,400）
    EXPECT_EQ(panel.GetHeight(), 0);

    panel.SetExpanded(true);                    // 展开回基准

    EXPECT_TRUE(panel.IsExpanded());
    EXPECT_EQ(panel.GetX(), 100);
    EXPECT_EQ(panel.GetY(), 200);
    EXPECT_EQ(panel.GetWidth(), 300);
    EXPECT_EQ(panel.GetHeight(), 400);
    EXPECT_TRUE(panel.GetContent()->IsVisible());
}

// 7. 外部改尺寸后重新记忆（冻结点 2 语义）：折叠记 A → 展开 → SetSize B → 再折叠 → 展开回 B
void TestExpandAfterResize()
{
    CollapsiblePanel panel;
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    panel.SetExpanded(false);                   // 记 A (100,200,300,400)
    panel.SetExpanded(true);                    // 回 A

    panel.SetSize(500, 600);                    // 展开态改尺寸 → B

    panel.SetExpanded(false);                   // 再折叠：记 B (100,200,500,600)
    panel.SetExpanded(true);                    // 展开回 B

    EXPECT_EQ(panel.GetX(), 100);
    EXPECT_EQ(panel.GetY(), 200);
    EXPECT_EQ(panel.GetWidth(), 500);
    EXPECT_EQ(panel.GetHeight(), 600);
}

// 8. 幂等：同状态重复 SetExpanded 无副作用
void TestIdempotent()
{
    CollapsiblePanel panel;
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    panel.SetExpanded(false);
    panel.SetExpanded(false);                   // 二次折叠：no-op

    EXPECT_FALSE(panel.IsExpanded());
    EXPECT_EQ(panel.GetHeight(), 0);

    panel.SetExpanded(true);
    panel.SetExpanded(true);                    // 二次展开：no-op

    EXPECT_TRUE(panel.IsExpanded());
    EXPECT_EQ(panel.GetHeight(), 400);
}

// 9. Toggle 翻转状态（默认收起——首次 Toggle = 展开，2026-08-30 v1.2）
void TestToggleFlipsState()
{
    CollapsiblePanel panel;
    panel.SetSize(300, 400);

    panel.Toggle();
    EXPECT_TRUE(panel.IsExpanded());
    EXPECT_EQ(panel.GetHeight(), 400);

    panel.Toggle();
    EXPECT_FALSE(panel.IsExpanded());
    EXPECT_EQ(panel.GetHeight(), 0);
}

// 10. 内容容器：非空、可 AddChild、展开态 SetSize 后容器尺寸跟随
//（收起态容器动画轴为 0——尺寸断言须在展开态查，2026-08-30 v1.2）
void TestContentContainer()
{
    CollapsiblePanel panel;
    panel.SetSize(300, 400);

    EXPECT_NE(panel.GetContent(), nullptr);
    EXPECT_TRUE(panel.GetContent()->GetParent() != nullptr);

    panel.GetContent()->AddChild(std::make_unique<Widget>());
    EXPECT_EQ(panel.GetContent()->GetChildCount(), 1);

    panel.SetExpanded(true);                    // 展开态：容器跟随面板全尺寸
    panel.SetSize(500, 600);
    EXPECT_EQ(panel.GetContent()->GetWidth(), 500);
    EXPECT_EQ(panel.GetContent()->GetHeight(), 600);
}

// 11. 折叠后面板自身命中失效（2026-08-30：Panel 永不命中——ContainsPoint 恒 false；折叠后 h=0 双重不命中）
void TestCollapseHitTestPanelSelf()
{
    CollapsiblePanel panel;
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    panel.SetExpanded(false);                   // 已收起——幂等 no-op

    EXPECT_EQ(panel.HitTest(150, 250), nullptr);   // 面板自身区域不可命中
}

// 12. 内容跟随几何（GPT 建议）：panel 几何 → content pos (0,0) size 同步；SetSize 后跟随
//（几何断言在展开态查——收起态容器动画轴为 0，2026-08-30 v1.2）
void TestContentFollowsGeometry()
{
    CollapsiblePanel panel;
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    panel.SetExpanded(true);

    Widget* content = panel.GetContent();
    EXPECT_EQ(content->GetX(), 0);
    EXPECT_EQ(content->GetY(), 0);
    EXPECT_EQ(content->GetWidth(), 300);
    EXPECT_EQ(content->GetHeight(), 400);

    panel.SetSize(500, 600);
    EXPECT_EQ(content->GetX(), 0);
    EXPECT_EQ(content->GetY(), 0);
    EXPECT_EQ(content->GetWidth(), 500);
    EXPECT_EQ(content->GetHeight(), 600);
}

// 13. 多次折叠记忆语义（GPT 建议）：折叠→展开→折叠→展开，基准保持「最近一次进入折叠前」
void TestRepeatedCollapseMemory()
{
    CollapsiblePanel panel;
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    panel.SetExpanded(false);                   // 折叠：记 A
    panel.SetExpanded(true);                    // 回 A
    panel.SetExpanded(false);                   // 再折叠：记 A（几何未变）
    panel.SetExpanded(true);                    // 回 A

    EXPECT_EQ(panel.GetX(), 100);
    EXPECT_EQ(panel.GetY(), 200);
    EXPECT_EQ(panel.GetWidth(), 300);
    EXPECT_EQ(panel.GetHeight(), 400);
}

// 14. 默认收起呈现 + 硬契约（phase9.6-panel-container-semantics v1.1 §3.3）：
// 收起态 SetSize = 定义展开基准；非动画轴保持给出值、动画轴呈现 0
void TestDefaultCollapsedPresentation()
{
    // Down：宽 = w（300，非动画轴保持）、高呈现 0（动画轴）
    CollapsiblePanel panel;
    panel.SetPosition(100, 200);
    panel.SetSize(300, 400);

    EXPECT_FALSE(panel.IsExpanded());
    EXPECT_EQ(panel.GetX(), 100);
    EXPECT_EQ(panel.GetY(), 200);
    EXPECT_EQ(panel.GetWidth(), 300);
    EXPECT_EQ(panel.GetHeight(), 0);
    EXPECT_FALSE(panel.GetContent()->IsVisible());

    // 展开恢复基准全尺寸 + 内容可见
    panel.SetExpanded(true);
    EXPECT_TRUE(panel.IsExpanded());
    EXPECT_EQ(panel.GetX(), 100);
    EXPECT_EQ(panel.GetY(), 200);
    EXPECT_EQ(panel.GetWidth(), 300);
    EXPECT_EQ(panel.GetHeight(), 400);
    EXPECT_TRUE(panel.GetContent()->IsVisible());

    // Right 对称断言：高 = h（400，非动画轴保持）、宽呈现 0（动画轴）
    CollapsiblePanel p2;
    p2.SetExpandDirection(ExpandDirection::Right);
    p2.SetPosition(50, 60);
    p2.SetSize(300, 400);

    EXPECT_FALSE(p2.IsExpanded());
    EXPECT_EQ(p2.GetHeight(), 400);
    EXPECT_EQ(p2.GetWidth(), 0);
    EXPECT_EQ(p2.GetX(), 50);                   // left 锚定，x 恒定
}

} // anonymous namespace

// ══════════════════════════════════════════════════════════════════════
// Phase 30 批二：T30-7 —— CollapsiblePanel 收起可见性**回归钉住**（C30 现状锚）
// ══════════════════════════════════════════════════════════════════════
// ★ 本用例**不改码**——框架侧 SetContentVisible 自 81037ed（2026-09-04）即四路径同步
//   SetVisible（详设 K4 勘误）。若本用例红 = **现状回归**，非新功能缺陷。
// ★ 命中不命中断言已由 TestDownCollapse 覆盖（HitTest 入口门控）——此处不重复注册。

namespace{

/// @brief 绘制探针：收集 Paint 产生的 DrawText 文本（RecordingBackend 直用）
std::vector<std::string> PaintTexts(Widget& widget){
	RecordingBackend backend;
	CommandBuffer commands;
	PaintContext ctx(commands, backend);
	widget.Paint(ctx, 0, 0);
	std::vector<std::string> out;
	for (const auto& cmd : commands){
		if (const auto* t = std::get_if<DrawTextCommand>(&cmd)){
			out.push_back(t->text);
		}
	}
	return out;
}

} // anonymous namespace

void Test30CollapseVisibilityPin(){
	CollapsiblePanel panel;
	panel.SetPosition(100, 200);
	panel.SetSize(300, 400);

	// 内容 = 一个带文本、有尺寸的 Label（经 GetContent() 注入——面板契约）
	auto label = std::make_unique<Label>(std::string("hidden content"));
	Label* labelPtr = label.get();
	labelPtr->SetSize(120, 20);   // ★ 必须有尺寸：0×0 的 Widget 会被 Paint 的可见性门控跳过
	panel.GetContent()->AddChild(std::move(label));
	panel.SetExpanded(false);   // 无窗口 ⇒ 瞬时折叠路径（SetContentVisible(false)）

	// ① 收起 ⇒ 内容 invisible + **内容子树 Paint 零文本**（Widget::Paint 入口门控——整棵子树跳过）
	//   ★ 直接 Paint 内容子树而非整面板：收起态面板轴向为 0 ⇒ 整面板本就被零面积门控跳过，
	//   直接钉「内容子树因 SetVisible 被跳过」这一语义（面板背景 DrawRect 不影响 DrawText 断言）
	EXPECT_FALSE(panel.GetContent()->IsVisible());
	EXPECT_TRUE(PaintTexts(*panel.GetContent()).empty());
	EXPECT_TRUE(PaintTexts(panel).empty());

	// ② 展开 ⇒ 恢复（内容可见 + 文本出现）
	panel.SetExpanded(true);
	EXPECT_TRUE(panel.GetContent()->IsVisible());
	const std::vector<std::string> expanded = PaintTexts(*panel.GetContent());
	EXPECT_EQ(expanded.size(), static_cast<std::size_t>(1));
	if (expanded.size() == 1) { EXPECT_EQ(expanded[0], std::string("hidden content")); }

	// ③ 双 Toggle 幂等：两轮收起⇄展开后状态与首轮一致（无累积效应）
	panel.Toggle();   // 收起
	panel.Toggle();   // 展开
	panel.Toggle();   // 再收起
	EXPECT_FALSE(panel.GetContent()->IsVisible());
	EXPECT_TRUE(PaintTexts(*panel.GetContent()).empty());
	panel.Toggle();   // 再展开
	EXPECT_TRUE(panel.GetContent()->IsVisible());
	EXPECT_EQ(PaintTexts(*panel.GetContent()).size(), static_cast<std::size_t>(1));
}

// ══════════════════════════════════════════════════════════════════════
// 审计 M7（#67）：Up/Left 方向位置无界漂移
// ══════════════════════════════════════════════════════════════════════
// ★ 缺陷：`ApplyGeometry` 把「上一次自己写过位置」当锚点基准再叠加增量
//   （`cy + (h0 - s)` / `cx + (w0 - s)`）⇒ 对 Down/Right（位置与 s 无关）无害，
//   对 **Up/Left（位置随 s 变）逐帧累加 ⇒ 无界漂移**。
//   数值复现（审计原文）：Up 方向 s 由 0 增到 400 时 y 从 600 漂到 2000、底边从 600 漂到 2400。
// ★ 为何既有 14 条用例测不到：它们**全部走无窗口瞬时路径**，而瞬时路径只调
//   `ApplyGeometry` **一次** ⇒ `cy` 尚未被污染、y 恰好正确。**唯一致命的是多次调用**
//   （动画逐帧 / 有窗口路径）——那时才暴露。故本组必须**多次驱动**。
// ★ 驱动两条途径（都不依赖真实平台能力）：
//   ① **无窗口反复跃迁**：SetExpanded(true/false) 反复触发瞬时路径（每轮调一次 ApplyGeometry）；
//   ② **真窗口动画路径**：Application + Window + 手动 Tick（本文件此前 **0 条**有窗口用例）。

// ── M7-①：Up 方向反复展开/折叠 ⇒ 锚定底边恒定、位置不漂移 ────────────────
// 判据 = **不变量**：任何时刻 `y + h == 锚定底边`（恒 600）。漂移会让该等式失效。
void Test67UpNoDriftAcrossToggles()
{
	CollapsiblePanel panel;
	panel.SetExpandDirection(ExpandDirection::Up);
	panel.SetPosition(100, 200);
	panel.SetSize(300, 400);

	// 收起态：底边 = 200 + 400 = 600（y 变为 600、h=0）
	EXPECT_EQ(panel.GetY(), 600);
	EXPECT_EQ(panel.GetHeight(), 0);
	EXPECT_EQ(panel.GetY() + panel.GetHeight(), 600);

	// ★ 反复跃迁 8 轮——修复前每轮都把 y 再叠一次，y 会单调增大
	for (int round = 0; round < 8; ++round)
	{
		panel.SetExpanded(true);
		EXPECT_TRUE(panel.IsExpanded());
		EXPECT_EQ(panel.GetY(), 200);                       // 展开 ⇒ 回基准左上角
		EXPECT_EQ(panel.GetHeight(), 400);
		EXPECT_EQ(panel.GetY() + panel.GetHeight(), 600);   // ★ 底边恒定（不变量）

		panel.SetExpanded(false);
		EXPECT_FALSE(panel.IsExpanded());
		EXPECT_EQ(panel.GetY(), 600);                       // 收起 ⇒ y = 底边
		EXPECT_EQ(panel.GetHeight(), 0);
		EXPECT_EQ(panel.GetY() + panel.GetHeight(), 600);   // ★ 底边恒定（不变量）
	}
}

// ── M7-②：Left 方向同构（右边恒定——x + w == 锚定右边）──────────────────
void Test67LeftNoDriftAcrossToggles()
{
	CollapsiblePanel panel;
	panel.SetExpandDirection(ExpandDirection::Left);
	panel.SetPosition(100, 200);
	panel.SetSize(300, 400);

	// 收起态：右边 = 100 + 300 = 400（x 变为 400、w=0）
	EXPECT_EQ(panel.GetX(), 400);
	EXPECT_EQ(panel.GetWidth(), 0);
	EXPECT_EQ(panel.GetX() + panel.GetWidth(), 400);

	for (int round = 0; round < 8; ++round)
	{
		panel.SetExpanded(true);
		EXPECT_EQ(panel.GetX(), 100);
		EXPECT_EQ(panel.GetWidth(), 300);
		EXPECT_EQ(panel.GetX() + panel.GetWidth(), 400);    // ★ 右边恒定

		panel.SetExpanded(false);
		EXPECT_EQ(panel.GetX(), 400);
		EXPECT_EQ(panel.GetWidth(), 0);
		EXPECT_EQ(panel.GetX() + panel.GetWidth(), 400);    // ★ 右边恒定
	}
}

// ── M7-③：Down/Right 零回归（位置与 s 无关——修复前后逐位相同）──────────
// ★ 反向对照：修复不得动「本来就正确」的两个方向（审计原文：Down/Right 无害）。
void Test67DownRightZeroRegression()
{
	{
		CollapsiblePanel panel;
		panel.SetExpandDirection(ExpandDirection::Down);
		panel.SetPosition(100, 200);
		panel.SetSize(300, 400);

		EXPECT_EQ(panel.GetX(), 100);   // top 锚定 ⇒ 位置恒定不动
		EXPECT_EQ(panel.GetY(), 200);
		EXPECT_EQ(panel.GetHeight(), 0);

		for (int round = 0; round < 5; ++round)
		{
			panel.SetExpanded(true);
			EXPECT_EQ(panel.GetX(), 100);
			EXPECT_EQ(panel.GetY(), 200);
			EXPECT_EQ(panel.GetHeight(), 400);
			panel.SetExpanded(false);
			EXPECT_EQ(panel.GetX(), 100);
			EXPECT_EQ(panel.GetY(), 200);   // ★ 位置恒为 200（不漂移也不位移）
			EXPECT_EQ(panel.GetHeight(), 0);
		}
	}
	{
		CollapsiblePanel panel;
		panel.SetExpandDirection(ExpandDirection::Right);
		panel.SetPosition(100, 200);
		panel.SetSize(300, 400);

		for (int round = 0; round < 5; ++round)
		{
			panel.SetExpanded(true);
			EXPECT_EQ(panel.GetX(), 100);
			EXPECT_EQ(panel.GetWidth(), 300);
			panel.SetExpanded(false);
			EXPECT_EQ(panel.GetX(), 100);
			EXPECT_EQ(panel.GetY(), 200);
			EXPECT_EQ(panel.GetWidth(), 0);
		}
	}
}

// ── M7-④：真窗口动画路径（审计点名「当前 0 条」）─────────────────────────
// ★ 有 Window ⇒ SetExpanded 走 AnimationManager 动画，ApplyGeometry 被**逐帧多次**调用
//   ——正是漂移的唯一致命场景。手动 Tick 推进动画，逐帧验锚定边不变量。
void Test67WindowedAnimationKeepsAnchor()
{
	Application app;
	RenderServices services = CreateDefaultRenderServices();
	Window& window = app.Create("ECDI_M7_Anim", 400, 300, std::move(services));

	CollapsiblePanel* panel = new CollapsiblePanel();
	panel->SetExpandDirection(ExpandDirection::Up);
	panel->SetPosition(100, 200);
	panel->SetSize(300, 400);          // 收起态：y=600、h=0、底边=600
	window.GetRootWidget().AddChild(std::unique_ptr<CollapsiblePanel>(panel));

	EXPECT_EQ(panel->GetY() + panel->GetHeight(), 600);

	// 启动展开动画（有窗口 ⇒ 走动画而非瞬时路径）
	panel->SetExpanded(true);

	// 逐帧推进：每帧都验「底边恒定」不变量（漂移会在任一中途帧暴露）
	AnimationManager& anim = window.GetAnimationManager();
	for (int frame = 0; frame < 10; ++frame)
	{
		anim.Tick(std::chrono::milliseconds(30));   // 10 × 30ms = 300ms > 200ms 时长 ⇒ 走完
		EXPECT_EQ(panel->GetY() + panel->GetHeight(), 600);   // ★ 每一帧底边都不变
		EXPECT_TRUE(panel->GetY() >= 200);                    // 不越过基准上边
		EXPECT_TRUE(panel->GetY() <= 600);                    // 不越过收起位
	}

	// 终态 = 基准几何
	EXPECT_TRUE(panel->IsExpanded());
	EXPECT_EQ(panel->GetX(), 100);
	EXPECT_EQ(panel->GetY(), 200);
	EXPECT_EQ(panel->GetHeight(), 400);

	// 折叠动画同理（反向）——逐帧底边不变
	panel->SetExpanded(false);
	for (int frame = 0; frame < 10; ++frame)
	{
		anim.Tick(std::chrono::milliseconds(30));
		EXPECT_EQ(panel->GetY() + panel->GetHeight(), 600);
	}

	EXPECT_FALSE(panel->IsExpanded());
	EXPECT_EQ(panel->GetY(), 600);
	EXPECT_EQ(panel->GetHeight(), 0);

	window.Release();
}

// ── #80-1：fillCrossAxis 收起态不抹零展开基准（Vertical + Horizontal）──
void Test80FillCrossAxisDoesNotWipeBasis()
{
	// ① VerticalLayout(fillCrossAxis=true) + Down
	{
		Widget root;
		root.SetSize(300, 400);
		root.SetLayout(std::make_unique<VerticalLayout>(0, true));

		auto panelOwned = std::make_unique<CollapsiblePanel>();
		CollapsiblePanel* panel = panelOwned.get();
		panel->SetSize(100, 120);   // 收起态基准高 120
		root.AddChild(std::move(panelOwned));

		auto footerOwned = std::make_unique<Widget>();
		Widget* footer = footerOwned.get();
		footer->SetSize(100, 30);
		root.AddChild(std::move(footerOwned));

		root.Arrange();
		EXPECT_EQ(panel->GetWidth(), 300);   // 跨轴已填满
		EXPECT_EQ(panel->GetHeight(), 0);    // 动画轴保持 0
		EXPECT_EQ(footer->GetY(), 0);

		// 展开后动画轴基准高必须保留 120（修前被 VerticalLayout::Arrange 的 SetSize(300, 0) 抹成 0）
		panel->SetExpanded(true);
		EXPECT_EQ(panel->GetHeight(), 120);
		EXPECT_EQ(panel->GetWidth(), 300);
		EXPECT_TRUE(root.NeedsLayout());

		root.Arrange();
		EXPECT_EQ(footer->GetY(), 120);
	}

	// ② HorizontalLayout(fillCrossAxis=true) + Right
	{
		Widget root;
		root.SetSize(400, 260);
		root.SetLayout(std::make_unique<HorizontalLayout>(0, true));

		auto panelOwned = std::make_unique<CollapsiblePanel>();
		CollapsiblePanel* panel = panelOwned.get();
		panel->SetExpandDirection(ExpandDirection::Right);
		panel->SetSize(140, 80);   // 收起态基准宽 140
		root.AddChild(std::move(panelOwned));

		root.Arrange();
		EXPECT_EQ(panel->GetWidth(), 0);
		EXPECT_EQ(panel->GetHeight(), 260);

		panel->SetExpanded(true);
		EXPECT_EQ(panel->GetWidth(), 140);
		EXPECT_EQ(panel->GetHeight(), 260);
	}
}

// ── #80-2：真窗口动画期间逐帧置脏父布局、0 帧滞后重排且中途 Toggle 不污染基准 ──
void Test80AnimationDrivesParentLayoutZeroLag()
{
	ECDI::Test::WindowProbe probe("ECDI_P80_AnimLayout");
	probe.hwnd = ::FindWindowW(nullptr, L"ECDI_P80_AnimLayout");
	EXPECT_TRUE(probe.hwnd != nullptr);
	if (probe.hwnd == nullptr) return;
	probe.ShowAndSettle();

	Widget& root = probe.window->GetRootWidget();
	const int rootW = root.GetWidth();
	root.SetLayout(std::make_unique<VerticalLayout>(0, true));

	auto headerOwned = std::make_unique<Widget>();
	headerOwned->SetSize(100, 40);
	root.AddChild(std::move(headerOwned));

	auto panelOwned = std::make_unique<CollapsiblePanel>();
	CollapsiblePanel* panel = panelOwned.get();
	panel->SetSize(100, 120);
	root.AddChild(std::move(panelOwned));

	auto footerOwned = std::make_unique<Widget>();
	Widget* footer = footerOwned.get();
	footer->SetSize(100, 30);
	root.AddChild(std::move(footerOwned));

	probe.PumpOneFrame();
	EXPECT_EQ(panel->GetWidth(), rootW);
	EXPECT_EQ(panel->GetHeight(), 0);
	EXPECT_EQ(footer->GetY(), 40);
	EXPECT_FALSE(root.NeedsLayout());

	// 启动展开动画（0 -> 120）
	panel->SetExpanded(true);
	AnimationManager& anim = probe.window->GetAnimationManager();
	anim.Tick(std::chrono::milliseconds(60));
	EXPECT_TRUE(panel->GetHeight() > 0 && panel->GetHeight() < 120);
	EXPECT_TRUE(root.NeedsLayout());

	// 帧首结算同步重排：同帧 footer 紧跟 panel 下移，0 帧滞后
	probe.PumpOneFrame();
	EXPECT_FALSE(root.NeedsLayout());
	EXPECT_EQ(panel->GetWidth(), rootW);
	EXPECT_EQ(footer->GetY(), 40 + panel->GetHeight());

	// 动画中途反向 Toggle 折叠 → 不得把中间高度记成展开基准
	panel->Toggle();
	anim.Tick(std::chrono::milliseconds(250));
	probe.PumpOneFrame();
	EXPECT_FALSE(panel->IsExpanded());
	EXPECT_EQ(panel->GetHeight(), 0);
	EXPECT_EQ(footer->GetY(), 40);

	// 再次展开走完：必须恢复完整基准高度 120（非中途高度）
	panel->Toggle();
	anim.Tick(std::chrono::milliseconds(250));
	probe.PumpOneFrame();
	EXPECT_TRUE(panel->IsExpanded());
	EXPECT_EQ(panel->GetHeight(), 120);
	EXPECT_EQ(panel->GetWidth(), rootW);
	EXPECT_EQ(footer->GetY(), 160);
	EXPECT_FALSE(root.NeedsLayout());
}

// ── Phase 53（REQ-26-B/C/D）：可配时长/曲线/弹簧、逐帧回调、多行裁剪揭示与淡入淡出 ──

void Test53ConfigurableDurationCurveAndSpring()
{
	Application app;
	RenderServices services = CreateDefaultRenderServices();
	Window& window = app.Create("ECDI_P53_Config", 400, 300, std::move(services));

	auto panelOwned = std::make_unique<CollapsiblePanel>();
	CollapsiblePanel* panel = panelOwned.get();
	panel->SetSize(200, 100);
	panel->SetAnimationDuration(std::chrono::milliseconds(400));
	panel->SetEasing(EasingCurve::FluentDecelerate());
	window.GetRootWidget().AddChild(std::move(panelOwned));

	panel->SetExpanded(true);
	AnimationManager& anim = window.GetAnimationManager();
	anim.Tick(std::chrono::milliseconds(200));
	EXPECT_TRUE(panel->IsAnimating());
	EXPECT_TRUE(panel->GetHeight() > 60 && panel->GetHeight() < 100);

	anim.Tick(std::chrono::milliseconds(250));
	EXPECT_FALSE(panel->IsAnimating());
	EXPECT_EQ(panel->GetHeight(), 100);

	panel->SetSpringSpec(SpringSpec::Snappy());
	panel->SetExpanded(false);
	EXPECT_TRUE(panel->IsAnimating());
	for (int i = 0; i < 120 && panel->IsAnimating(); ++i)
	{
		anim.Tick(std::chrono::milliseconds(16));
	}
	EXPECT_FALSE(panel->IsAnimating());
	EXPECT_EQ(panel->GetHeight(), 0);

	window.Release();
}

void Test53OnFrameAndFinishedCallbacks()
{
	Application app;
	RenderServices services = CreateDefaultRenderServices();
	Window& window = app.Create("ECDI_P53_Callbacks", 400, 300, std::move(services));

	auto panelOwned = std::make_unique<CollapsiblePanel>();
	CollapsiblePanel* panel = panelOwned.get();
	panel->SetSize(200, 120);
	panel->SetAnimationDuration(std::chrono::milliseconds(160));
	window.GetRootWidget().AddChild(std::move(panelOwned));

	int frameCount = 0;
	bool finishedSeen = false;
	bool finishedExpanded = false;
	panel->SetOnFrame([&](float){ ++frameCount; });
	panel->SetOnAnimationFinished([&](bool expanded){
		finishedSeen = true;
		finishedExpanded = expanded;
	});

	panel->SetExpanded(true);
	AnimationManager& anim = window.GetAnimationManager();
	for (int i = 0; i < 10; ++i)
	{
		anim.Tick(std::chrono::milliseconds(16));
	}

	EXPECT_EQ(frameCount, 10);
	EXPECT_TRUE(finishedSeen);
	EXPECT_TRUE(finishedExpanded);

	window.Release();
}

void Test53ClipRevealMultiRowAndHitTestClip()
{
	Application app;
	RenderServices services = CreateDefaultRenderServices();
	Window& window = app.Create("ECDI_P53_ClipReveal", 400, 300, std::move(services));

	auto panelOwned = std::make_unique<CollapsiblePanel>();
	CollapsiblePanel* panel = panelOwned.get();
	panel->SetClipRevealContent(true);
	panel->SetSize(200, 10);
	panel->GetContent()->SetLayout(std::make_unique<VerticalLayout>(4, true, 0));

	Widget* row1 = nullptr;
	Widget* row2 = nullptr;
	{
		auto r1 = std::make_unique<Widget>();
		r1->SetSize(200, 30);
		row1 = r1.get();
		panel->GetContent()->AddChild(std::move(r1));

		auto r2 = std::make_unique<Widget>();
		r2->SetSize(200, 30);
		row2 = r2.get();
		panel->GetContent()->AddChild(std::move(r2));
	}
	panel->SyncExpandedSizeFromContent();
	EXPECT_EQ(static_cast<int>(panel->GetExpandedExtent()), 64);

	window.GetRootWidget().AddChild(std::move(panelOwned));
	panel->SetExpanded(true);
	window.GetAnimationManager().Tick(std::chrono::milliseconds(40));

	// 内容容器保持完整展开高 64（不压扁子行），但面板裁剪使得越界行不可命中
	EXPECT_EQ(panel->GetContent()->GetHeight(), 64);
	EXPECT_TRUE(panel->GetHeight() > 0 && panel->GetHeight() < 64);
	EXPECT_EQ(panel->HitTest(10, 50), nullptr);
	(void)row1;
	(void)row2;

	window.Release();
}

void Test53FadeContentAndReducedMotion()
{
	Application app;
	RenderServices services = CreateDefaultRenderServices();
	Window& window = app.Create("ECDI_P53_Fade", 400, 300, std::move(services));
	window.GetAnimationManager().SetReducedMotion(true);

	auto panelOwned = std::make_unique<CollapsiblePanel>();
	CollapsiblePanel* panel = panelOwned.get();
	panel->SetSize(200, 100);
	panel->SetFadeContent(true);
	window.GetRootWidget().AddChild(std::move(panelOwned));

	panel->SetExpanded(true);
	EXPECT_FALSE(panel->IsAnimating());
	EXPECT_EQ(panel->GetHeight(), 100);
	EXPECT_NEAR(panel->GetContent()->GetOpacity(), 1.0f, 1e-4);

	panel->SetExpanded(false);
	EXPECT_FALSE(panel->IsAnimating());
	EXPECT_EQ(panel->GetHeight(), 0);
	EXPECT_NEAR(panel->GetContent()->GetOpacity(), 0.0f, 1e-4);

	window.Release();
}

void ECDI::Test::RegisterCollapsiblePanelTests()
{
    GetTestRegistry().Add("CollapsiblePanel.CollapseVisibilityPin", &Test30CollapseVisibilityPin);   // T30-7（Phase 30 批二）
    // ── 审计 M7（#67）：Up/Left 位置无界漂移 ──
    GetTestRegistry().Add("CollapsiblePanel.UpNoDriftAcrossToggles",   &Test67UpNoDriftAcrossToggles);
    GetTestRegistry().Add("CollapsiblePanel.LeftNoDriftAcrossToggles", &Test67LeftNoDriftAcrossToggles);
    GetTestRegistry().Add("CollapsiblePanel.DownRightZeroRegression",  &Test67DownRightZeroRegression);
    GetTestRegistry().Add("CollapsiblePanel.WindowedAnimationKeepsAnchor", &Test67WindowedAnimationKeepsAnchor);
    GetTestRegistry().Add("CollapsiblePanel.FillCrossAxisDoesNotWipeBasis",    &Test80FillCrossAxisDoesNotWipeBasis);
    GetTestRegistry().Add("CollapsiblePanel.AnimationDrivesParentLayoutZeroLag", &Test80AnimationDrivesParentLayoutZeroLag);
    GetTestRegistry().Add("CollapsiblePanel.DefaultCollapsed",     &TestDefaultCollapsed);
    GetTestRegistry().Add("CollapsiblePanel.DownCollapse",          &TestDownCollapse);
    GetTestRegistry().Add("CollapsiblePanel.UpCollapse",            &TestUpCollapse);
    GetTestRegistry().Add("CollapsiblePanel.RightCollapse",         &TestRightCollapse);
    GetTestRegistry().Add("CollapsiblePanel.LeftCollapse",          &TestLeftCollapse);
    GetTestRegistry().Add("CollapsiblePanel.ExpandRestoresRect",    &TestExpandRestoresRect);
    GetTestRegistry().Add("CollapsiblePanel.ExpandAfterResize",     &TestExpandAfterResize);
    GetTestRegistry().Add("CollapsiblePanel.Idempotent",            &TestIdempotent);
    GetTestRegistry().Add("CollapsiblePanel.ToggleFlipsState",      &TestToggleFlipsState);
    GetTestRegistry().Add("CollapsiblePanel.ContentContainer",      &TestContentContainer);
    GetTestRegistry().Add("CollapsiblePanel.CollapseHitTestPanelSelf", &TestCollapseHitTestPanelSelf);
    GetTestRegistry().Add("CollapsiblePanel.ContentFollowsGeometry",   &TestContentFollowsGeometry);
    GetTestRegistry().Add("CollapsiblePanel.RepeatedCollapseMemory",   &TestRepeatedCollapseMemory);
    GetTestRegistry().Add("CollapsiblePanel.DefaultCollapsedPresentation", &TestDefaultCollapsedPresentation);
    GetTestRegistry().Add("CollapsiblePanel.ConfigurableDurationCurveAndSpring", &Test53ConfigurableDurationCurveAndSpring);
    GetTestRegistry().Add("CollapsiblePanel.OnFrameAndFinishedCallbacks", &Test53OnFrameAndFinishedCallbacks);
    GetTestRegistry().Add("CollapsiblePanel.ClipRevealMultiRowAndHitTestClip", &Test53ClipRevealMultiRowAndHitTestClip);
    GetTestRegistry().Add("CollapsiblePanel.FadeContentAndReducedMotion", &Test53FadeContentAndReducedMotion);
}
