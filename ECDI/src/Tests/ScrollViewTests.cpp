#include "RunAllTests.h"
#include "TestFramework.h"

#include "ECDI/Animation/AnimationManager.h"
#include "ECDI/Application/Application.h"
#include "ECDI/Core/Color.h"
#include "ECDI/Core/Point.h"
#include "ECDI/Core/Size.h"
#include "ECDI/EventSystem/Input/Mouse/MouseButton.h"
#include "ECDI/EventSystem/Input/Mouse/MouseButtonDownEvent.h"
#include "ECDI/EventSystem/Input/Mouse/MouseButtonUpEvent.h"
#include "ECDI/EventSystem/Input/Mouse/MouseMoveEvent.h"
#include "ECDI/EventSystem/Input/Mouse/MouseWheelEvent.h"
#include "ECDI/Render/BackendFactory.h"
#include "ECDI/Render/PaintContext.h"
#include "ECDI/Render/RenderCommand.h"
#include "ECDI/Theme/DefaultTheme.h"
#include "ECDI/Widget/Button.h"
#include "ECDI/Widget/Panel.h"
#include "ECDI/Widget/ScrollBar.h"
#include "ECDI/Widget/ScrollView.h"
#include "ECDI/Widget/Widget.h"
#include "ECDI/Window/Window.h"
#include "Render/RecordingBackend.h"

#include <chrono>
#include <memory>
#include <utility>
#include <variant>
#include <vector>

namespace ECDI{

namespace{

constexpr float kEps = 0.001f;

/// 行背景色（唯一色值——命令流里按色检索，避开索引脆弱性）
constexpr Color kRowColor() noexcept{ return Color::FromRGBA8(7, 8, 9, 255); }

// ── 测试替身 ─────────────────────────────────────────────────

/// @brief 暴露 `ScrollView` 的 protected 成员 + `OnPaint` 观测点
/// @details `ScrollView` 把 `OnMouseWheel` 声明在 protected（事件回调不供外部直调），
/// 测试经 `using` 暴露——同 `TestableTextBox` 的既有手法。
/// （`SetSize` 已在详设 §2.5 v1.2 修正为 `public`，无需再暴露。）
class TestableScrollView final: public ScrollView{

public:

	using ScrollView::OnMouseWheel;    ///< 滚轮（protected override）

	/// @brief 记录自身 `OnPaint` 收到的最终坐标（验「自身坐标不叠自身偏移」——C2）
	void OnPaint(PaintContext&, int x, int y) override{
		lastPaintX = x;
		lastPaintY = y;
		++paintCount;
	}

	int lastPaintX = -1;
	int lastPaintY = -1;
	int paintCount = 0;

};

/// @brief 暴露 `ScrollBar` 的输入三件套 + 样式只读（私有几何仍走命令流观测）
class TestableScrollBar final: public ScrollBar{

public:

	using ScrollBar::OnMouseButtonDown;
	using ScrollBar::OnMouseButtonUp;
	using ScrollBar::OnMouseMove;
	using ScrollBar::OnMouseLeave;
	using ScrollBar::OnPaint;

	using ScrollBar::ScrollBar;   ///< 继承朝向构造

	/// @brief 样式只读（protected 成员的中转——同 `TestableProgressBar::Style()` 先例）
	const ScrollBarStyle& Style() const noexcept{ return m_style; }

};

// ── 命令流检索辅助 ────────────────────────────────────────────

/// @brief 按色值查找首个 `DrawRectCommand`（找不到返回 nullptr）
const DrawRectCommand* FindRectByColor(const CommandBuffer& commands, const Color& color){
	for (const auto& command : commands){
		if (const auto* rect = std::get_if<DrawRectCommand>(&command)){
			if (rect->color == color){
				return rect;
			}
		}
	}
	return nullptr;
}

/// @brief 往内容节点加一行 Panel（**带背景**——供 Paint 坐标断言；返回非拥有指针）
/// @param parent 内容节点（`ScrollView::GetContentView()` 返回 `Widget&`）
/// @details ⚠️ `Panel::ContainsPoint()` **恒返回 false**（2026-08-30 定案：纯容器自身永不参与命中）
/// ⇒ **本函数的返回值永远不可能成为 `HitTest` 的目标**。命中类用例请用 `AddHitRow`。
Panel* AddPanelRow(Widget& parent, int width, int height, int x, int y){
	auto row = std::make_unique<Panel>();
	row->SetSize(width, height);
	row->SetPosition(x, y);
	// 圆角与边框**都清零**：行只发一条 DrawRect（背景），坐标断言才与几何逐位对应
	//（留边框会多画一圈描边环 + 背景四边内缩 ⇒ 断言偏移）
	row->SetStyle(PanelStyleOverride{ .background = kRowColor(), .cornerRadius = 0.0f, .borderWidth = 0.0f });
	Panel* raw = row.get();
	parent.AddChild(std::move(row));
	return raw;
}

/// @brief 往内容节点加一个**可命中**的叶子控件（裸 `Widget`——默认 `ContainsPoint` 为矩形判定）
/// @details 为什么不用 `Panel`：见 `AddPanelRow` 的说明。裸 `Widget` 不产生任何绘制命令，
/// 故同时适合需要"命令流只由被测控件产生"的用例。
/// @note 递归**不**受 `ContainsPoint` 门控（`Widget::HitTest` 先递归子节点）⇒ `Panel` 内的
/// 子控件依旧可命中（`ModelProbe` 行内 `CheckBox` 即依赖此点）；受影响的只是"`Panel` 自身当目标"。
Widget* AddHitRow(Widget& parent, int width, int height, int x, int y){
	auto row = std::make_unique<Widget>();
	row->SetSize(width, height);
	row->SetPosition(x, y);
	Widget* raw = row.get();
	parent.AddChild(std::move(row));
	return raw;
}

// ── T15-1 默认偏移与接缝默认值 ────────────────────────────────

void TestScrollViewDefaultOffsetIsZero(){
	ScrollView sv;

	EXPECT_EQ(sv.GetScrollOffsetX(), 0);
	EXPECT_EQ(sv.GetScrollOffsetY(), 0);
	EXPECT_EQ(sv.GetContentView().GetContentOffsetX(), 0);
	EXPECT_EQ(sv.GetContentView().GetContentOffsetY(), 0);
	EXPECT_EQ(sv.GetScrollStep(), ScrollView::kDefaultScrollStep);
	EXPECT_TRUE(sv.IsScrollBarVisible());
	EXPECT_TRUE(sv.ClipsChildren());
	EXPECT_FALSE(sv.ConsumesMouseInput());   // C12：空白区是容器（不阻断 HTCAPTION）
}

// ── T15-2 零回归锚：既有控件偏移恒 0 / 不裁剪命中 ──────────────

void TestWidgetDefaultOffsetAndClipFlag(){
	Widget widget;
	EXPECT_EQ(widget.GetContentOffsetX(), 0);
	EXPECT_EQ(widget.GetContentOffsetY(), 0);
	EXPECT_FALSE(widget.ClipsChildren());

	Panel panel;
	EXPECT_EQ(panel.GetContentOffsetX(), 0);
	EXPECT_EQ(panel.GetContentOffsetY(), 0);
	EXPECT_FALSE(panel.ClipsChildren());

	Button button;
	EXPECT_EQ(button.GetContentOffsetX(), 0);
	EXPECT_EQ(button.GetContentOffsetY(), 0);
	EXPECT_FALSE(button.ClipsChildren());
}

// ── T15-3 自身坐标与自身 clip 不受自身偏移影响（C2）────────────

void TestScrollViewOffsetDoesNotAffectOwnClip(){
	TestableScrollView sv;
	sv.SetSize(200, 100);
	sv.SetContentExtent(180, 400);
	sv.SetContentOffset(0, 120);
	EXPECT_EQ(sv.GetScrollOffsetY(), 120);   // 前置：偏移确实非 0

	RecordingBackend measurer;
	CommandBuffer commands;
	PaintContext ctx(commands, measurer);
	sv.Paint(ctx, 30, 40);

	// ① 自身 OnPaint 收到的是**视觉位置**（不含自身偏移）
	EXPECT_EQ(sv.paintCount, 1);
	EXPECT_EQ(sv.lastPaintX, 30);
	EXPECT_EQ(sv.lastPaintY, 40);

	// ② 首个命令 = 自身边界 clip：矩形 == 视口矩形（不叠偏移）
	EXPECT_TRUE(std::holds_alternative<PushClipCommand>(commands[0]));
	const auto& clip = std::get<PushClipCommand>(commands[0]);
	EXPECT_NEAR(clip.rect.x, 30.0f, kEps);
	EXPECT_NEAR(clip.rect.y, 40.0f, kEps);
	EXPECT_NEAR(clip.rect.width, 200.0f, kEps);
	EXPECT_NEAR(clip.rect.height, 100.0f, kEps);
}

// ── T15-4 内容子控件被偏移（Paint 减）；布局位置不变（C1/C3）────

void TestScrollViewContentIsOffset(){
	TestableScrollView sv;
	sv.SetSize(200, 100);
	Panel* row = AddPanelRow(sv.GetContentView(), 180, 20, 0, 40);
	sv.SetContentExtent(180, 400);
	sv.SetContentOffset(0, 30);

	RecordingBackend measurer;
	CommandBuffer commands;
	PaintContext ctx(commands, measurer);
	sv.Paint(ctx, 0, 0);

	// 行视觉 y = 0(视口) + 0(内容) + 40 − 30 = 10
	const DrawRectCommand* background = FindRectByColor(commands, kRowColor());
	EXPECT_TRUE(background != nullptr);
	if (background != nullptr){
		EXPECT_NEAR(background->rect.x, 0.0f, kEps);
		EXPECT_NEAR(background->rect.y, 10.0f, kEps);
	}

	// 布局位置**不随滚动变化**（C1）；内容节点转发权威偏移
	EXPECT_EQ(row->GetY(), 40);
	EXPECT_EQ(sv.GetContentView().GetContentOffsetY(), 30);
}

// ── T15-5 ★ 偏移层隔离回归锚（条不受内容偏移影响）─────────────

void TestScrollBarNotAffectedByContentOffset(){
	// 两套同构场景，唯一差别 = 内容偏移；条的三项观测必须逐位相同
	TestableScrollView base;
	base.SetSize(200, 100);
	AddPanelRow(base.GetContentView(), 180, 20, 0, 40);
	base.SetContentExtent(180, 400);

	TestableScrollView shifted;
	shifted.SetSize(200, 100);
	AddPanelRow(shifted.GetContentView(), 180, 20, 0, 40);
	shifted.SetContentExtent(180, 400);
	shifted.SetContentOffset(0, 30);
	EXPECT_EQ(shifted.GetScrollOffsetY(), 30);   // 前置：偏移确实非 0

	RecordingBackend measurer;
	CommandBuffer cbBase;
	CommandBuffer cbShifted;
	PaintContext ctxBase(cbBase, measurer);
	PaintContext ctxShifted(cbShifted, measurer);
	base.Paint(ctxBase, 0, 0);
	shifted.Paint(ctxShifted, 0, 0);

	// ① Paint：命令流尾部依次为 [PushClip(条), DrawRect(轨道), DrawRoundedRect(滑块), PopClip]
	//    （水平条在此场景不应出现；滑块位置随偏移是**其职责**，故不参与比较）
	EXPECT_EQ(cbBase.size(), cbShifted.size());
	const size_t n = cbBase.size();
	EXPECT_TRUE(n >= 5);

	const auto& clipBase    = std::get<PushClipCommand>(cbBase[n - 5]);
	const auto& clipShifted = std::get<PushClipCommand>(cbShifted[n - 5]);
	EXPECT_NEAR(clipBase.rect.x, 186.0f, kEps);   // 200 − 厚度 12 − 内缩 2（v1.6）
	EXPECT_NEAR(clipBase.rect.y, 2.0f, kEps);     // 上内缩 2（v1.6）
	EXPECT_NEAR(clipBase.rect.width, 12.0f, kEps);
	EXPECT_NEAR(clipBase.rect.height, 96.0f, kEps);   // 100 − 上下各 2（v1.6）
	EXPECT_EQ(clipShifted.rect.x, clipBase.rect.x);
	EXPECT_EQ(clipShifted.rect.y, clipBase.rect.y);
	EXPECT_EQ(clipShifted.rect.width, clipBase.rect.width);
	EXPECT_EQ(clipShifted.rect.height, clipBase.rect.height);

	const auto& trackBase    = std::get<DrawRectCommand>(cbBase[n - 4]);
	const auto& trackShifted = std::get<DrawRectCommand>(cbShifted[n - 4]);
	EXPECT_EQ(trackShifted.rect.x, trackBase.rect.x);
	EXPECT_EQ(trackShifted.rect.y, trackBase.rect.y);
	EXPECT_EQ(trackShifted.rect.width, trackBase.rect.width);
	EXPECT_EQ(trackShifted.rect.height, trackBase.rect.height);

	// ② HitTest：同一点命中的仍是**本场景自己的**条（条在偏移层之外）
	//    ⚠️ 必须逐场景取自己的条——两个场景是各自独立的控件树，指针不可跨场景比
	ScrollBar* vBarBase    = base.GetVerticalScrollBar();
	ScrollBar* vBarShifted = shifted.GetVerticalScrollBar();
	EXPECT_TRUE(base.HitTest(190, 50) == vBarBase);
	EXPECT_TRUE(shifted.HitTest(190, 50) == vBarShifted);

	// ③ GetAbsolutePosition：条自身视觉位置不含内容偏移
	const Point absBase    = vBarBase->GetAbsolutePosition();
	const Point absShifted = vBarShifted->GetAbsolutePosition();
	EXPECT_NEAR(absBase.x, 186.0f, kEps);   // v1.6：200 − 厚度 12 − 内缩 2
	EXPECT_NEAR(absBase.y, 2.0f, kEps);     // v1.6：上内缩 2
	EXPECT_NEAR(absShifted.x, absBase.x, kEps);
	EXPECT_NEAR(absShifted.y, absBase.y, kEps);
}

// ── T15-6 多层命中（视口 → 内容 → 行；HitTest 加回偏移）────────

void TestScrollViewHitTestWithOffset(){
	TestableScrollView sv;
	sv.SetPosition(0, 100);
	sv.SetSize(200, 200);
	Widget* row = AddHitRow(sv.GetContentView(), 180, 20, 0, 84);
	sv.SetContentExtent(180, 400);
	sv.SetContentOffset(0, 50);

	// 行视觉 y = 100(视口原点) + 0(内容) + 84 − 50 = 134
	// 视口局部点 (10, 34) → 内容局部 (10, 34+50=84) → 行局部 (10, 0) ⇒ 命中
	Widget* hit = sv.HitTest(10, 34);
	EXPECT_TRUE(hit == row);

	// 反例：同一行内、但视口局部 y=34 已越过行（行局部 y = 0 有效区 [0,20)）
	// 取 y=55 ⇒ 行局部 55+50−84 = 21 ⇒ 越界 ⇒ 命中内容节点而非行
	Widget* miss = sv.HitTest(10, 55);
	EXPECT_FALSE(miss == row);
	EXPECT_TRUE(miss == &sv.GetContentView());
}

// ── T15-7 ★ 裁剪命中（R3/D2）：容器外整棵子树不命中 ────────────

void TestScrollViewClipsChildrenRejectsOutside(){
	TestableScrollView sv;
	sv.SetSize(200, 200);
	Widget* row = AddHitRow(sv.GetContentView(), 180, 20, 0, 300);   // 内容 y=300：视口只有 0..200
	sv.SetContentExtent(180, 400);

	// ① 命中点在容器矩形之外 ⇒ **整棵子树**不命中（内容坐标系里正对行也无效）
	//    无门控时：内容局部 y=300 → 行局部 0 ⇒ 会误命中（K4 既有缺口）
	EXPECT_TRUE(sv.HitTest(10, 300) == nullptr);

	// ② 命中点在容器内、但落在子控件矩形之外 ⇒ 不命中该子（回落内容节点自身）
	Widget* inside = sv.HitTest(10, 150);
	EXPECT_FALSE(inside == row);
	EXPECT_TRUE(inside == &sv.GetContentView());

	// ③ 视口内的路径不受影响：offset 300 → clamp 200 ⇒ 行视觉 y = 100
	sv.SetContentOffset(0, 300);
	EXPECT_EQ(sv.GetScrollOffsetY(), 200);   // maxOffsetY = 400 − 200
	EXPECT_TRUE(sv.HitTest(10, 100) == row);
}

// ── T15-8 零回归：Panel 不裁剪命中（K4 既有语义保持）────────────

void TestPanelHitTestRegression(){
	Panel panel;
	panel.SetSize(100, 100);
	EXPECT_FALSE(panel.ClipsChildren());   // 门控关闭 ⇒ 旧语义（零回归）

	// 子用**可命中的叶子**（裸 Widget）：`Panel` 自身 `ContainsPoint` 恒 false、永不可命中
	// （见 `AddPanelRow` 说明）——若拿 Panel 当目标，本用例会因"目标类型选错"而失去判据
	Widget* child = nullptr;
	{
		auto inner = std::make_unique<Widget>();
		inner->SetSize(50, 50);
		inner->SetPosition(200, 200);   // 子越界（旧语义下仍可命中——本阶段**不通改**）
		child = inner.get();
		panel.AddChild(std::move(inner));
	}

	// ① 命中点落在 panel 矩形之外：(210,210) → 子局部 (10,10) ⇒ 旧语义命中越界子（K4 保持）
	EXPECT_TRUE(panel.HitTest(210, 210) == child);

	// ② Panel 自身永不参与命中（2026-08-30 定案：纯容器语义）——即便点在自身矩形内
	EXPECT_TRUE(panel.HitTest(10, 10) == nullptr);
}

// ── T15-9 滚轮步长与 clamp ───────────────────────────────────

void TestScrollViewWheelStepAndClamp(){
	TestableScrollView sv;
	sv.SetSize(200, 100);
	sv.SetContentExtent(180, 300);   // 视口高 100（无水平条）⇒ maxOffsetY = 200
	sv.SetScrollStep(28);
	EXPECT_EQ(sv.GetScrollStep(), 28);
	EXPECT_EQ(sv.GetMaxOffsetY(), 200);

	// delta > 0 = 远离用户 ⇒ 内容上移 ⇒ offset 减小（已在顶端 ⇒ 不动）
	sv.OnMouseWheel(MouseWheelEvent(nullptr, 0, 0, 120));
	EXPECT_EQ(sv.GetScrollOffsetY(), 0);

	// 一格（120）⇒ +28
	sv.OnMouseWheel(MouseWheelEvent(nullptr, 0, 0, -120));
	EXPECT_EQ(sv.GetScrollOffsetY(), 28);

	// 高精度滚轮：30 ⇒ 30/120×28 = 7（截断）
	sv.OnMouseWheel(MouseWheelEvent(nullptr, 0, 0, -30));
	EXPECT_EQ(sv.GetScrollOffsetY(), 35);

	// 两格（240）⇒ +56
	sv.OnMouseWheel(MouseWheelEvent(nullptr, 0, 0, -240));
	EXPECT_EQ(sv.GetScrollOffsetY(), 91);

	// 狂滚 ⇒ clamp 到 maxOffset
	sv.OnMouseWheel(MouseWheelEvent(nullptr, 0, 0, -12000));
	EXPECT_EQ(sv.GetScrollOffsetY(), 200);

	// 反向狂滚 ⇒ clamp 到 0
	sv.OnMouseWheel(MouseWheelEvent(nullptr, 0, 0, 12000));
	EXPECT_EQ(sv.GetScrollOffsetY(), 0);
}

// ── T15-10 内容变短 ⇒ offset 立即 clamp（顺序冻结链）──────────

void TestScrollViewContentShrinkClampsOffset(){
	TestableScrollView sv;
	sv.SetSize(200, 100);
	sv.SetContentExtent(180, 400);
	sv.SetContentOffset(0, 300);
	EXPECT_EQ(sv.GetMaxOffsetY(), 300);
	EXPECT_EQ(sv.GetScrollOffsetY(), 300);

	// 内容缩短 ⇒ ApplyLayout → ClampOffset 用**新** viewport 重算 ⇒ 立刻夹回
	sv.SetContentExtent(180, 150);
	EXPECT_EQ(sv.GetMaxOffsetY(), 50);
	EXPECT_EQ(sv.GetScrollOffsetY(), 50);

	// 缩到视口以内 ⇒ 归 0
	sv.SetContentExtent(180, 80);
	EXPECT_EQ(sv.GetMaxOffsetY(), 0);
	EXPECT_EQ(sv.GetScrollOffsetY(), 0);
}

// ── T15-11 extent = 二维包围盒（非 Σ）+ 负向钳 0 ───────────────

void TestScrollViewExtentIsBoundingBox(){
	TestableScrollView sv;
	sv.SetSize(200, 100);
	AddHitRow(sv.GetContentView(), 50, 20, 0, 0);
	AddHitRow(sv.GetContentView(), 50, 20, 0, 30);

	sv.UpdateContentExtent();
	EXPECT_NEAR(sv.GetContentExtent().width, 50.0f, kEps);
	EXPECT_NEAR(sv.GetContentExtent().height, 50.0f, kEps);   // max(y+h) = 30+20（非 Σ = 40）

	// 空内容 ⇒ 0
	TestableScrollView empty;
	empty.SetSize(200, 100);
	empty.UpdateContentExtent();
	EXPECT_NEAR(empty.GetContentExtent().width, 0.0f, kEps);
	EXPECT_NEAR(empty.GetContentExtent().height, 0.0f, kEps);

	// 负向内容钳 0（v1 不支持负向 extent——记账）
	TestableScrollView negative;
	negative.SetSize(200, 100);
	AddHitRow(negative.GetContentView(), 50, 20, -100, -100);
	negative.UpdateContentExtent();
	EXPECT_NEAR(negative.GetContentExtent().width, 0.0f, kEps);
	EXPECT_NEAR(negative.GetContentExtent().height, 0.0f, kEps);
}

// ── T15-12 滑块几何（比例映射 + 最小长度 + 退化保护）───────────

void TestScrollBarThumbGeometry(){
	RecordingBackend measurer;

	TestableScrollBar bar(ScrollBar::Orientation::Vertical);
	bar.SetSize(12, 100);
	bar.SetRange(400, 100);   // thumbLen = 100×100/400 = 25；maxOffset = 300
	EXPECT_EQ(bar.GetMaxOffset(), 300);
	EXPECT_EQ(bar.GetOffset(), 0);

	{
		CommandBuffer commands;
		PaintContext ctx(commands, measurer);
		bar.Paint(ctx, 0, 0);
		// [0] PushClip(自身) [1] DrawRect(轨道) [2] DrawRoundedRect(滑块) [3] PopClip
		EXPECT_EQ(commands.size(), size_t{ 4 });
		const auto& thumb = std::get<DrawRoundedRectCommand>(commands[2]);
		EXPECT_NEAR(thumb.rect.x, 0.0f, kEps);
		EXPECT_NEAR(thumb.rect.y, 0.0f, kEps);        // offset 0 ⇒ 顶端
		EXPECT_NEAR(thumb.rect.width, 12.0f, kEps);
		EXPECT_NEAR(thumb.rect.height, 25.0f, kEps);
	}

	// 中位：thumbStart = (100−25) × 150/300 = 37
	bar.SetOffset(150);
	{
		CommandBuffer commands;
		PaintContext ctx(commands, measurer);
		bar.Paint(ctx, 0, 0);
		const auto& thumb = std::get<DrawRoundedRectCommand>(commands[2]);
		EXPECT_NEAR(thumb.rect.y, 37.0f, kEps);
	}

	// 无可滚（content == viewport）⇒ 滑块占满
	bar.SetRange(100, 100);
	EXPECT_EQ(bar.GetMaxOffset(), 0);
	{
		CommandBuffer commands;
		PaintContext ctx(commands, measurer);
		bar.Paint(ctx, 0, 0);
		const auto& thumb = std::get<DrawRoundedRectCommand>(commands[2]);
		EXPECT_NEAR(thumb.rect.height, 100.0f, kEps);
	}

	// 无内容 ⇒ 占满
	bar.SetRange(0, 100);
	{
		CommandBuffer commands;
		PaintContext ctx(commands, measurer);
		bar.Paint(ctx, 0, 0);
		const auto& thumb = std::get<DrawRoundedRectCommand>(commands[2]);
		EXPECT_NEAR(thumb.rect.height, 100.0f, kEps);
	}

	// 比例极小 ⇒ 钳到最小可抓取长度（min(24, track) = 24）
	bar.SetSize(12, 1000);
	bar.SetRange(100000, 100);
	{
		CommandBuffer commands;
		PaintContext ctx(commands, measurer);
		bar.Paint(ctx, 0, 0);
		const auto& thumb = std::get<DrawRoundedRectCommand>(commands[2]);
		EXPECT_NEAR(thumb.rect.height, 24.0f, kEps);
	}
}

// ── T15-13 拖拽反推 + 除零保护 + 回调单向 ─────────────────────

void TestScrollBarDragInvertsOffset(){
	TestableScrollBar bar(ScrollBar::Orientation::Vertical);
	// ★ 关键：**非零绝对 Y**（40）。事件坐标 = 客户区绝对；垂直条取主轴 Y ⇒
	//   若控件绝对 y == 0，"客户区 y" 恰好等于"局部 y"，漏掉换算也测不出来（曾经的漏测盲区）。
	bar.SetPosition(188, 40);
	bar.SetSize(12, 100);
	bar.SetRange(400, 100);   // thumbLen 25、denom 75、maxOffset 300 ⇒ offset = 4 × thumbStart

	const Point abs = bar.GetAbsolutePosition();   // (188, 40)
	const int ax = static_cast<int>(abs.x);
	const int ay = static_cast<int>(abs.y);

	std::vector<int> notified;
	bar.SetOnOffsetChanged([&notified](int value){ notified.push_back(value); });

	// ① 按下滑块内（**局部** y=10 < 25）⇒ 进入拖拽，抓取偏移 = 10
	//    事件坐标 = 绝对(188,40) + 局部(6,10)
	bar.OnMouseButtonDown(MouseButtonDownEvent(nullptr, ax + 6, ay + 10, MouseButton::Left));
	EXPECT_EQ(notified.size(), size_t{ 0 });   // 命中滑块不通知（只改抓取状态）
	// （若控件误把事件坐标当局部用：局部 y 会算成 50 ⇒ 落到轨道 → 走翻页分支 ⇒ 下面全部失败）

	// 拖到局部 y=50 ⇒ 滑块起点 40 ⇒ offset = 40×300/75 = 160
	bar.OnMouseMove(MouseMoveEvent(nullptr, ax + 6, ay + 50));
	EXPECT_EQ(bar.GetOffset(), 160);
	EXPECT_EQ(notified.size(), size_t{ 1 });
	EXPECT_EQ(notified.back(), 160);

	// 拖到底 ⇒ clamp 到 maxOffset
	bar.OnMouseMove(MouseMoveEvent(nullptr, ax + 6, ay + 90));
	EXPECT_EQ(bar.GetOffset(), 300);

	bar.OnMouseButtonUp(MouseButtonUpEvent(nullptr, ax + 6, ay + 90, MouseButton::Left));

	// ② 松开后再移动：不再拖拽（仅 hover 视觉，不动偏移）
	bar.OnMouseMove(MouseMoveEvent(nullptr, ax + 6, ay + 10));
	EXPECT_EQ(bar.GetOffset(), 300);

	// ③ denom <= 0 除零保护：内容 == 视口 ⇒ 滑块占满、反推恒 0
	//    另取一处绝对位置，验证换算与具体坐标无关
	TestableScrollBar full(ScrollBar::Orientation::Vertical);
	full.SetPosition(40, 30);
	full.SetSize(12, 100);
	full.SetRange(100, 100);
	const Point absFull = full.GetAbsolutePosition();   // (40, 30)
	const int fx = static_cast<int>(absFull.x);
	const int fy = static_cast<int>(absFull.y);
	full.OnMouseButtonDown(MouseButtonDownEvent(nullptr, fx + 6, fy + 50, MouseButton::Left));
	full.OnMouseMove(MouseMoveEvent(nullptr, fx + 6, fy + 90));
	EXPECT_EQ(full.GetOffset(), 0);

	// ④ SetOffset（外部驱动）**不**触发回调（防容器↔条递归——C6/D11）
	const size_t before = notified.size();
	bar.SetOffset(40);
	EXPECT_EQ(notified.size(), before);
	EXPECT_EQ(bar.GetOffset(), 40);
}

// ── T15-14 主题注入 + 覆盖后 ApplyTheme 不覆盖（D7）────────────

void TestScrollBarThemeAndOverride(){
	TestableScrollBar bar(ScrollBar::Orientation::Vertical);
	const ScrollBarStyle defaults = GetDefaultTheme().GetScrollBarStyle();

	EXPECT_EQ(bar.Style().trackColor.value, defaults.trackColor.value);
	EXPECT_EQ(bar.Style().thumbColor.value, defaults.thumbColor.value);
	EXPECT_EQ(bar.Style().thumbHoverColor.value, defaults.thumbHoverColor.value);
	EXPECT_EQ(bar.Style().thumbPressedColor.value, defaults.thumbPressedColor.value);
	EXPECT_EQ(bar.Style().thickness.value, defaults.thickness.value);
	EXPECT_EQ(bar.GetThickness(), 12);   // 厚度参与 viewport 计算 ⇒ 必须可查（§3.3）

	const Color custom = Color::FromRGBA8(10, 20, 30);
	bar.SetStyle(ScrollBarStyleOverride{ .thumbColor = custom, .thickness = 20 });
	EXPECT_EQ(bar.Style().thumbColor.value, custom);
	EXPECT_EQ(bar.GetThickness(), 20);

	// D7：overridden 字段不被主题覆盖；未覆盖字段仍随主题
	bar.ApplyTheme(GetDefaultTheme());
	EXPECT_EQ(bar.Style().thumbColor.value, custom);
	EXPECT_EQ(bar.Style().thickness.value, 20);
	EXPECT_EQ(bar.Style().trackColor.value, defaults.trackColor.value);
	EXPECT_NEAR(bar.Style().trackColor.value.a, 0.0f, kEps);   // ★ v1.6：轨道默认**透明**（容器背景直接透出）
}

// ── v1.6：条四边内缩（不压外层容器的边框环与圆角）─────────────

/// @brief 条的**四边内缩**（v1.6）+ ★ 视口随之内收
/// @details 动机：`ScrollView` 常被带装饰的外层容器包住（ModelProbe 模型列表 = Panel：1px 环 + 8px 圆角）
/// ⇒ 条贴边 + 满高会压住那个环与圆角（与 scrollbar-placement-and-appearance v1.5 同一个症状）。
/// ★ 关键：内缩段必须**一起**从视口扣掉（`厚度 + 内缩`），否则内容最后一列 / 行永远压在条底下。
void TestScrollBarInsetAndViewport(){
	TestableScrollView sv;
	sv.SetSize(200, 100);
	sv.SetContentExtent(400, 400);   // 双轴都溢出 ⇒ 两条都出现

	ScrollBar* vBar = sv.GetVerticalScrollBar();
	ScrollBar* hBar = sv.GetHorizontalScrollBar();
	EXPECT_TRUE(vBar->IsVisible());
	EXPECT_TRUE(hBar->IsVisible());

	const int t = vBar->GetThickness();   // 12（样式默认）
	const int s = 2;                      // v1.6 内缩常量

	// ① 垂直条：右侧 / 上 / 下各内缩 s
	EXPECT_NEAR(vBar->GetAbsolutePosition().x, static_cast<float>(200 - t - s), kEps);
	EXPECT_NEAR(vBar->GetAbsolutePosition().y, static_cast<float>(s), kEps);
	EXPECT_EQ(vBar->GetWidth(), t);
	EXPECT_EQ(vBar->GetHeight(), 100 - s * 2);

	// ② 水平条：底部 / 左 / 右各内缩 s
	EXPECT_NEAR(hBar->GetAbsolutePosition().x, static_cast<float>(s), kEps);
	EXPECT_NEAR(hBar->GetAbsolutePosition().y, static_cast<float>(100 - t - s), kEps);
	EXPECT_EQ(hBar->GetWidth(), 200 - s * 2);
	EXPECT_EQ(hBar->GetHeight(), t);

	// ③ ★ 视口随内缩一起收：maxOffset = 内容 extent − 视口（视口 = 容器 − (厚度 + 内缩)）
	EXPECT_EQ(sv.GetMaxOffsetX(), 400 - (200 - t - s));
	EXPECT_EQ(sv.GetMaxOffsetY(), 400 - (100 - t - s));
}

// ── #84：滚动条双轴厚度（Phase 43）────────────────────────────
// 缺陷：框架原用**一个**厚度代表两条（横条的 thickness 被整体丢弃，R84-A）；
//       且视口高、`NeedsVerticalBar` 的扣除量误用竖条厚度（审计 M5 / R84-B）。
// 红线：同厚路径必须逐位等价（`TestScrollBarInsetAndViewport` 一行不改即为守门人）。

// ── T43-1 双轴厚度：异厚 12 / 4 三相 ─────────────────────────
// 守护站点：P1 = S3 / S4 / S5 / S6 · P3 = S1 · P4 = S2
// ★ 为什么需要 P3 / P4：`NeedsVerticalBar` 的 `return nV1 || (...)` 与
//   `NeedsHorizontalBar` 的 `return nH1 || (...)` 都是**短路**求值 ⇒ 双轴溢出相里
//   第二轮的厚度根本不参与判断，S1 / S2 改错也全绿。只有落在
//   `contentH ∈ (h0 − BarFootprint(tv), h0 − BarFootprint(th)]` 或对偶区间的相能暴露。
void TestScrollViewBarThicknessPerAxis(){
	TestableScrollView sv;

	// ★ 顺序固定：样式先于 SetSize（R84-C′：改厚度不触发重排，反序会假红）
	sv.GetHorizontalScrollBar()->SetStyle(ScrollBarStyleOverride{ .thickness = 4 });
	sv.SetSize(200, 100);

	ScrollBar* vBar = sv.GetVerticalScrollBar();
	ScrollBar* hBar = sv.GetHorizontalScrollBar();

	EXPECT_EQ(vBar->GetThickness(), 12);
	EXPECT_EQ(hBar->GetThickness(), 4);

	// P1：双轴溢出 400 × 400
	sv.SetContentExtent(400, 400);

	EXPECT_EQ(vBar->GetWidth(), 12);
	EXPECT_NEAR(vBar->GetAbsolutePosition().x, 186.0f, kEps);   // 200 − 12 − 2
	EXPECT_EQ(hBar->GetHeight(), 4);
	EXPECT_NEAR(hBar->GetAbsolutePosition().y, 94.0f, kEps);    // 100 − 4 − 2
	EXPECT_EQ(sv.GetMaxOffsetX(), 214);                          // 400 − (200 − 12 − 2)
	EXPECT_EQ(sv.GetMaxOffsetY(), 306);                          // 400 − (100 − 4 − 2)

	// P3：只有横条（contentH = 90）——S1 的唯一守护相
	sv.SetContentExtent(400, 90);

	EXPECT_FALSE(vBar->IsVisible());
	EXPECT_EQ(vBar->GetWidth(), 12);          // ★ 不可见 ≠ 尺寸 0（ApplyLayout 不判可见性）
	EXPECT_EQ(hBar->GetHeight(), 4);
	EXPECT_NEAR(hBar->GetAbsolutePosition().y, 94.0f, kEps);
	EXPECT_EQ(sv.GetMaxOffsetX(), 200);       // 200 − 0（竖条不占位）
	EXPECT_EQ(sv.GetMaxOffsetY(), 0);         // 90 < 94 ⇒ 钳 0

	// P4：只有竖条（contentW = 190）——S2 的唯一守护相
	sv.SetContentExtent(190, 400);

	EXPECT_TRUE(hBar->IsVisible());
	EXPECT_EQ(hBar->GetHeight(), 4);
	EXPECT_EQ(sv.GetMaxOffsetX(), 4);         // 190 − (200 − 12 − 2)
	EXPECT_EQ(sv.GetMaxOffsetY(), 306);       // 400 − (100 − 4 − 2)
}

// ── T43-2 反号 4 / 12（镜像）───────────────────────────────
// 守护站点：S5 / S6 —— 与 T43-1 的 P1 互为镜像，防「只改一处刚好绿」
void TestScrollViewBarThicknessAxisSwapped(){
	TestableScrollView sv;

	sv.GetVerticalScrollBar()->SetStyle(ScrollBarStyleOverride{ .thickness = 4 });
	sv.SetSize(200, 100);
	sv.SetContentExtent(400, 400);

	ScrollBar* vBar = sv.GetVerticalScrollBar();
	ScrollBar* hBar = sv.GetHorizontalScrollBar();

	EXPECT_EQ(vBar->GetWidth(), 4);
	EXPECT_NEAR(vBar->GetAbsolutePosition().x, 194.0f, kEps);   // 200 − 4 − 2
	EXPECT_EQ(hBar->GetHeight(), 12);
	EXPECT_NEAR(hBar->GetAbsolutePosition().y, 86.0f, kEps);    // 100 − 12 − 2
	EXPECT_EQ(sv.GetMaxOffsetX(), 206);                          // 400 − (200 − 4 − 2)
	EXPECT_EQ(sv.GetMaxOffsetY(), 314);                          // 400 − (100 − 12 − 2)
}

// ── T43-3 非默认同厚 8 / 8 ──────────────────────────────────
// 判据目的：抓「助手写死 12 / 写死常量」——默认同厚下写死也绿，故必须非默认
void TestScrollViewBarThicknessFromStyle(){
	TestableScrollView sv;

	sv.GetVerticalScrollBar()->SetStyle(ScrollBarStyleOverride{ .thickness = 8 });
	sv.GetHorizontalScrollBar()->SetStyle(ScrollBarStyleOverride{ .thickness = 8 });
	sv.SetSize(200, 100);
	sv.SetContentExtent(400, 400);

	ScrollBar* vBar = sv.GetVerticalScrollBar();
	ScrollBar* hBar = sv.GetHorizontalScrollBar();

	EXPECT_EQ(vBar->GetWidth(), 8);
	EXPECT_NEAR(vBar->GetAbsolutePosition().x, 190.0f, kEps);   // 200 − 8 − 2
	EXPECT_EQ(hBar->GetHeight(), 8);
	EXPECT_NEAR(hBar->GetAbsolutePosition().y, 90.0f, kEps);    // 100 − 8 − 2
	EXPECT_EQ(sv.GetMaxOffsetX(), 210);                          // 400 − (200 − 8 − 2)
	EXPECT_EQ(sv.GetMaxOffsetY(), 310);                          // 400 − (100 − 8 − 2)
}

// ── T43-4 旧行为护栏（入库负对照）───────────────────────────
// 判据目的：把「两轴共用同一个厚度」这一**旧行为**变成一条会红的断言——
//          旧实现下 vBar 宽 == hBar 高（都取竖条厚度），本用例必红。
//          ★ 与 T43-1 的 P1 断言不重复：P1 判「值对不对」，本条判「两轴是否被分开」。
void TestScrollViewBarThicknessAxesAreIndependent(){
	TestableScrollView sv;

	sv.GetHorizontalScrollBar()->SetStyle(ScrollBarStyleOverride{ .thickness = 4 });
	sv.SetSize(200, 100);
	sv.SetContentExtent(400, 400);

	const int vWidth  = sv.GetVerticalScrollBar()->GetWidth();
	const int hHeight = sv.GetHorizontalScrollBar()->GetHeight();

	EXPECT_EQ(vWidth, 12);
	EXPECT_EQ(hHeight, 4);
	EXPECT_TRUE(vWidth != hHeight);   // ★ 旧行为（单轴厚度）下两者恒相等 ⇒ 必红
}

// ── 滑块颜色/透明度过渡 ──────────────────────────────────────

void TestScrollBarThumbColorAndOpacityTransition(){
	Application app;
	Window& window = app.Create("ECDI_ScrollBarAnim_Test", 400, 300, CreateDefaultRenderServices());

	auto barPtr = std::make_unique<TestableScrollBar>(ScrollBar::Orientation::Vertical);
	TestableScrollBar* bar = barPtr.get();
	bar->SetSize(12, 200);
	bar->SetRange(400, 200);

	const Color normal  = Color::FromRGBA8(100, 110, 120, 100);
	const Color hover   = Color::FromRGBA8(180, 190, 200, 200);
	const Color pressed = Color::FromRGBA8(220, 230, 240, 255);
	bar->SetStyle(ScrollBarStyleOverride{
		.thumbColor        = normal,
		.thumbHoverColor   = hover,
		.thumbPressedColor = pressed,
	});
	window.GetRootWidget().AddChild(std::move(barPtr));

	auto paintThumbColor = [bar]() -> Color{
		RecordingBackend measurer;
		CommandBuffer commands;
		PaintContext ctx(commands, measurer);
		bar->OnPaint(ctx, 0, 0);
		for (const auto& cmd : commands){
			if (const auto* rr = std::get_if<DrawRoundedRectCommand>(&cmd)){
				return rr->color;
			}
		}
		return Color{};
	};

	EXPECT_EQ(paintThumbColor(), normal);

	// 1) Hover 进入滑块 → 启动颜色与透明度过渡
	bar->OnMouseMove(MouseMoveEvent(nullptr, 6, 10));
	AnimationManager& anim = window.GetAnimationManager();
	EXPECT_TRUE(anim.HasActive());

	anim.Tick(std::chrono::milliseconds(75));
	const Color midHover = paintThumbColor();
	EXPECT_TRUE(midHover.r > normal.r && midHover.r < hover.r);
	EXPECT_TRUE(midHover.a > normal.a && midHover.a < hover.a);

	anim.Tick(std::chrono::milliseconds(100));
	EXPECT_FALSE(anim.HasActive());
	EXPECT_EQ(paintThumbColor(), hover);

	// 2) 按下进入拖拽 → 平滑过渡到 pressed
	bar->OnMouseButtonDown(MouseButtonDownEvent(nullptr, 6, 10, MouseButton::Left));
	EXPECT_TRUE(anim.HasActive());
	anim.Tick(std::chrono::milliseconds(200));
	EXPECT_EQ(paintThumbColor(), pressed);

	// 3) 松开鼠标并离开 → 回到 normal
	bar->OnMouseButtonUp(MouseButtonUpEvent(nullptr, 6, 10, MouseButton::Left));
	bar->OnMouseLeave();
	anim.Tick(std::chrono::milliseconds(200));
	const Color endNormal = paintThumbColor();
	EXPECT_NEAR(endNormal.r, normal.r, kEps);
	EXPECT_NEAR(endNormal.g, normal.g, kEps);
	EXPECT_NEAR(endNormal.b, normal.b, kEps);
	EXPECT_NEAR(endNormal.a, normal.a, kEps);

	window.Release();
}

// ── ScrollView 滚轮平滑滚动 ──────────────────────────────────

void TestScrollViewSmoothWheelScroll(){
	Application app;
	Window& window = app.Create("ECDI_ScrollViewSmooth_Test", 400, 300, CreateDefaultRenderServices());

	auto svPtr = std::make_unique<TestableScrollView>();
	TestableScrollView* sv = svPtr.get();
	sv->SetSize(200, 100);
	sv->SetContentExtent(180, 400);   // maxOffsetY = 300
	sv->SetScrollStep(60);
	window.GetRootWidget().AddChild(std::move(svPtr));

	AnimationManager& anim = window.GetAnimationManager();

	// ① 单次滚轮：启动平滑滚动（不瞬间跳到 60）
	sv->OnMouseWheel(MouseWheelEvent(nullptr, 0, 0, -120));
	EXPECT_TRUE(anim.HasActive());
	EXPECT_EQ(sv->GetScrollOffsetY(), 0);

	anim.Tick(std::chrono::milliseconds(90));
	const int midOffset = sv->GetScrollOffsetY();
	EXPECT_TRUE(midOffset > 0 && midOffset < 60);
	EXPECT_EQ(sv->GetVerticalScrollBar()->GetOffset(), midOffset);

	// ② 动画途中再滚一格：目标叠加到 120，从当前偏移继续平滑过渡
	sv->OnMouseWheel(MouseWheelEvent(nullptr, 0, 0, -120));
	EXPECT_TRUE(anim.HasActive());

	anim.Tick(std::chrono::milliseconds(200));
	EXPECT_FALSE(anim.HasActive());
	EXPECT_EQ(sv->GetScrollOffsetY(), 120);
	EXPECT_EQ(sv->GetVerticalScrollBar()->GetOffset(), 120);

	// ③ 拖拽/直接 SetContentOffset 立即到位并取消平滑动画
	sv->OnMouseWheel(MouseWheelEvent(nullptr, 0, 0, -120));
	EXPECT_TRUE(anim.HasActive());
	sv->SetContentOffset(0, 250);
	EXPECT_FALSE(anim.HasActive());
	EXPECT_EQ(sv->GetScrollOffsetY(), 250);

	window.Release();
}

} // anonymous namespace

void ECDI::Test::RegisterScrollViewTests()
{
	GetTestRegistry().Add("ScrollView.DefaultOffsetIsZero",              &TestScrollViewDefaultOffsetIsZero);
	GetTestRegistry().Add("Widget.DefaultOffsetAndClipFlag",             &TestWidgetDefaultOffsetAndClipFlag);
	GetTestRegistry().Add("ScrollView.OffsetDoesNotAffectOwnClip",       &TestScrollViewOffsetDoesNotAffectOwnClip);
	GetTestRegistry().Add("ScrollView.ContentIsOffset",                  &TestScrollViewContentIsOffset);
	GetTestRegistry().Add("ScrollBar.NotAffectedByContentOffset",        &TestScrollBarNotAffectedByContentOffset);
	GetTestRegistry().Add("ScrollView.HitTestWithOffset",                &TestScrollViewHitTestWithOffset);
	GetTestRegistry().Add("ScrollView.ClipsChildrenRejectsOutside",      &TestScrollViewClipsChildrenRejectsOutside);
	GetTestRegistry().Add("Panel.HitTestRegression",                     &TestPanelHitTestRegression);
	GetTestRegistry().Add("ScrollView.WheelStepAndClamp",                &TestScrollViewWheelStepAndClamp);
	GetTestRegistry().Add("ScrollView.ContentShrinkClampsOffset",        &TestScrollViewContentShrinkClampsOffset);
	GetTestRegistry().Add("ScrollView.ExtentIsBoundingBox",              &TestScrollViewExtentIsBoundingBox);
	GetTestRegistry().Add("ScrollBar.ThumbGeometry",                     &TestScrollBarThumbGeometry);
	GetTestRegistry().Add("ScrollBar.DragInvertsOffset",                 &TestScrollBarDragInvertsOffset);
	GetTestRegistry().Add("ScrollBar.ThemeAndOverride",                  &TestScrollBarThemeAndOverride);
	GetTestRegistry().Add("ScrollBar.InsetAndViewport",                  &TestScrollBarInsetAndViewport);
	GetTestRegistry().Add("ScrollView.BarThicknessPerAxis",              &TestScrollViewBarThicknessPerAxis);
	GetTestRegistry().Add("ScrollView.BarThicknessAxisSwapped",          &TestScrollViewBarThicknessAxisSwapped);
	GetTestRegistry().Add("ScrollView.BarThicknessFromStyle",            &TestScrollViewBarThicknessFromStyle);
	GetTestRegistry().Add("ScrollView.BarThicknessAxesAreIndependent",   &TestScrollViewBarThicknessAxesAreIndependent);
	GetTestRegistry().Add("ScrollBar.ThumbColorAndOpacityTransition",    &TestScrollBarThumbColorAndOpacityTransition);
	GetTestRegistry().Add("ScrollView.SmoothWheelScroll",                &TestScrollViewSmoothWheelScroll);
}

}
