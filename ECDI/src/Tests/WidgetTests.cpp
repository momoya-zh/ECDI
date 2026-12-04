#include "RunAllTests.h"
#include "TestFramework.h"
#include "WindowProbe.h"

#include <Windows.h>
#ifdef DrawText
#undef DrawText   // 防御性 undef（规范 10）：RenderingBackend.h 拉入 Windows.h（Phase 28 批二 T28-3）
#endif

#include "ECDI/Application/Application.h"
#include "ECDI/Render/PaintContext.h"
#include "Render/RecordingBackend.h"
#include "Render/FontEngine.h"
#include "Platform/Win32/Win32FontSource.h"
#include <algorithm>
#include <cmath>
#include "Render/GDITextMeasurer.h"   // Phase 28 批二：真测量器（T28-3 计数包装）
#include "Render/GDIBackend.h"
#include "ECDI/Render/TextMeasurer.h"
#include "ECDI/Widget/Panel.h"
#include "ECDI/Widget/Label.h"
#include "ECDI/Widget/Button.h"
#include "ECDI/Widget/CheckBox.h"
#include "ECDI/Widget/TextBox.h"
#include "ECDI/Widget/Widget.h"
#include "ECDI/Window/Window.h"
#include "ECDI/Theme/DefaultTheme.h"
#include "ECDI/Core/TextAlignment.h"   // ★ Phase 30 T30-2/3：对齐枚举
#include "ECDI/Core/Point.h"
#include "ECDI/Core/Color.h"
#include "ECDI/Core/UTF8.h"   // ★ Phase 40：TableFor 的公共换算 API（CodepointIndexToByteOffset）
#include "ECDI/EventSystem/Input/Mouse/MouseButtonDownEvent.h"
#include "ECDI/EventSystem/Input/Mouse/MouseButtonUpEvent.h"
#include "ECDI/EventSystem/Input/KeyBoard/KeyDownEvent.h"     // ★ 审计 H7：Tab 驱动焦点导航
#include "ECDI/EventSystem/Input/KeyBoard/CharInputEvent.h"   // ★ 审计 H7：字符入口门控
#include "ECDI/Render/RenderCommand.h"
#include <memory>
#include <utility>

using namespace ECDI;

constexpr float kEpsilon = 0.001f;

namespace {

void TestPanelPaint()
{
    // ── 4.6 原 #2：Panel → PaintContext → DrawRectCommand ──
    // 9.5 R1：命令流 = PushClip(控件边界) → DrawRect(背景) → PopClip
    // 2026-08-30 变更（phase9.6-panel-container-semantics v1.1）：默认背景透明 → a==0 短路无 DrawRect；
    // DrawRect 命令断言移至 SetStyle 设色场景

    // 默认透明：命令流 = PushClip → PopClip（size 2，无 DrawRect）
    {
        RecordingBackend measurer;
        CommandBuffer commands;
        PaintContext ctx(commands, measurer);

        Panel panel;
        panel.SetPosition(10, 20);
        panel.SetSize(100, 50);
        panel.Paint(ctx, 0, 0);

        EXPECT_EQ(commands.size(), 2);
        const auto& clip = std::get<PushClipCommand>(commands[0]);
        EXPECT_NEAR(clip.rect.x, 10.0f, kEpsilon);
        EXPECT_NEAR(clip.rect.y, 20.0f, kEpsilon);
        EXPECT_NEAR(clip.rect.width, 100.0f, kEpsilon);
        EXPECT_NEAR(clip.rect.height, 50.0f, kEpsilon);
        EXPECT_TRUE(std::holds_alternative<PopClipCommand>(commands[1]));   // 严格配对
    }

    // SetStyle 设色后：恢复 PushClip → DrawRect → PopClip（命令管线不变）
    {
        RecordingBackend measurer;
        CommandBuffer commands;
        PaintContext ctx(commands, measurer);

        Panel panel;
        panel.SetPosition(10, 20);
        panel.SetSize(100, 50);
        panel.SetStyle(PanelStyleOverride{ .background = Color::FromRGBA8(10, 200, 30) });
        panel.Paint(ctx, 0, 0);

        EXPECT_EQ(commands.size(), 3);
        const auto& cmd = std::get<DrawRectCommand>(commands[1]);
        EXPECT_NEAR(cmd.rect.x, 10.0f, kEpsilon);
        EXPECT_NEAR(cmd.rect.y, 20.0f, kEpsilon);
        EXPECT_NEAR(cmd.rect.width, 100.0f, kEpsilon);
        EXPECT_NEAR(cmd.rect.height, 50.0f, kEpsilon);
        EXPECT_NEAR(cmd.color.r, 10.0f / 255.0f, kEpsilon);
        EXPECT_NEAR(cmd.color.g, 200.0f / 255.0f, kEpsilon);
        EXPECT_NEAR(cmd.color.b, 30.0f / 255.0f, kEpsilon);
        EXPECT_TRUE(std::holds_alternative<PopClipCommand>(commands[2]));   // 严格配对
    }
}

void TestLabelPaint()
{
    // ── 5.2 原 #4：Label → PaintContext → DrawTextCommand ──
    // 9.5 R1：命令流 = PushClip(控件边界) → DrawText → PopClip
    RecordingBackend backend;
    CommandBuffer commands;
    PaintContext ctx(commands, backend);

    Label label("Hello ECDI");
    label.SetPosition(5, 5);
    label.SetSize(100, 30);
    label.Paint(ctx, 0, 0);

    EXPECT_EQ(commands.size(), 3);
    EXPECT_TRUE(std::holds_alternative<PushClipCommand>(commands[0]));   // 控件边界
    const auto& cmd = std::get<DrawTextCommand>(commands[1]);
    EXPECT_EQ(cmd.text, "Hello ECDI");
    EXPECT_NEAR(cmd.color.r, 0.0f, kEpsilon);
    EXPECT_NEAR(cmd.pos.x, 5.0f, kEpsilon);

    const float expectedY = 5.0f + (30.0f - backend.LineHeight(Font{})) / 2.0f;
    EXPECT_NEAR(cmd.pos.y, expectedY, kEpsilon);
    EXPECT_NEAR(cmd.font.size, 14.0f, kEpsilon);
    EXPECT_TRUE(std::holds_alternative<PopClipCommand>(commands[2]));   // 严格配对
}

void TestButtonPaint()
{
    // ── 5.3 原 #5：Button 先背景后文本 ──
    // 9.5 R1：命令流 = PushClip(控件边界) → DrawRect(背景) → DrawText → PopClip
    // （cornerRadius 默认 0——DefaultTheme.cpp:19，背景仍走 DrawRect 非 DrawRoundedRect）
    RecordingBackend backend;
    CommandBuffer commands;
    PaintContext ctx(commands, backend);

    Button button("OK");
    button.SetPosition(10, 10);
    button.SetSize(100, 40);
    button.Paint(ctx, 0, 0);

    EXPECT_EQ(commands.size(), 4);
    EXPECT_TRUE(std::holds_alternative<PushClipCommand>(commands[0]));   // 控件边界
    const auto& bg = std::get<DrawRectCommand>(commands[1]);
    EXPECT_NEAR(bg.rect.x, 10.0f, kEpsilon);
    EXPECT_NEAR(bg.rect.width, 100.0f, kEpsilon);
    const auto& txt = std::get<DrawTextCommand>(commands[2]);
    EXPECT_EQ(txt.text, "OK");
    EXPECT_EQ(txt.color, Color::White());

    const float expectedX = 10.0f + (100.0f - backend.MeasureText(Font{}, "OK").width) / 2.0f;
    EXPECT_NEAR(txt.pos.x, expectedX, kEpsilon);
    const float expectedY = 10.0f + (40.0f - backend.LineHeight(Font{})) / 2.0f;
    EXPECT_NEAR(txt.pos.y, expectedY, kEpsilon);
    EXPECT_TRUE(std::holds_alternative<PopClipCommand>(commands[3]));   // 严格配对
}

void TestWidgetTree()
{
    // ── T5：Widget 树操作 ──

    // 正常添加
    {
        Widget parent;
        parent.AddChild(std::make_unique<Widget>());
        EXPECT_EQ(parent.GetChildCount(), 1);
        EXPECT_EQ(parent.GetChildAt(0)->GetParent(), &parent);
    }

    // 多子节点顺序
    {
        Widget parent;
        auto child0 = std::make_unique<Widget>();
        auto child1 = std::make_unique<Widget>();
        auto child2 = std::make_unique<Widget>();
        auto* c0 = child0.get();
        auto* c1 = child1.get();
        auto* c2 = child2.get();
        parent.AddChild(std::move(child0));
        parent.AddChild(std::move(child1));
        parent.AddChild(std::move(child2));
        EXPECT_EQ(parent.GetChildAt(0), c0);
        EXPECT_EQ(parent.GetChildAt(1), c1);
        EXPECT_EQ(parent.GetChildAt(2), c2);
    }

    // RemoveChild
    {
        Widget parent;
        auto child = std::make_unique<Widget>();
        auto* raw = child.get();
        parent.AddChild(std::move(child));
        auto removed = parent.RemoveChild(raw);
        EXPECT_EQ(parent.GetChildCount(), 0);
        EXPECT_EQ(removed.get(), raw);
        EXPECT_TRUE(removed->GetParent() == nullptr);
    }

    // GetChildAt 越界断言（FRAMEWORK_ASSERT 模式：断言终止）
    // 注意：此负面测试无法自动验证断言路径——仅验证正常路径不触发断言
    {
        Widget parent;
        parent.AddChild(std::make_unique<Widget>());
        auto* child = parent.GetChildAt(0);
        EXPECT_TRUE(child != nullptr);
    }

    // ★ 审计 L11：越界 **Release 侧返 nullptr**（Debug 仍走断言终止——与上一条互补）
    //   原实现 Release 下裸 `m_children[index]` = vector operator[] 越界访问（UB）。
    //   修法 = 保留断言（Debug 暴露框架缺陷）+ 运行时分支返 nullptr（Release 不 UB），
    //   与 `Application.cpp:176-178` 对同类场景的做法一致（「不把契约押在断言上」）。
    // ⚠️ 只在 NDEBUG 下断言返回值：Debug 下断言会弹 MessageBox 并终止测试进程。
#ifdef NDEBUG
    {
        Widget parent;
        parent.AddChild(std::make_unique<Widget>());

        EXPECT_TRUE(parent.GetChildAt(0) != nullptr);        // 界内正常
        EXPECT_TRUE(parent.GetChildAt(1) == nullptr);        // ★ 越界（空树尾）
        EXPECT_TRUE(parent.GetChildAt(999) == nullptr);      // ★ 越界（远超）
        EXPECT_TRUE(static_cast<const Widget&>(parent).GetChildAt(1) == nullptr);   // const 重载同守

        Widget empty;
        EXPECT_TRUE(empty.GetChildAt(0) == nullptr);         // ★ 空树
        EXPECT_TRUE(empty.GetChildCount() == 0);
    }
#endif

    // 防环：AddChild 拒绝已挂载的 child（前置条件检查——间接验证）
    {
        Widget parent1;
        Widget parent2;
        auto child = std::make_unique<Widget>();
        auto* raw = child.get();
        parent1.AddChild(std::move(child));
        EXPECT_EQ(raw->GetParent(), &parent1);
    }
}

// ── 9.6 收尾方案 A：聚焦框开关（行为开关，默认 true——既有行为不变）──
void TestShowFocusRectToggle()
{
    // 默认显示（回归保护：新增开关不得改变既有默认行为）
    Button button("OK");
    EXPECT_TRUE(button.ShowFocusRect());

    button.SetShowFocusRect(false);
    EXPECT_FALSE(button.ShowFocusRect());

    // 可重新打开
    button.SetShowFocusRect(true);
    EXPECT_TRUE(button.ShowFocusRect());

    // 基类 Widget 同样具备（面板等非聚焦控件也能关——统一行为开关）
    Widget panel;
    EXPECT_TRUE(panel.ShowFocusRect());
    panel.SetShowFocusRect(false);
    EXPECT_FALSE(panel.ShowFocusRect());
}

void TestPanelSetStyle()
{
    // 2026-08-29：单实例覆盖——SetStyle 后背景色生效，且 ApplyTheme 不再回退（D7）
    const Color custom = Color::FromRGBA8(30, 40, 50);

    // 覆盖前：默认透明（2026-08-30 变更）——alpha 短路无 DrawRect，命令流 size 2
    {
        RecordingBackend measurer;
        CommandBuffer commands;
        PaintContext ctx(commands, measurer);
        Panel panel;
        panel.SetPosition(0, 0);
        panel.SetSize(80, 40);
        panel.Paint(ctx, 0, 0);
        EXPECT_EQ(commands.size(), 2);
        EXPECT_TRUE(std::holds_alternative<PopClipCommand>(commands[1]));
    }

    // 覆盖为自定义色：绘制立即反映
    {
        RecordingBackend measurer;
        CommandBuffer commands;
        PaintContext ctx(commands, measurer);
        Panel panel;
        panel.SetPosition(0, 0);
        panel.SetSize(80, 40);
        panel.SetStyle(PanelStyleOverride{ .background = custom });
        panel.Paint(ctx, 0, 0);
        const auto& cmd = std::get<DrawRectCommand>(commands[1]);
        EXPECT_NEAR(cmd.color.r, 30.0f / 255.0f, kEpsilon);
        EXPECT_NEAR(cmd.color.g, 40.0f / 255.0f, kEpsilon);
        EXPECT_NEAR(cmd.color.b, 50.0f / 255.0f, kEpsilon);
    }

    // 覆盖后再次 ApplyTheme 不应回退（overridden 字段 Apply 被忽略）
    {
        RecordingBackend measurer;
        CommandBuffer commands;
        PaintContext ctx(commands, measurer);
        Panel panel;
        panel.SetPosition(0, 0);
        panel.SetSize(80, 40);
        panel.SetStyle(PanelStyleOverride{ .background = custom });
        panel.ApplyTheme(GetDefaultTheme());
        panel.Paint(ctx, 0, 0);
        const auto& cmd2 = std::get<DrawRectCommand>(commands[1]);
        EXPECT_NEAR(cmd2.color.r, 30.0f / 255.0f, kEpsilon);
        EXPECT_NEAR(cmd2.color.g, 40.0f / 255.0f, kEpsilon);
        EXPECT_NEAR(cmd2.color.b, 50.0f / 255.0f, kEpsilon);
    }
}

void TestPanelInputPassThrough()
{
    // 2026-08-30（phase9.6-panel-container-semantics v1.1）：镶板 = 纯容器，自身永不命中；
    // 鼠标事件只由子控件接收（HitTest 子优先递归，子未命中也不回落到 Panel 自身）
    Panel panel;
    panel.SetPosition(0, 0);
    panel.SetSize(100, 100);

    auto child = std::make_unique<Widget>();
    child->SetPosition(10, 10);
    child->SetSize(50, 30);
    Widget* childPtr = child.get();
    panel.AddChild(std::move(child));

    // Panel 自身区域（无子覆盖）：不命中
    EXPECT_EQ(panel.HitTest(80, 80), nullptr);

    // 子控件区域：透传命中子
    EXPECT_EQ(panel.HitTest(20, 20), childPtr);
}

// ── P1：Button hover / Panel 形态（modelprobe-p1-detailed-design §4/§5/§8）──

/// @brief 可测 Button：暴露 protected hover 事件 + 背景呈现值（无窗口树——AnimateBackgroundTo 即时到位）
class TestableButton : public Button
{
public:
	using Button::Button;
	using Button::OnMouseEnter;
	using Button::OnMouseLeave;
	using Button::OnMouseButtonDown;
	using Button::OnMouseButtonUp;
	Color Displayed() const noexcept { return m_displayedBackground; }   // protected 可访问
};

void TestButtonFastHoverLeaveCancelsAnimation()
{
	// 快速划过按钮：在动画第一帧未 Tick 前离开，旧动画必须被 Cancel，防止 hover 态残留
	Application app;
	RenderServices services = CreateDefaultRenderServices();
	Window& window = app.Create("ECDI_FastHover_Test", 400, 300, std::move(services));

	auto* btn = new TestableButton("Fast");
	const Color normal = Color::FromRGBA8(47, 127, 217, 255);
	const Color hover  = Color::FromRGBA8(79, 156, 247, 255);
	btn->SetStyle(ButtonStyleOverride{
		.background = normal,
		.hoverBackground = hover,
	});
	window.GetRootWidget().AddChild(std::unique_ptr<Button>(btn));

	EXPECT_EQ(btn->Displayed(), normal);

	// 进入：已注册走向 hover 的动画，但尚未 Tick，当前仍是 normal
	btn->OnMouseEnter();
	EXPECT_EQ(btn->Displayed(), normal);

	// 极快离开：此时 target 还原 normal，与当前 displayed 相等，必须 Cancel 旧动画
	btn->OnMouseLeave();
	EXPECT_EQ(btn->Displayed(), normal);

	// 逐帧推进动画，验证旧动画已被取消，呈现值绝不会变成 hover
	AnimationManager& anim = window.GetAnimationManager();
	for (int frame = 0; frame < 10; ++frame)
	{
		anim.Tick(std::chrono::milliseconds(30));
		EXPECT_EQ(btn->Displayed(), normal);
	}

	window.Release();
}

void TestButtonHover()
{
	// hover 目标色过渡（无窗口树 → 即时到位）
	TestableButton btn("Hover");
	const Color normal = Color::FromRGBA8(47, 127, 217, 255);
	const Color hover  = Color::FromRGBA8(79, 156, 247, 255);
	btn.SetStyle(ButtonStyleOverride{
		.background = normal,
		.cornerRadius = 6.0f,
		.hoverBackground = hover,
	});
	EXPECT_EQ(btn.Displayed(), normal);
	btn.OnMouseEnter();
	EXPECT_EQ(btn.Displayed(), hover);      // 进入 → hover 色
	btn.OnMouseLeave();
	EXPECT_EQ(btn.Displayed(), normal);     // 离开 → 还原
}

void TestButtonHoverPressedPriority()
{
	// 优先级：按下 > hover（QSS `:active` 覆盖 `:hover`）
	TestableButton btn("P");
	const Color normal  = Color::FromRGBA8(47, 127, 217, 255);
	const Color hover   = Color::FromRGBA8(79, 156, 247, 255);
	const Color pressed = Color::FromRGBA8(30, 90, 160, 255);
	btn.SetStyle(ButtonStyleOverride{
		.background = normal,
		.cornerRadius = 6.0f,
		.pressedBackground = pressed,
		.hoverBackground = hover,
	});
	btn.OnMouseEnter();
	EXPECT_EQ(btn.Displayed(), hover);
	btn.OnMouseButtonDown(MouseButtonDownEvent(nullptr, 10, 10, MouseButton::Left));
	EXPECT_EQ(btn.Displayed(), pressed);    // 按下覆盖 hover
	btn.OnMouseButtonUp(MouseButtonUpEvent(nullptr, 10, 10, MouseButton::Left));
	EXPECT_EQ(btn.Displayed(), hover);      // 松开 → 回 hover（仍在 hover）
	btn.OnMouseLeave();
	EXPECT_EQ(btn.Displayed(), normal);
}

void TestButtonFocusBorderTransition()
{
	Application app;
	Window& window = app.Create("ECDI_ButtonFocusAnim_Test", 400, 300, CreateDefaultRenderServices());

	auto btnPtr = std::make_unique<Button>("Focus");
	Button* btn = btnPtr.get();
	btn->SetSize(100, 32);
	window.GetRootWidget().AddChild(std::move(btnPtr));

	auto findFocusAlpha = [btn]() -> std::optional<float> {
		RecordingBackend measurer;
		CommandBuffer commands;
		PaintContext ctx(commands, measurer);
		btn->Paint(ctx, 0, 0);
		for (const auto& cmd : commands) {
			if (const auto* fr = std::get_if<DrawFocusRectCommand>(&cmd)) {
				return fr->color.a;
			}
		}
		return std::nullopt;
	};

	EXPECT_FALSE(findFocusAlpha().has_value());

	AnimationManager& anim = window.GetAnimationManager();
	window.SetFocusedWidget(btn);
	EXPECT_TRUE(anim.HasActive());

	anim.Tick(std::chrono::milliseconds(75));
	const auto midAlpha = findFocusAlpha();
	EXPECT_TRUE(midAlpha.has_value());
	EXPECT_TRUE(*midAlpha > 0.0f && *midAlpha < 1.0f);

	anim.Tick(std::chrono::milliseconds(150));
	EXPECT_FALSE(anim.HasActive());
	const auto fullAlpha = findFocusAlpha();
	EXPECT_TRUE(fullAlpha.has_value());
	EXPECT_NEAR(*fullAlpha, 1.0f, 0.01f);

	window.SetFocusedWidget(nullptr);
	EXPECT_TRUE(anim.HasActive());
	anim.Tick(std::chrono::milliseconds(200));
	EXPECT_FALSE(anim.HasActive());
	EXPECT_FALSE(findFocusAlpha().has_value());

	window.Release();
}

void TestPanelShapeRounded()
{
	// cornerRadius>0 → 背景命令 DrawRoundedRect（命令流 = PushClip → 圆角背景 → PopClip）
	Panel panel;
	panel.SetPosition(0, 0);
	panel.SetSize(100, 50);
	panel.SetStyle(PanelStyleOverride{
		.background = Color::FromRGBA8(10, 20, 30, 255),
		.cornerRadius = 8.0f,
	});
	RecordingBackend measurer;
	CommandBuffer commands;
	PaintContext ctx(commands, measurer);
	panel.Paint(ctx, 0, 0);
	EXPECT_EQ(commands.size(), 3);
	const auto& rr = std::get<DrawRoundedRectCommand>(commands[1]);
	EXPECT_NEAR(rr.cornerRadius, 8.0f, kEpsilon);
}

void TestPanelShapeBorderRing()
{
	// borderWidth>0 → 双矩形描边环（外层 borderColor + 内层背景内缩）
	Panel panel;
	panel.SetPosition(0, 0);
	panel.SetSize(100, 50);
	panel.SetStyle(PanelStyleOverride{
		.background = Color::FromRGBA8(22, 26, 33, 255),
		.cornerRadius = 8.0f,
		.borderWidth = 1.0f,
		.borderColor = Color::FromRGBA8(42, 49, 64, 255),
	});
	RecordingBackend measurer;
	CommandBuffer commands;
	PaintContext ctx(commands, measurer);
	panel.Paint(ctx, 0, 0);
	EXPECT_EQ(commands.size(), 4);   // PushClip → 外层 → 内层 → PopClip
	const auto& outer = std::get<DrawRoundedRectCommand>(commands[1]);
	EXPECT_EQ(outer.color, Color::FromRGBA8(42, 49, 64, 255));
	EXPECT_NEAR(outer.cornerRadius, 8.0f, kEpsilon);
	const auto& inner = std::get<DrawRoundedRectCommand>(commands[2]);
	EXPECT_EQ(inner.color, Color::FromRGBA8(22, 26, 33, 255));
	EXPECT_NEAR(inner.cornerRadius, 7.0f, kEpsilon);
}

// ── 9.8 AutoSize（phase9.8-autosize-*：GetPreferredSize/AutoSize/意图语义）──

/// @brief 假测量器：每码点 8.0f 宽、行高 16.0f（确定性——测量断言前提）
/// @note 码点计数按 UTF-8 非 continuation byte——测试测量模型，不承担 UTF-8 合法性验证（详设 v1.1）
class FakeTextMeasurer : public TextMeasurer
{
public:
	Size MeasureText(const Font&, const std::string& text) override{
		return Size{ static_cast<float>(CountCodepoints(text)) * 8.0f, 16.0f };
	}
	float LineHeight(const Font&) override{ return 16.0f; }
	float Ascent(const Font&) override{ return 12.0f; }
private:
	static size_t CountCodepoints(const std::string& s){
		size_t count = 0;
		for (size_t i = 0; i < s.size(); ++i)
			if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80)   // 非续字节 = 码点起点
				++count;
		return count;
	}
};

/// @brief 可测 Label：注入 FakeTextMeasurer（ResolveMeasurer 测试接缝——9.8）
class TestableLabel : public Label
{
public:
	using Label::Label;
	// ★ Phase 38 T38-2：断言 Label 侧 `BuildTextLayout` 输出逐位不变（红线②）——
	//   三个 using 是**纯增量**（既有 T29/T28/T36 用例只用 GetPreferredSize / Paint，不受影响）。
	using TextWidget::BuildTextLayout;
	using TextWidget::TextLayout;
	using TextWidget::TextLine;
protected:
	TextMeasurer* ResolveMeasurer() const override{ return &ms_fake; }
private:
	static FakeTextMeasurer ms_fake;
};

FakeTextMeasurer TestableLabel::ms_fake;

// ── ★ Phase 40：表访问探针 + 表期望构造（T40-1 / T40-8 的接缝）─────────────

/// @brief 表访问探针（`m_cpByteOffsets` 是 protected **成员** ⇒ 派生类可直接读 `size()`）
/// @details ★ 为什么**不需要**「静态接缝」：`SetText` 会 `MarkTextChanged()` ⇒ `m_textRevision`++ ⇒
///          `CurrentByteMapKey()` 必变 ⇒ `EnsureCpByteOffsets` **必然重建**，绝不会拿上一轮的旧表。
///          （这条也是 T40-8 的判据基础：键变了就必须重建。）
class ByteMapProbe : public TestableLabel{
public:
	using TestableLabel::TestableLabel;      // ★ 继承构造（`TestableLabel` 经 `using Label::Label` 转承）
	using TextWidget::EnsureCpByteOffsets;   // protected ⇒ using 暴露
	using TextWidget::ByteOffsetAt;

	/// @brief 建表（每个样本都过一次 `SetText` ⇒ 键必失配 ⇒ 必重建）
	void Build(const std::string& s){
		SetText(s);
		EnsureCpByteOffsets(s);
	}
	[[nodiscard]] std::size_t TableSize() const { return m_cpByteOffsets.size(); }
	[[nodiscard]] std::size_t At(std::size_t k) const { return ByteOffsetAt(k); }
};

/// @brief 用**公共换算 API** 构造偏移表（★ 与产品 `BuildByteOffsets` **独立实现** ⇒ T40-1 才有意义）
/// @details 逐 k 取 `CodepointIndexToByteOffset` 直到串尾（含空串：k=0 得 0 ⇒ 返回 `[0]`）
static std::vector<std::uint32_t> TableFor(const std::string& s){
	std::vector<std::uint32_t> t;
	for (std::size_t k = 0;; ++k){
		const std::size_t b = CodepointIndexToByteOffset(s, k);
		t.push_back(static_cast<std::uint32_t>(b));
		if (b >= s.size()){ return t; }
	}
}

// ── ★ Phase 40 T40-1：表项 == CodepointIndexToByteOffset（不变式 T1 的唯一直接证据）────

void Test40TableMatchesSequenceLength(){

	ByteMapProbe probe("");

	// ★★ 样本集必须同时覆盖三向：`cps == count`、`cps < count`、`cps > count`
	//    （`cps > count` 是 D-9 的越界根源；v1.0 的样本集**全在 `<=` 一侧** ⇒ 测不出那个洞）
	const char* samples[] = {
		"abcdef",                                  // ASCII：cps == count == 6
		"\xE4\xB8\x80\xE4\xB8\x81\xE4\xB8\x82",    // 一丁丂（3 字节 × 3）
		"\xF0\x9F\x98\x80",                        // emoji（4 字节 ⇒ wchar 代理对）
		"\xC0\x8A",                                // overlong U+000A（2 字节 / 1 码点）
		"\xE0\x80\x8A",                            // overlong 三字节
		"\xF0\x80\x80\x8A",                        // overlong 四字节
		"A\xC0",                                   // ★ 截断：表 [0,1,3]，**末项越过 size**（D-10 的根源）
		"\x80\x8A",                                // 非法首字节：cps(0) **<** count(2)
		"\xE0\x41\x41",                            // ★ 合法前导 + 非法续字节：cps(2) **>** count(1)
		"\xF0\x41\x41\x41",                        // ★ 同型四字节：cps(3) **>** count(1)
		""                                         // 空串
	};

	for (const char* s : samples){
		const std::string text(s);
		probe.Build(text);                                   // SetText ⇒ revision++ ⇒ 必重建
		const std::vector<std::uint32_t> expect = TableFor(text);
		EXPECT_EQ(probe.TableSize(), expect.size());
		for (std::size_t k = 0; k < expect.size(); ++k){
			EXPECT_EQ(probe.At(k), static_cast<std::size_t>(expect[k]));
		}
	}
}

// ── ★ Phase 40 T40-8：表随键重建（键变 ⇒ 必重建，绝不记忆旧串）────────────────

void Test40TableRebuiltOnKeyChange(){

	ByteMapProbe probe("");

	// "•••"（U+2022 × 3）= 9 字节 / 3 码点
	probe.Build("\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2");
	EXPECT_EQ(probe.TableSize(), static_cast<std::size_t>(4));
	EXPECT_EQ(probe.At(3), static_cast<std::size_t>(9));

	// 换成同码点数但不同字节长的串：若「复用旧表」则末项仍是 9 ⇒ 本条红
	probe.Build("abc");                                      // 3 字节 / 3 码点
	EXPECT_EQ(probe.TableSize(), static_cast<std::size_t>(4));
	EXPECT_EQ(probe.At(3), static_cast<std::size_t>(3));

	// 空串 ⇒ 只有末项
	probe.Build("");
	EXPECT_EQ(probe.TableSize(), static_cast<std::size_t>(1));
	EXPECT_EQ(probe.At(0), static_cast<std::size_t>(0));
}

// ── ★ Phase 40 T40-7：GDI 倍增窗口 == 整尾拷贝（逐位；D40-D 的精确性）────────

void Test40GdiWindowedEqualsLegacy(){

	// ★ **相对自比**，不做绝对 golden：绝对宽度依赖系统字体（D-7）。
	//   不 Initialize ⇒ `m_hwnd == nullptr` ⇒ `GetDpiForWindow(nullptr)` 得 0 ⇒ dpi fail-safe 96，
	//   测量走 `GetDC(nullptr)`（`GDITextMeasurer.cpp` 的既有无头路径）⇒ 两条重载同基准。
	GDITextMeasurer m;
	const Font font{ .size = 14.0f, .family = "SimSun" };

	// 样本：ASCII / CJK / astral（wchar 代理对——倍增窗口的 `wide.size() >= W` 只在
	// 这类文本上多倍增几轮）/ 两类脏字节 / 空串
	const char* samples[] = { "abcdef", "一丁丂", "\xF0\x9F\x98\x80 x", "\xE0\x41\x41", "A\xC0", "\x80\x8A", "" };
	// maxWidth 若干档：0（一个都放不下）/ 窄 / 宽 / 极宽（全部放得下）
	const float widths[] = { 0.0f, 8.0f, 200.0f, 400.0f, 100000.0f };

	const auto check = [&](const std::string& text, float w){
		const std::vector<std::uint32_t> off = TableFor(text);
		const std::vector<char32_t> noCps;   // ★ GDI 不读 cps（走 wchar 口径）
		const TextFit legacy = m.FitText(font, text, 0, w);
		const TextFit aware  = m.FitText(font, text, 0, w, noCps, off);
		EXPECT_EQ(aware.fitCp, legacy.fitCp);
		EXPECT_NEAR(aware.width, legacy.width, kEpsilon);
	};

	for (const char* s : samples){
		for (const float w : widths){ check(std::string(s), w); }
	}

	// ★ 跨窗口边界：窗口初值 64 码点 ⇒ 用 200 字符长串让「放得下 63 / 64 / 65 个」都出现
	const std::string longText(200, 'a');
	const std::size_t charW = static_cast<std::size_t>(m.MeasureText(font, "a").width + 0.5f);
	if (charW > 0){
		for (const std::size_t n : { std::size_t{63}, std::size_t{64}, std::size_t{65}, std::size_t{66} }){
			check(longText, static_cast<float>(n * charW));
			check(longText, static_cast<float>(n * charW) - 0.5f);
		}
	}
	check(longText, 0.0f);
	check(longText, 100000.0f);
}

void TestPreferredSizeDefault()
{
	// 非文本控件默认 = 当前尺寸（零回归锚点）
	Panel panel;
	panel.SetSize(100, 30);
	const Size preferred = panel.GetPreferredSize();
	EXPECT_NEAR(preferred.width, 100.0f, kEpsilon);
	EXPECT_NEAR(preferred.height, 30.0f, kEpsilon);
}

void TestLabelPreferredMeasured()
{
	// 内容测量：5 码点 × 8 = 40 宽、行高 16——0 inset（显式 SetSize 不影响查询）
	TestableLabel label("Hello");
	label.SetSize(999, 999);
	const Size preferred = label.GetPreferredSize();
	EXPECT_NEAR(preferred.width, 40.0f, kEpsilon);
	EXPECT_NEAR(preferred.height, 16.0f, kEpsilon);
}

void TestLabelAutoSizeResizes()
{
	// AutoSize → 尺寸 = preferred + 返回 true
	TestableLabel label("Hello");
	label.SetSize(999, 999);
	EXPECT_TRUE(label.AutoSize());
	EXPECT_EQ(label.GetWidth(), 40);
	EXPECT_EQ(label.GetHeight(), 16);
}

void TestAutoSizeStretchMutex()
{
	// §3.5 条 1：stretch>0 → no-op false；SetStretch(0) 后重新生效（调用时判断非永久关闭）
	TestableLabel label("Hello");
	label.SetSize(999, 999);
	label.SetStretch(1);
	EXPECT_FALSE(label.AutoSize());
	EXPECT_EQ(label.GetWidth(), 999);   // 尺寸不变（分配语义优先）
	label.SetStretch(0);
	EXPECT_TRUE(label.AutoSize());
	EXPECT_EQ(label.GetWidth(), 40);
}

void TestAutoSizeSameSizeNoOp()
{
	// preferred == 当前尺寸 → false
	TestableLabel label("Hello");
	label.SetSize(999, 999);
	EXPECT_TRUE(label.AutoSize());
	EXPECT_FALSE(label.AutoSize());   // 已到位 → no-op
}

void TestAutoSizePureGeometry()
{
	// §3.7：AutoSize 只改尺寸——位置不漂移（SetSize 虚分派不改 geometry.x/y）
	TestableLabel label("Hello");
	label.SetPosition(17, 23);
	label.SetSize(999, 999);
	EXPECT_TRUE(label.AutoSize());
	EXPECT_EQ(label.GetX(), 17);
	EXPECT_EQ(label.GetY(), 23);
	EXPECT_EQ(label.GetWidth(), 40);
	EXPECT_EQ(label.GetHeight(), 16);
}

void TestAutoSizeLastCallWins()
{
	// R5 v1.5：后调用者赢——AutoSize 覆盖显式 SetSize；反之亦然
	TestableLabel label("Hello");
	label.SetSize(500, 100);
	EXPECT_TRUE(label.AutoSize());      // AutoSize 后调 → 覆盖
	EXPECT_EQ(label.GetWidth(), 40);
	EXPECT_EQ(label.GetHeight(), 16);
	label.SetSize(50, 50);              // SetSize 后调 → 再覆盖回显式
	EXPECT_EQ(label.GetWidth(), 50);
	EXPECT_EQ(label.GetHeight(), 50);
}

// ── Phase 28 批二：TextWidget preferred 指纹短路（T28-3a/b——真窗口装置）──────
// ★ 装置 = WindowBackgroundTests.cpp 的 probe 形态（Application + RenderServices 注入）；
//   观察面 = 注入的计数测量器（调用计数差值——非耗时，防噪声污染）。

/// @brief 计数测量器：**拥有**内层真测量器 + 记录调用次数（观察 preferred 是否真的短路）
class CountingMeasurer final : public TextMeasurer
{
public:
	explicit CountingMeasurer(std::unique_ptr<TextMeasurer> inner) : m_inner(std::move(inner)) {}
	Size MeasureText(const Font& font, const std::string& text) override
	{
		++m_measureCalls;
		return m_inner->MeasureText(font, text);
	}
	float LineHeight(const Font& font) override { return m_inner->LineHeight(font); }
	float Ascent(const Font& font) override { return m_inner ? m_inner->Ascent(font) : 12.0f; }
	std::size_t MeasureCalls() const { return m_measureCalls; }
private:
	std::unique_ptr<TextMeasurer> m_inner;
	std::size_t m_measureCalls = 0;
};

/// @brief 指纹探针：真窗口 + 计数测量器 + 根下 Label（走真 ResolveMeasurer 链）
struct FingerprintProbe
{
	Application app;
	CountingMeasurer* counter = nullptr;   ///< 非拥有（所有权在 services → Window）
	Window* window = nullptr;              ///< 非拥有（所有权归 Application）
	Label* label = nullptr;                ///< 非拥有（所有权归根子树）

	explicit FingerprintProbe(const char* title)
	{
		auto counterOwned = std::make_unique<CountingMeasurer>(std::make_unique<GDITextMeasurer>());
		counter = counterOwned.get();
		RenderServices services{
			std::make_unique<GDIBackend>(),      // 真后端（本组不驱动帧）
			std::move(counterOwned)
		};
		window = &app.Create(title, 400, 300, std::move(services));

		auto owned = std::make_unique<Label>(std::string("phase28 fingerprint probe text"));
		label = owned.get();
		window->GetRootWidget().AddChild(std::move(owned));
	}

	~FingerprintProbe() { window->Release(); }
};

void Test28PrefFingerprintHit()
{
	FingerprintProbe probe("ECDI_T28_3a");

	// ① 首测：建立指纹（真实测量 ≥ 1 次）
	const Size first = probe.label->GetPreferredSize();
	const std::size_t afterFirst = probe.counter->MeasureCalls();
	EXPECT_TRUE(afterFirst >= 1);

	// ② 再测：文本/字体/DPI 均未变 ⇒ 指纹命中 ⇒ **零 MeasureText 调用**（C28-5 机制判据）
	const Size second = probe.label->GetPreferredSize();
	EXPECT_EQ(probe.counter->MeasureCalls(), afterFirst);
	EXPECT_EQ(first.width, second.width);
	EXPECT_EQ(first.height, second.height);
}

void Test28PrefFingerprintInvalidation()
{
	FingerprintProbe probe("ECDI_T28_3b");

	(void)probe.label->GetPreferredSize();
	const std::size_t base = probe.counter->MeasureCalls();

	// ① SetText 换文本 ⇒ revision 失配 ⇒ 重测（+1）
	probe.label->SetText(std::string("a different text"));
	(void)probe.label->GetPreferredSize();
	EXPECT_EQ(probe.counter->MeasureCalls(), base + 1);

	// ② 换字号（Font 值变化）⇒ 失配 ⇒ 重测（+1）——无需 bump revision（键含字体值）
	probe.label->SetFont(Font{ 22.0f, "" });
	(void)probe.label->GetPreferredSize();
	EXPECT_EQ(probe.counter->MeasureCalls(), base + 2);

	// ③ 再测无变化 ⇒ 命中（计数不增——证明失效后指纹重新建立）
	(void)probe.label->GetPreferredSize();
	EXPECT_EQ(probe.counter->MeasureCalls(), base + 2);
}

// ══════════════════════════════════════════════════════════════════════
// Phase 29 批二：断行（word-wrap）路径 —— T29-1/2/3 + T29-WRAP-1/3 + A2 结构判据
// ══════════════════════════════════════════════════════════════════════
// ★ 装置要点（批一装置沿用、批二扩展）：
//   ① **每码点恒宽 8.0f / 行高 16.0f** 的确定性测量器——断行位置**精确可算**（宽度语义才可断言）；
//      按**字节**计宽会把 CJK 3 字节搅成 24 宽，禁则/软断点的断言全部失真。
//   ② **FitText 计数缝**——覆写 FitText 计数后**显式转发批一默认体**（`TextMeasurer::FitText`），
//      计的是「入口次数」、算的仍是真实默认二分体（不是桩）⇒ 断行逻辑真跑、命中与否可判。
//   ③ **真窗口**（`IsWrapLayoutActive` 要求 `GetWindow() != nullptr`——D29-Ⅰ 退化单行口径），
//      但**不驱动帧**：直接把 label Paint 进调用方自己的 CommandBuffer ⇒ 命令流可逐条断言。
//      窗口只提供 DPI 与父链（`GetWindow()` 沿 m_parent 上行到根的 m_window）。

/// @brief 每码点恒宽 8、行高 16 的确定性测量器（★ Phase 29 批二：断行断言的前提）
/// @details 派生自 `RecordingBackend`（双接口）⇒ 既是 `TextMeasurer`（PaintContext 要）又自带
///          `textDraws` 记录；本组命令流断言走调用方自持的 CommandBuffer，不读它。
class WrapMeasurer final : public RecordingBackend{
public:
	Size MeasureText(const Font&, const std::string& text) override{
		return Size{ 8.0f * static_cast<float>(CountCodepoints(text)), 16.0f };
	}
	float LineHeight(const Font&) override{ return 16.0f; }
	float Ascent(const Font&) override{ return 12.0f; }

	/// ★ 观测缝：只计入口次数，计算**转发批一默认体**（真实二分跑，不是桩——否则断行逻辑没被测）
	TextFit FitText(const Font& font, const std::string& text,
	                std::size_t startCp, float maxWidth) override{
		++m_fitCalls;
		return TextMeasurer::FitText(font, text, startCp, maxWidth);
	}

	/// ★★ Phase 40（M1）：**必须**同时覆写 5 参——否则 `BuildTextLayout` 改调 5 参后本类
	///   的 override 一次都不进（虚派发按 5 参签名找，基类默认体接手）⇒ `FitCalls()` 恒 0：
	///   `== 0` / `== afterBuild` 类断言**假绿**、`> afterBuild` 类断言**假红**。
	///   ★ 保持「转发默认体」语义：转发到 **4 参**（重载解析按 4 实参命中，不递归）。
	TextFit FitText(const Font& font, const std::string& text, std::size_t startCp, float maxWidth,
	                const std::vector<char32_t>&, const std::vector<std::uint32_t>&) override{
		++m_fitCalls;
		return TextMeasurer::FitText(font, text, startCp, maxWidth);
	}
	[[nodiscard]] std::size_t FitCalls() const { return m_fitCalls; }

private:
	static std::size_t CountCodepoints(const std::string& s){
		std::size_t n = 0;
		for (std::size_t i = 0; i < s.size(); ++i){
			if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) { ++n; }
		}
		return n;
	}
	std::size_t m_fitCalls = 0;
};

/// @brief wrap 探针：真窗口 + label + 计数测量器；命令流落入调用方 buffer
struct WrapProbe{
	Application app;
	WrapMeasurer* measurer = nullptr;   ///< 非拥有（所有权经 RenderServices 归 Window）
	Window* window = nullptr;           ///< 非拥有（所有权归 Application）
	Label* label = nullptr;             ///< 非拥有（所有权归根子树）

	explicit WrapProbe(const char* title, int windowWidth, int windowHeight){
		auto owned = std::make_unique<WrapMeasurer>();
		measurer = owned.get();
		RenderServices services{
			std::make_unique<GDIBackend>(),   // 真后端（本组不驱动帧——直接调 Paint）
			std::move(owned)
		};
		window = &app.Create(title, windowWidth, windowHeight, std::move(services));

		auto labelOwned = std::make_unique<Label>(std::string(""));
		label = labelOwned.get();
		window->GetRootWidget().AddChild(std::move(labelOwned));
	}
	~WrapProbe(){ window->Release(); }

	/// @brief 把 label 的整次 Paint 画进调用方 buffer（窗口在 ⇒ wrap 路径可达）
	void PaintInto(CommandBuffer& commands){
		PaintContext ctx(commands, window->GetTextMeasurer());
		label->Paint(ctx, 0, 0);
	}

	/// @brief buffer 里的 DrawText 命令文本序列（顺序 = 绘制顺序）
	[[nodiscard]] static std::vector<std::string> DrawnTexts(const CommandBuffer& commands){
		std::vector<std::string> out;
		for (const auto& cmd : commands){
			if (const auto* text = std::get_if<DrawTextCommand>(&cmd)){
				out.push_back(text->text);
			}
		}
		return out;
	}

	/// @brief buffer 里的 DrawText 命令 y 坐标序列
	[[nodiscard]] static std::vector<float> DrawnYs(const CommandBuffer& commands){
		std::vector<float> out;
		for (const auto& cmd : commands){
			if (const auto* text = std::get_if<DrawTextCommand>(&cmd)){
				out.push_back(text->pos.y);
			}
		}
		return out;
	}

	/// @brief label 尺寸（宽 = wrap 宽度来源；高须容得下整块——否则 offsetY 为负）
	void SetLabelSize(int width, int height){
		label->SetSize(width, height);
	}
};

// ── T29-1：拉丁按词切分——每行一条 DrawText + 内容正确 + preferred = {宽, 行数×行高}──
void Test29WrapLatinBasic(){
	// 6 词 × 4 字母 + 5 分隔空格 = 29 码点；宽 40 ⇒ 一行至多 5 码点（5×8=40 恰好）…
	//   …但软断点取「空格后」⇒ 每行 4 字母（宽 32）、分隔空格被消费（不属于任何一行）。
	WrapProbe probe("ECDI_T29_1", 200, 200);
	probe.SetLabelSize(40, 200);
	probe.label->SetText(std::string("aaaa bbbb cccc dddd eeee ffff"));
	probe.label->SetWordWrap(true);

	// ① preferred = {控件宽, 行数 × 行高}（D29-B：宽由控件给、高由行数定）
	const Size preferred = probe.label->GetPreferredSize();
	EXPECT_EQ(static_cast<int>(preferred.width), 40);
	EXPECT_EQ(static_cast<int>(preferred.height), 6 * 16);   // 6 行

	// ② 命令流：恰 6 条 DrawText、内容 = 各行、**空行零命令**（本用例无空行）
	CommandBuffer commands;
	probe.PaintInto(commands);
	const std::vector<std::string> texts = WrapProbe::DrawnTexts(commands);
	EXPECT_EQ(texts.size(), static_cast<std::size_t>(6));
	EXPECT_EQ(texts[0], std::string("aaaa"));
	EXPECT_EQ(texts[3], std::string("dddd"));
	EXPECT_EQ(texts[5], std::string("ffff"));

	// ③ 逐行 y 步进 = 行高（16）；首行 y = 区块垂直居中的起点
	const std::vector<float> ys = WrapProbe::DrawnYs(commands);
	EXPECT_EQ(ys.size(), static_cast<std::size_t>(6));
	for (std::size_t i = 1; i < ys.size(); ++i){
		EXPECT_NEAR(ys[i] - ys[i - 1], 16.0f, kEpsilon);   // 行高步进
	}
	// 块高 96、控件高 200 ⇒ offsetY = (200−96)/2 = 52；首行 y = 0 + 52
	EXPECT_NEAR(ys[0], 52.0f, kEpsilon);
}

// ── T29-2：CJK + 禁则（kinsoku）——四段式：输入 / 错误 / 允许 / 理想 ────────────
// ★ 措辞受 maxWidth 约束（v1.1 评审建议⑤）：宽度允许时同行；必须换行时闭标点**不得独占行首**。
void Test29WrapCjkKinsuku(){
	WrapProbe probe("ECDI_T29_2", 200, 200);
	probe.SetLabelSize(16, 200);   // 宽 16 ⇒ 一行至多 2 码点

	// ── 段落 A：宽度允许 ⇒ 「你好）世界」整段同一行（不换行）──
	probe.label->SetText(std::string("\xE4\xBD\xA0\xE5\xA5\xBD\xEF\xBC\x89\xE4\xB8\x96\xE7\x95\x8C"));  // 你好）世界
	probe.label->SetWordWrap(true);
	probe.SetLabelSize(64, 200);   // 5 码点 × 8 = 40 ≤ 64 ⇒ 全放得下
	EXPECT_EQ(probe.label->GetPreferredSize().height, 16.0f);   // 1 行

	// ── 段落 B：必须换行 ⇒ 闭标点「）」悬挂进**前行**（微超 = 该标点自身 advance）──
	//   输入 = 你好）世界、宽 16（2 码点）
	//   ✗ 错误 = ["你好", "）世界"]（闭标点独占行首——禁则违背）
	//   △ 允许 = ["你好）世", "界"]
	//   ✓ 理想 = ["你好）", "世界"]（）悬挂上行，行宽 24 > 16 = 微超 8 = 一个标点 advance）
	probe.SetLabelSize(16, 200);
	const Size narrow = probe.label->GetPreferredSize();
	EXPECT_EQ(static_cast<int>(narrow.height), 2 * 16);   // 2 行

	CommandBuffer commands;
	probe.PaintInto(commands);
	const std::vector<std::string> texts = WrapProbe::DrawnTexts(commands);
	EXPECT_EQ(texts.size(), static_cast<std::size_t>(2));
	EXPECT_EQ(texts[0], std::string("\xE4\xBD\xA0\xE5\xA5\xBD\xEF\xBC\x89"));   // 你好）——含悬挂标点
	EXPECT_EQ(texts[1], std::string("\xE4\xB8\x96\xE7\x95\x8C"));               // 世界

	// ── 段落 C：行尾禁则——开括号不得独占行尾 ⇒ 挪到下行 ──
	//   输入 = "ab（cd"、宽 24（3 码点）：自然断点落在 （ 之后 ⇒ ④ 把 （ 挪下去
	probe.label->SetText(std::string("ab\xEF\xBC\x88" "cd"));   // ab（cd
	probe.SetLabelSize(24, 200);
	CommandBuffer commands2;
	probe.PaintInto(commands2);
	const std::vector<std::string> texts2 = WrapProbe::DrawnTexts(commands2);
	EXPECT_EQ(texts2.size(), static_cast<std::size_t>(2));
	EXPECT_EQ(texts2[0], std::string("ab"));                       // （ 被挪到下行
	EXPECT_EQ(texts2[1], std::string("\xEF\xBC\x88" "cd"));      // （cd
}

// ── T29-3：宽度动态——宽度变 ⇒ 行数/preferred 同步变；不变 ⇒ 命中零调用 ─────────
void Test29WrapWidthDynamics(){
	WrapProbe probe("ECDI_T29_3", 200, 200);
	probe.SetLabelSize(32, 200);
	probe.label->SetText(std::string("aaaa bbbb cccc dddd eeee ffff"));
	probe.label->SetWordWrap(true);

	// ① 宽 32（4 码点/行）⇒ 6 行；宽 16（2 码点/行）⇒ 12 行；宽 128 ⇒ 2 行
	EXPECT_EQ(static_cast<int>(probe.label->GetPreferredSize().height), 6 * 16);
	probe.SetLabelSize(16, 200);
	EXPECT_EQ(static_cast<int>(probe.label->GetPreferredSize().height), 12 * 16);
	probe.SetLabelSize(128, 200);
	EXPECT_EQ(static_cast<int>(probe.label->GetPreferredSize().height), 2 * 16);

	// ② 宽度不变（同值 SetSize 亦是「不变」）⇒ 指纹命中 ⇒ **零 FitText 调用**（C29-10 机制判据）
	probe.SetLabelSize(128, 200);
	const std::size_t afterBuild = probe.measurer->FitCalls();
	EXPECT_TRUE(afterBuild > 0);                       // 前面确曾构建过（非空跑）
	(void)probe.label->GetPreferredSize();
	EXPECT_EQ(probe.measurer->FitCalls(), afterBuild);   // ★ 零调用

	// ③ 换宽度 ⇒ 重建（FitText 再被调）
	probe.SetLabelSize(64, 200);
	(void)probe.label->GetPreferredSize();
	EXPECT_TRUE(probe.measurer->FitCalls() > afterBuild);

	// ④ SetWordWrap(false) 切回单行 ⇒ preferred = {测量宽, 行高}（非 {控件宽, 总高}）
	probe.label->SetWordWrap(false);
	const Size single = probe.label->GetPreferredSize();
	EXPECT_NEAR(single.height, 16.0f, kEpsilon);                     // 1 行
	EXPECT_NEAR(single.width, static_cast<float>(29 * 8), kEpsilon); // 全串测量宽
}

// ── T29-WRAP-1：连续 `\n` ⇒ 空行——占行高但**零 DrawText 命令**（D29-Ⅴ）──────
void Test29WrapEmptyLines(){
	WrapProbe probe("ECDI_T29_WRAP1", 200, 200);
	probe.SetLabelSize(40, 200);
	probe.label->SetWordWrap(true);

	// ① "A\n\nB" ⇒ 3 段（第 2 段空）⇒ 3 行（空行占行高、零命令）
	probe.label->SetText(std::string("A\n\nB"));
	EXPECT_EQ(static_cast<int>(probe.label->GetPreferredSize().height), 3 * 16);

	CommandBuffer commands;
	probe.PaintInto(commands);
	const std::vector<std::string> texts = WrapProbe::DrawnTexts(commands);
	EXPECT_EQ(texts.size(), static_cast<std::size_t>(2));   // ★ 空行零命令
	EXPECT_EQ(texts[0], std::string("A"));
	EXPECT_EQ(texts[1], std::string("B"));

	// 空行仍占位置 ⇒ B 的 y = 块起点 + 2×行高（跳过空行那一行的高度）
	const std::vector<float> ys = WrapProbe::DrawnYs(commands);
	EXPECT_EQ(ys.size(), static_cast<std::size_t>(2));
	EXPECT_NEAR(ys[1] - ys[0], 2 * 16.0f, kEpsilon);

	// ② 首行可为空（"\nA" = 2 行）· 末行可为空（"A\n" = 2 行）——D29-Ⅴ 边界
	probe.label->SetText(std::string("\nA"));
	EXPECT_EQ(static_cast<int>(probe.label->GetPreferredSize().height), 2 * 16);
	probe.label->SetText(std::string("A\n"));
	EXPECT_EQ(static_cast<int>(probe.label->GetPreferredSize().height), 2 * 16);

	// ③ 空串 ⇒ 1 个空行（不是 0 行——0 行会让 preferred 高度归零、控件整块消失）
	probe.label->SetText(std::string(""));
	EXPECT_EQ(static_cast<int>(probe.label->GetPreferredSize().height), 1 * 16);
	CommandBuffer emptyCommands;
	probe.PaintInto(emptyCommands);
	EXPECT_EQ(WrapProbe::DrawnTexts(emptyCommands).size(), static_cast<std::size_t>(0));
}

// ── T29-WRAP-3：同宽 SetSize ⇒ 布局命中零重建（C29-10 指纹宽度维）────────────
void Test29WrapSameWidthNoRebuild(){
	WrapProbe probe("ECDI_T29_WRAP3", 200, 200);
	probe.SetLabelSize(40, 200);
	probe.label->SetText(std::string("aaaa bbbb cccc dddd"));
	probe.label->SetWordWrap(true);

	(void)probe.label->GetPreferredSize();
	const std::size_t afterBuild = probe.measurer->FitCalls();
	EXPECT_TRUE(afterBuild > 0);

	// ① 同宽 SetSize（不同高——高不进指纹键）⇒ 零重建
	probe.SetLabelSize(40, 300);
	(void)probe.label->GetPreferredSize();
	EXPECT_EQ(probe.measurer->FitCalls(), afterBuild);

	// ② 再次同宽 GetPreferredSize ⇒ 零重建
	(void)probe.label->GetPreferredSize();
	EXPECT_EQ(probe.measurer->FitCalls(), afterBuild);

	// ③ 反证：换宽 ⇒ 重建（证明上面「零调用」是**缓存命中**而非「压根没建」）
	probe.SetLabelSize(32, 300);
	(void)probe.label->GetPreferredSize();
	EXPECT_TRUE(probe.measurer->FitCalls() > afterBuild);
}

// ── T36-7：wrap 指纹含 weight（Phase 36 K8-④）——变 weight ⇒ 重建；同 weight ⇒ 命中 ──
void Test36WrapFingerprintIncludesWeight(){
	WrapProbe probe("ECDI_T36_FP", 200, 200);
	probe.SetLabelSize(40, 200);
	probe.label->SetText(std::string("aaaa bbbb cccc dddd"));
	probe.label->SetWordWrap(true);
	probe.label->SetFont(Font{.size = 14.0f, .family = "SimSun"});   // weight 默认 400（C36-1）

	(void)probe.label->GetPreferredSize();
	const std::size_t afterBuild = probe.measurer->FitCalls();
	EXPECT_TRUE(afterBuild > 0);

	// ① 同字体重设（同 weight）⇒ 指纹命中 ⇒ 零重建（T29-WRAP-3 同构）
	probe.label->SetFont(Font{.size = 14.0f, .family = "SimSun"});
	(void)probe.label->GetPreferredSize();
	EXPECT_EQ(probe.measurer->FitCalls(), afterBuild);

	// ② 反证：变 weight ⇒ 重建（K8-④：比较漏加 weight = 换字重静默不重排——修复前此格红）
	probe.label->SetFont(Font{.size = 14.0f, .family = "SimSun", .weight = 700});
	(void)probe.label->GetPreferredSize();
	EXPECT_TRUE(probe.measurer->FitCalls() > afterBuild);
	const std::size_t afterWeight = probe.measurer->FitCalls();

	// ③ 同 bold 字体再查 ⇒ 新指纹建立并命中
	probe.label->SetFont(Font{.size = 14.0f, .family = "SimSun", .weight = 700});
	(void)probe.label->GetPreferredSize();
	EXPECT_EQ(probe.measurer->FitCalls(), afterWeight);
}


// ── A2 结构判据（批二验收前半）：`wrap == false` ⇒ FitText / 布局构建**零调用** ──
// ★ 红线①「默认关 = 100% 原路径」的可判定形式（命令流逐字节比对在批三 T29-4）。
void Test29WrapDefaultOffZeroFit(){
	WrapProbe probe("ECDI_T29_DEFOFF", 200, 200);
	probe.SetLabelSize(40, 200);
	probe.label->SetText(std::string("aaaa bbbb cccc dddd eeee ffff"));
	// ★ 不调 SetWordWrap（默认 false）

	// ① preferred 走 Phase 28 单行路径 ⇒ 零 FitText 调用
	const Size preferred = probe.label->GetPreferredSize();
	EXPECT_NEAR(preferred.height, 16.0f, kEpsilon);                     // 1 行高
	EXPECT_NEAR(preferred.width, static_cast<float>(29 * 8), kEpsilon); // 全串宽
	EXPECT_EQ(probe.measurer->FitCalls(), static_cast<std::size_t>(0));  // ★ 零调用

	// ② Paint 同样零调用 + **一条** DrawText（原路径）
	CommandBuffer commands;
	probe.PaintInto(commands);
	const std::vector<std::string> texts = WrapProbe::DrawnTexts(commands);
	EXPECT_EQ(texts.size(), static_cast<std::size_t>(1));
	EXPECT_EQ(texts[0].size(), static_cast<std::size_t>(29));   // 整串原样
	EXPECT_EQ(probe.measurer->FitCalls(), static_cast<std::size_t>(0));

	// ③ 宽度 **不够**也不换行（wrap=false 无视宽度——原路径横向溢出，由 Clip 裁）
	probe.SetLabelSize(8, 200);
	CommandBuffer narrowCommands;
	probe.PaintInto(narrowCommands);
	EXPECT_EQ(WrapProbe::DrawnTexts(narrowCommands).size(), static_cast<std::size_t>(1));
}

// ══════════════════════════════════════════════════════════════════════
// Phase 29 批三：T29-4 / T29-5 / T29-WRAP-2 / T29-6 —— A1–A4 全判 + 气泡端到端
// ══════════════════════════════════════════════════════════════════════

// ── T29-4：`wrap == false` 命令流**逐字段**等于 Phase 28 基线（A2「旧路径保留」的终判）──
// ★ 期望命令**手工独立计算**（Phase 28 公式），非调用被测代码——「原样」才有独立参照物。
void Test29WrapDefaultOff(){
	WrapProbe probe("ECDI_T29_4", 200, 200);
	probe.SetLabelSize(40, 200);
	const std::string text = "aaaa bbbb cccc dddd eeee ffff";   // 29 码点
	probe.label->SetText(text);
	// ★ 不调 SetWordWrap（默认 false）

	CommandBuffer commands;
	probe.PaintInto(commands);

	// ① 恰三条命令 = [PushClip(self), DrawText, PopClip]——Widget::Paint 的固有包裹
	//   （Widget.cpp:267/282），**无任何 wrap 侧附加命令**（Label 透明背景 ⇒ 零 DrawRect）
	EXPECT_EQ(commands.size(), static_cast<std::size_t>(3));
	EXPECT_TRUE(std::holds_alternative<PushClipCommand>(commands[0]));
	EXPECT_TRUE(std::holds_alternative<DrawTextCommand>(commands[1]));
	EXPECT_TRUE(std::holds_alternative<PopClipCommand>(commands[2]));
	const auto& cmd = std::get<DrawTextCommand>(commands[1]);

	// ② 逐字段比对 Phase 28 基线（手工算——左对齐 + 垂直居中 (H−行高)/2，P7 定案）
	EXPECT_EQ(cmd.text, text);                                     // 整串逐字节
	EXPECT_NEAR(cmd.pos.x, 0.0f, kEpsilon);                        // 左对齐
	EXPECT_NEAR(cmd.pos.y, (200.0f - 16.0f) / 2.0f, kEpsilon);     // 垂直居中
	EXPECT_TRUE(cmd.color == probe.label->GetTextColor());         // 主题前景色
	const Font themeFont = GetDefaultTheme().GetTextStyle().font.value;
	EXPECT_NEAR(cmd.font.size, themeFont.size, kEpsilon);          // 主题字体（未变）
	EXPECT_EQ(cmd.font.family, themeFont.family);

	// ③ 全程零 FitText（A2 结构判据——连 Paint 路径都零，与批二计数用例互补）
	EXPECT_EQ(probe.measurer->FitCalls(), static_cast<std::size_t>(0));
}

// ── T29-5：退化边界（A3 收尾：width=0 / 超长无空格词 / 宽 < 一码点 / 空串 / 单字符）──
void Test29WrapDegenerate(){
	WrapProbe probe("ECDI_T29_5", 200, 200);
	probe.label->SetWordWrap(true);

	// ① width = 0 ⇒ **退化单行**（D29-B：wrap 不自造宽度约束——preferred 无宽来源 ⇒ 走原路径）
	probe.SetLabelSize(0, 200);
	probe.label->SetText(std::string("aaaa bbbb"));
	const Size zero = probe.label->GetPreferredSize();
	EXPECT_NEAR(zero.width, static_cast<float>(9 * 8), kEpsilon);   // 全串测量宽（Phase 28 原语义）
	EXPECT_NEAR(zero.height, 16.0f, kEpsilon);                       // 1 行
	EXPECT_EQ(probe.measurer->FitCalls(), static_cast<std::size_t>(0));   // 布局引擎零接触
	CommandBuffer zeroCommands;
	probe.PaintInto(zeroCommands);
	EXPECT_EQ(WrapProbe::DrawnTexts(zeroCommands).size(), static_cast<std::size_t>(1));   // 单条

	// ② 超长无空格词 ⇒ **按字硬断**（20 字母 / 宽 40 ⇒ 4 行 × 5 字母——恰好贴边 5×8=40）
	probe.SetLabelSize(40, 200);
	probe.label->SetText(std::string("aaaaaaaaaaaaaaaaaaaa"));   // 20 'a'
	const Size longWord = probe.label->GetPreferredSize();
	EXPECT_EQ(static_cast<int>(longWord.height), 4 * 16);
	CommandBuffer longCommands;
	probe.PaintInto(longCommands);
	const std::vector<std::string> lines = WrapProbe::DrawnTexts(longCommands);
	EXPECT_EQ(lines.size(), static_cast<std::size_t>(4));
	for (const std::string& l : lines){
		EXPECT_EQ(l, std::string("aaaaa"));
	}

	// ③ 宽 < 一个码点 ⇒ 按字硬断**一字**、**绝不挂死**（E7 推进守卫的直接锚——
	//   FitText 返 fitCp=0 时若不强制推进，Paint 会死循环；本断言「能跑完」即守卫成立）
	probe.SetLabelSize(4, 200);
	probe.label->SetText(std::string("AB"));
	const Size tiny = probe.label->GetPreferredSize();
	EXPECT_EQ(static_cast<int>(tiny.height), 2 * 16);   // A / B 各一行
	CommandBuffer tinyCommands;
	probe.PaintInto(tinyCommands);
	const std::vector<std::string> tinyLines = WrapProbe::DrawnTexts(tinyCommands);
	EXPECT_EQ(tinyLines.size(), static_cast<std::size_t>(2));
	EXPECT_EQ(tinyLines[0], std::string("A"));
	EXPECT_EQ(tinyLines[1], std::string("B"));

	// ④ 空串 ⇒ 1 空行（非 0 行——否则 preferred 高度归零）；单字符 ⇒ 1 行
	probe.SetLabelSize(40, 200);
	probe.label->SetText(std::string(""));
	EXPECT_EQ(static_cast<int>(probe.label->GetPreferredSize().height), 16);
	probe.label->SetText(std::string("A"));
	EXPECT_EQ(static_cast<int>(probe.label->GetPreferredSize().height), 16);
	CommandBuffer singleCommands;
	probe.PaintInto(singleCommands);
	const std::vector<std::string> singleLines = WrapProbe::DrawnTexts(singleCommands);
	EXPECT_EQ(singleLines.size(), static_cast<std::size_t>(1));
	EXPECT_EQ(singleLines[0], std::string("A"));
}

// ── T29-WRAP-2：禁则微超 = **单标点/整链悬挂、不吞普通字符**（C29-3 上界的直测）────
void Test29WrapKinsukuOverflow(){
	WrapProbe probe("ECDI_T29_WRAP2", 200, 200);
	probe.SetLabelSize(24, 200);   // 宽 24 ⇒ 一行至多 3 码点
	probe.label->SetWordWrap(true);

	// ① 单标点悬挂：abc）de ⇒ ["abc）", "de"]（行宽 32 = 24 + 8 = 微超一个标点 advance）
	probe.label->SetText(std::string("abc\xEF\xBC\x89" "de"));   // abc）de
	CommandBuffer commands;
	probe.PaintInto(commands);
	std::vector<std::string> texts = WrapProbe::DrawnTexts(commands);
	EXPECT_EQ(texts.size(), static_cast<std::size_t>(2));
	EXPECT_EQ(texts[0], std::string("abc\xEF\xBC\x89"));   // ）悬挂进前行
	EXPECT_EQ(texts[1], std::string("de"));                // ★ 普通字符 **未被吸收**

	// ② 连续禁则链：abc））de ⇒ ["abc））", "de"]（微超 = 链 advance 总和 = 2 标点）
	probe.label->SetText(std::string("abc\xEF\xBC\x89\xEF\xBC\x89" "de"));
	CommandBuffer chainCommands;
	probe.PaintInto(chainCommands);
	texts = WrapProbe::DrawnTexts(chainCommands);
	EXPECT_EQ(texts.size(), static_cast<std::size_t>(2));
	EXPECT_EQ(texts[0], std::string("abc\xEF\xBC\x89\xEF\xBC\x89"));   // 整条链悬挂（C29-3）
	EXPECT_EQ(texts[1], std::string("de"));               // ★ 链外普通字符不得吸收

	// ③ 整段全是闭标点 ⇒ 仍有界终止（链到段末即停——一行全挂，微超 16）
	probe.label->SetText(std::string("\xEF\xBC\x89\xEF\xBC\x89\xEF\xBC\x89"));   // ）））
	probe.SetLabelSize(8, 200);
	CommandBuffer allCommands;
	probe.PaintInto(allCommands);
	texts = WrapProbe::DrawnTexts(allCommands);
	EXPECT_EQ(texts.size(), static_cast<std::size_t>(1));
	EXPECT_EQ(texts[0], std::string("\xEF\xBC\x89\xEF\xBC\x89\xEF\xBC\x89"));
}

// ── T29-6：气泡端到端（需求 §1.1 消费者场景——A4 线性判据 + 高度自适应）──────────
void Test29BubbleEndToEnd(){
	WrapProbe probe("ECDI_T29_6", 300, 400);
	probe.SetLabelSize(200, 50);   // 气泡内容宽 200（= 25 码点/行）
	const std::string message =
		"Phase 29 bubble message: 你好，这是一条混合中英文的长消息 with numbers 12345 "
		"and punctuation！The quick brown fox jumps over the lazy dog，而中文部分逐字断行。";
	probe.label->SetText(message);
	probe.label->SetWordWrap(true);

	// ① 高度自适应：AutoSize ⇒ {气泡宽, 行数 × 行高}（D29-B；长文本必折行 N > 1）
	EXPECT_TRUE(probe.label->AutoSize());
	EXPECT_EQ(probe.label->GetWidth(), 200);
	const int height = probe.label->GetHeight();
	EXPECT_TRUE(height > 16);
	EXPECT_EQ(height % 16, 0);                         // 行高整倍数
	const int lineCount = height / 16;

	// ② ★ **A4 线性判据**：FitText 调用数 == 行数（每行恰一次 fit——扫描状态不重扫，盯防⑧）
	EXPECT_EQ(probe.measurer->FitCalls(), static_cast<std::size_t>(lineCount));

	// ③ 每行都在宽度界内（200/8 = 25 + 禁则链松弛 2）
	CommandBuffer commands;
	probe.PaintInto(commands);
	const std::vector<std::string> texts = WrapProbe::DrawnTexts(commands);
	EXPECT_EQ(texts.size(), static_cast<std::size_t>(lineCount));
	for (const std::string& line : texts){
		std::size_t cps = 0;
		for (std::size_t i = 0; i < line.size(); ++i){
			if ((static_cast<unsigned char>(line[i]) & 0xC0) != 0x80) { ++cps; }
		}
		EXPECT_TRUE(cps <= 27);
	}

	// ④ 宽度动态（端到端形态）：变窄 ⇒ 更多行；恢复原宽 ⇒ 行数复原（指纹失效 + 确定性）
	probe.SetLabelSize(100, 50);
	EXPECT_TRUE(probe.label->AutoSize());
	const int narrowHeight = probe.label->GetHeight();
	EXPECT_TRUE(narrowHeight > height);                // 更窄 ⇒ 更多行
	probe.SetLabelSize(200, 50);
	EXPECT_TRUE(probe.label->AutoSize());
	EXPECT_EQ(probe.label->GetHeight(), height);       // 恢复原行数（同宽同布局）
}

// ══════════════════════════════════════════════════════════════════════
// Phase 30 批一：T30-2 / T30-3 —— Button 文字对齐（C30-2/C30-3）
// ══════════════════════════════════════════════════════════════════════
// ★ 装置 = RecordingBackend（MeasureText 恒 {10,14}）——textWidth 确定 ⇒ pos.x **手算可判**：
//   Left = 0 · Center = (100−10)/2 = 45 · Right = 100−10 = 90；y = (40−14)/2 = 13 三态恒同（P7）。

/// @brief 画一次 button 并取 DrawText 的 pos.x（每次新 PaintContext——镜像栈不留状态）
static float PaintButtonTextX(Button& button, RecordingBackend& backend){
	CommandBuffer commands;
	PaintContext ctx(commands, backend);
	button.Paint(ctx, 0, 0);
	for (const auto& cmd : commands){
		if (const auto* t = std::get_if<DrawTextCommand>(&cmd)){
			return t->pos.x;
		}
	}
	return -1.0f;   // 不可达（Button 恒画文本）——调用方断言会失败
}

void Test30ButtonAlignmentModes(){
	RecordingBackend backend;
	Button button("OK");
	button.SetSize(100, 40);

	// ① 默认（主题注入 Center，未 SetStyle）⇒ 与 Phase 30 前硬编码居中**逐位一致**（C30-3 零变化锚）
	EXPECT_NEAR(PaintButtonTextX(button, backend), 45.0f, kEpsilon);

	// ② 三态切换：Left / Center / Right（C30-2 公式——内容区 = 全控件矩形）
	ButtonStyleOverride left;  left.textAlignment  = TextAlignment::Left;
	ButtonStyleOverride center; center.textAlignment = TextAlignment::Center;
	ButtonStyleOverride right; right.textAlignment  = TextAlignment::Right;

	button.SetStyle(left);
	EXPECT_NEAR(PaintButtonTextX(button, backend), 0.0f, kEpsilon);

	button.SetStyle(center);
	EXPECT_NEAR(PaintButtonTextX(button, backend), 45.0f, kEpsilon);

	button.SetStyle(right);
	EXPECT_NEAR(PaintButtonTextX(button, backend), 90.0f, kEpsilon);

	// ③ 垂直恒居中（P7 三态不变）：取当前 Right 态的 y
	CommandBuffer commands;
	PaintContext ctx(commands, backend);
	button.Paint(ctx, 0, 0);
	const auto* t = std::get_if<DrawTextCommand>(&commands[2]);
	EXPECT_TRUE(t != nullptr);
	if (t) { EXPECT_NEAR(t->pos.y, 13.0f, kEpsilon); }
}

void Test30ButtonAlignmentOverride(){
	RecordingBackend backend;
	Button button("OK");
	button.SetSize(100, 40);

	// ① Override Right ⇒ 生效
	ButtonStyleOverride o; o.textAlignment = TextAlignment::Right;
	button.SetStyle(o);
	EXPECT_NEAR(PaintButtonTextX(button, backend), 90.0f, kEpsilon);

	// ② 再 ApplyTheme ⇒ **仍 Right**（StyleField D7：Override 不被主题覆盖）
	button.ApplyTheme(GetDefaultTheme());
	EXPECT_NEAR(PaintButtonTextX(button, backend), 90.0f, kEpsilon);

	// ③ 空 Override 结构不重置（Set 只处理显式字段）
	button.SetStyle(ButtonStyleOverride{});
	EXPECT_NEAR(PaintButtonTextX(button, backend), 90.0f, kEpsilon);
}

} // anonymous namespace

// ══════════════════════════════════════════════════════════════════════
// Phase 31 批二：T31-2 —— 行高的**下游布局行为**
// 判据（详设 §6 T31-2）：**只测 LineHeight() 返回值不足以证明布局正确**——
//   须覆盖「单行居中 / 多行步进 / totalHeight」三处的实际消费。
// ★ 装置用**确定性测量器**（行高可参数化）——把「消费者如何使用 LineHeight」
//   与「后端具体数值」解耦（后者由 T31-1 覆盖）。
// ══════════════════════════════════════════════════════════════════════

/// @brief 行高**可参数化**的确定性测量器（每码点宽 8；行高由构造参数定）
/// @details 与 `WrapMeasurer` 同构，唯一差别 = `LineHeight` 可注入
///          ⇒ 可断言「布局是否**跟随** LineHeight 变化」（而非恰好等于某个常数）
class ParamLineHeightMeasurer final : public RecordingBackend{
public:
	explicit ParamLineHeightMeasurer(float lineHeight) : m_lineHeight(lineHeight) {}

	Size MeasureText(const Font&, const std::string& text) override{
		// ★ 自有码点计数（与 WrapMeasurer 同模型：1 码点 = 8 宽；不依赖其他类的私有成员）
		return Size{ 8.0f * static_cast<float>(CountCodepoints(text)), m_lineHeight };
	}
	float LineHeight(const Font&) override{ return m_lineHeight; }

private:
	/// @brief UTF-8 码点计数（非续字节即为码点首字节——与 WrapMeasurer 同款）
	static std::size_t CountCodepoints(const std::string& s){
		std::size_t n = 0;
		for (std::size_t i = 0; i < s.size(); ++i){
			if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) { ++n; }
		}
		return n;
	}

	float m_lineHeight;
};

/// @brief 与 WrapProbe 同构、但测量器行高可参数化
struct ParamProbe{
	Application app;
	ParamLineHeightMeasurer* measurer = nullptr;
	Window* window = nullptr;
	Label* label = nullptr;

	ParamProbe(const char* title, int w, int h, float lineHeight){
		auto owned = std::make_unique<ParamLineHeightMeasurer>(lineHeight);
		measurer = owned.get();
		RenderServices services{ std::make_unique<GDIBackend>(), std::move(owned) };
		window = &app.Create(title, w, h, std::move(services));

		auto labelOwned = std::make_unique<Label>(std::string(""));
		label = labelOwned.get();
		window->GetRootWidget().AddChild(std::move(labelOwned));
	}
	~ParamProbe(){ window->Release(); }

	void PaintInto(CommandBuffer& commands){
		PaintContext ctx(commands, window->GetTextMeasurer());
		label->Paint(ctx, 0, 0);
	}

	[[nodiscard]] static std::vector<float> DrawnYs(const CommandBuffer& commands){
		std::vector<float> out;
		for (const auto& cmd : commands){
			if (const auto* text = std::get_if<DrawTextCommand>(&cmd)){
				out.push_back(text->pos.y);
			}
		}
		return out;
	}

	[[nodiscard]] static std::size_t DrawnCount(const CommandBuffer& commands){
		std::size_t n = 0;
		for (const auto& cmd : commands){
			if (std::holds_alternative<DrawTextCommand>(cmd)){ ++n; }
		}
		return n;
	}
};

// ── T31-2a：多行步进 == LineHeight（逐行 y 差 = 行高）──────────────────

void Test31LineHeightDrivesMultiLineStep()
{
	const float kLine = 24.0f;   // ★ 非 16——若布局硬编码 16，本用例必失败

	ParamProbe probe("ECDI_T31_2a", 200, 200, kLine);
	probe.label->SetSize(40, 200);
	probe.label->SetText(std::string("aaaa bbbb cccc dddd"));   // 4 词 ⇒ 每行 1 词（宽 32 ≤ 40）
	probe.label->SetWordWrap(true);

	CommandBuffer commands;
	probe.PaintInto(commands);

	const std::vector<float> ys = ParamProbe::DrawnYs(commands);
	EXPECT_TRUE(ys.size() >= 3);   // 至少 3 行

	// ★ 核心：相邻两行的 y 差 == LineHeight（逐行步进由行高决定）
	for (std::size_t i = 1; i < ys.size(); ++i)
	{
		EXPECT_NEAR(ys[i] - ys[i - 1], kLine, kEpsilon);
	}

	// ★ 整个块高 = 行数 × 行高（preferred 同源）
	const Size preferred = probe.label->GetPreferredSize();
	EXPECT_NEAR(preferred.height, kLine * static_cast<float>(ys.size()), kEpsilon);
}

// ══════════════════════════════════════════════════════════════════════
// 审计 H7（#65）：键盘 / 焦点通道与鼠标通道的可见 / 禁用语义对齐
// ══════════════════════════════════════════════════════════════════════
// ★ 缺陷：`CollectFocusables` 只判 `CanFocus()`（不查可见/禁用）、键盘派发不查 `IsEnabled`
//   ⇒ ① 一个 `SetVisible(false)` 的 TextBox 仍能被 Tab 聚焦并接受键入（用户看不见内容在变）；
//      ② 一个 `SetEnabled(false)` 的控件仍响应键盘。
//   ★ 而鼠标通道的 `Widget::HitTest:117-128` **两样都过滤** ⇒ 两通道语义不一致。
// ★ 修法（两处，单一真相源）：
//   ① `CollectFocusables`（Window.cpp 匿名 ns）——不可见 ⇒ 整棵子树跳过（与 HitTest 入口门控同）；
//      不可用 ⇒ 自身不收、子树仍可收（与 HitTest 只 return 自身同）。
//   ② `Application::FindFocusedWidget`（四个调用点的共同助手）——IsEnabled 门控收敛一处。
//   ⚠️ 只查 IsEnabled、不查 IsVisible：能成为焦点说明收集时可见；运行期被隐藏是「焦点悬空」，
//      属 §7.1 统一失效机制线（#59），不在本条范围。
// ★ 装置：真 `Application` + 真 `Window`（焦点语义挂在 Window 上，无窗口无法验证 Tab 导航）。
//   键盘事件经 **public** `Window::HandleKeyDown` 驱动（`FocusNext` 是 private，不为此提权）。

namespace {

/// @brief 键盘焦点探针：Application + Window + 一棵「按钮 / 文本框」混合树
struct KeyboardProbe {

	Application app;

	Window* window = nullptr;   ///< 非拥有（所有权归 Application）

	Button* a = nullptr;        ///< 第一个可聚焦控件（始终可见可用）
	Button* b = nullptr;        ///< 第二个可聚焦控件（始终可见可用）
	TextBox* box = nullptr;     ///< 第三个可聚焦控件（被隐藏 / 被禁用的被试）

	explicit KeyboardProbe(const char* title) {

		RenderServices services = CreateDefaultRenderServices();
		window = &app.Create(title, 400, 300, std::move(services));

		a = new Button("A");
		b = new Button("B");
		box = new TextBox();

		// 同一父下三个可聚焦控件 ⇒ 树前序 = a, b, box（Tab 的集合顺序）
		window->GetRootWidget().AddChild(std::unique_ptr<Button>(a));
		window->GetRootWidget().AddChild(std::unique_ptr<Button>(b));
		window->GetRootWidget().AddChild(std::unique_ptr<TextBox>(box));
	}

	~KeyboardProbe() { window->Release(); }

	/// @brief 按一次 Tab（正向导航一步）
	void PressTab() {
		window->HandleKeyDown(KeyDownEvent(window, KeyCode::Tab, KeyModifier::None));
	}

	/// @brief 按一个非 Tab 键（验证派发门控——目标控件若被禁用则不得收到）
	void PressKey(KeyCode code) {
		window->HandleKeyDown(KeyDownEvent(window, code, KeyModifier::None));
	}

	/// @brief 字符输入（经 Application 的公开 OnEvent 入口——与生产同路径）
	void TypeChar(char32_t cp) {
		app.OnEvent(CharInputEvent(window, cp));
	}
};

}   // namespace

// ── H7-①：不可见控件不进焦点集合（整棵子树跳过）────────────────────────
// 判据：box 隐藏后，Tab 序列只经 a → b → a ⇒ 永远不落在 box 上；
//       恢复可见 ⇒ box 重新进入序列（证明是可见性而非布局问题）。
void Test65FocusCollectionFiltersInvisible()
{
	KeyboardProbe probe("ECDI_H7a");

	// ① 全可见：a → b → box → a（三步一轮）
	probe.PressTab();
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.a);
	probe.PressTab();
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.b);
	probe.PressTab();
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.box);

	// ② 隐藏 box ⇒ Tab 不再落到它（一整轮都碰不到）
	probe.box->SetVisible(false);
	probe.PressTab();   // box → a
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.a);
	probe.PressTab();   // a → b
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.b);
	probe.PressTab();   // b → a（★ 修复前会到 box）
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.a);

	// ③ 恢复可见 ⇒ 重新进入序列（② 末态焦点在 a ⇒ 两步后才到 box）
	probe.box->SetVisible(true);
	probe.PressTab();   // a → b
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.b);
	probe.PressTab();   // b → box（★ 修复前 box 仍不在集合中，会回到 a）
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.box);
}

// ── H7-②：禁用控件不进焦点集合（子树仍可聚焦——与 HitTest 同）──────────
void Test65FocusCollectionFiltersDisabled()
{
	KeyboardProbe probe("ECDI_H7b");

	// ① 全可用：a → b → box
	probe.PressTab();
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.a);
	probe.PressTab();
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.b);
	probe.PressTab();
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.box);

	// ② 禁用 b ⇒ Tab 跳过它（b 自身不可聚焦）
	probe.b->SetEnabled(false);
	probe.PressTab();   // box → a
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.a);
	probe.PressTab();   // a → box（★ 修复前会停在被禁用的 b 上）
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.box);
	probe.PressTab();   // box → a
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.a);

	// ③ 恢复可用 ⇒ 重新进入序列
	probe.b->SetEnabled(true);
	probe.PressTab();
	EXPECT_TRUE(probe.window->GetFocusedWidget() == probe.b);
}

// ── H7-③：已聚焦控件被禁用 ⇒ 键盘派发被门控（字符入口不得再改内容）─────
// ★ 这是「用户可见错误行为」的直接判据：控件看着是禁用的，却仍响应键盘。
// ★★ 断言纪律（首版踩坑，如实记账）：**每个观察点只发一次输入**。
//   首版写「禁用后 TypeChar('y') → Backspace → Delete」再比对文本，结果未修代码下
//   **假绿**——多余的 `y` 被紧跟的 Backspace 删掉、`x` 恰好回到原位，两个错误相抵。
//   ⇒ 现在拆成三个**互不抵消**的独立观察点（字符 / 退格 / 删除各一条），
//     每条只发一次输入、立刻断言，任一条单独失效都会红。
void Test65DispatchSkipsDisabled()
{
	KeyboardProbe probe("ECDI_H7c");

	// ① 正对照：非禁用态下，字符与编辑键都能改内容（证明通路本身是通的）
	probe.window->SetFocusedWidget(probe.box);
	probe.TypeChar(U'x');
	EXPECT_TRUE(probe.box->GetText() == "x");       // ★ 字符进入

	// ② 禁用后**只发一个字符** ⇒ 不得进入（修复前会插入 y ⇒ 红）
	probe.box->SetEnabled(false);
	probe.TypeChar(U'y');
	EXPECT_TRUE(probe.box->GetText() == "x");       // ★ 未被 y 污染

	// ③ 禁用后**只发一个退格** ⇒ 不得删除（修复前会删成空串 ⇒ 红）
	probe.PressKey(KeyCode::Backspace);
	EXPECT_TRUE(probe.box->GetText() == "x");       // ★ 未被删除

	// ④ 禁用后**只发一个 Del**：把 caret 移到中间，使 Delete 有可删对象
	//    （`DeleteForward` 在 caret 处于末尾时本就是 no-op，不构成判据 ⇒ 必须先移 caret）
	probe.box->SetText("xy");               // 重建可达中间态（SetText 是程序调用，不经键盘门控）
	probe.window->SetFocusedWidget(probe.box);
	probe.PressKey(KeyCode::Home);          // Home 也是键盘路径——禁用态下应同样被门控
	probe.PressKey(KeyCode::Delete);
	// ⚠️ 上两条都被门控 ⇒ 文本与 caret 均不变（"xy" 保持不变即为通过）
	EXPECT_TRUE(probe.box->GetText() == "xy");

	// ⑤ 恢复可用 ⇒ 键盘通路恢复（证明 ②③④ 是禁用门控，不是事件链断了）
	probe.box->SetEnabled(true);
	probe.TypeChar(U'z');
	EXPECT_TRUE(probe.box->GetText().find('z') != std::string::npos);
}

// ══════════════════════════════════════════════════════════════════════
// 审计 #59 / H6：非拥有 Widget 指针的失效清理（摘树时统一注销）
// ══════════════════════════════════════════════════════════════════════
// ★ 缺陷：框架有三处非拥有 Widget 指针（Window 的焦点/捕获 + HoverTracker 的 hover），
//   而 `Widget::RemoveChild` 原只清 `m_parent` ⇒ 丢弃返回值即析构后三处全部悬垂。
//   三条 UAF 路径（审计原文）：① 焦点；② 捕获；③ hover。
// ★ 修法：`RemoveChild` 在**清除父指针之前**调 `Window::ForgetSubtree(该子树)`——
//   判据是「登记是否**落在子树内**」（含深层后代），且**一律不补发**回调。
// ★ 为什么必须"摘树时刻"注销：判据靠父链上溯；`m_parent = nullptr` 之后链断、
//   再也找不到所属 Window（`~Widget` 通知方案的根本障碍就在这）。
// ★ 本组装置：真 Application + Window（清理逻辑挂在 Window 上，纯 Widget 树测不到）。

namespace {

/// @brief 失效清理探针：真 Window + 可摘子树 + 可观测的 hover 目标
struct DetachProbe {

	Application app;

	Window* window = nullptr;   ///< 非拥有（所有权归 Application）

	/// @brief 可观测 hover 事件的控件（Enter/Leave 计数）
	struct Probe : public Widget {
		int enter = 0;
		int leave = 0;
		void OnMouseEnter() override { ++enter; }
		void OnMouseLeave() override { ++leave; }
	};

	explicit DetachProbe(const char* title) {
		RenderServices services = CreateDefaultRenderServices();
		window = &app.Create(title, 400, 300, std::move(services));
	}

	~DetachProbe() { window->Release(); }

	/// @brief 在父节点下挂一个探针子控件（返非拥有指针）
	Probe* AddProbe(Widget& parent) {
		auto w = std::make_unique<Probe>();
		w->SetSize(50, 20);
		Probe* raw = w.get();
		parent.AddChild(std::move(w));
		return raw;
	}
};

}   // namespace

// ── #59-①：焦点目标被摘树 ⇒ 登记清空 + **不补发** OnFocusLost ────────────
void Test59DetachClearsFocus()
{
	DetachProbe probe("ECDI_59_Focus");
	Widget& root = probe.window->GetRootWidget();

	DetachProbe::Probe* p = probe.AddProbe(root);
	probe.window->SetFocusedWidget(p);
	EXPECT_TRUE(probe.window->GetFocusedWidget() == p);

	// 摘树（**丢弃返回值**——审计点名的"最自然写法"；此处刻意持有到作用域结束以便观察）
	auto removed = root.RemoveChild(p);

	// ★ 修复前：登记仍指向已脱树的 p（并将在析构后悬垂）
	EXPECT_TRUE(probe.window->GetFocusedWidget() == nullptr);
}

// ── #59-②：捕获目标被摘树 ⇒ 登记清空 ─────────────────────────────────────
void Test59DetachClearsCapture()
{
	DetachProbe probe("ECDI_59_Capture");
	Widget& root = probe.window->GetRootWidget();

	DetachProbe::Probe* p = probe.AddProbe(root);
	probe.window->SetCaptureWidget(p);
	EXPECT_TRUE(probe.window->GetCaptureWidget() == p);

	auto removed = root.RemoveChild(p);

	EXPECT_TRUE(probe.window->GetCaptureWidget() == nullptr);
}

// ── #59-③：hover 目标被摘树 ⇒ 登记清空 + **不补发** OnMouseLeave（契约 C）──
// ★★ 断言纪律（首版假绿，如实记账）：**只断言「不补发 Leave」测不出本修复**——因为
//   「不补发」在修复前后**都成立**（`HoverTracker::Update` 本来就靠 `IsInTree` 判"脱树不 Leave"），
//   故首版这条用例在未修代码下**照样通过**（401 passed 里它是绿的）。
//   ⇒ 必须断言**正向事实**：登记被清空。判据取「登记为空的**可观测后果**」——
//     摘树后调 `UpdateHoverState(nullptr)`：① 登记已空 ⇒ 无任何回调；
//     ② 登记未清 ⇒ 走"正常离开"分支 ⇒ 会对**已脱树对象**补发 Leave（这正是缺陷的行为指纹）。
//   ⚠️ 为能在摘树后继续观察 p，本用例**持有** RemoveChild 的返回值（p 存活）；
//     悬垂（丢弃返回值）路径由 ①/② 两条用例覆盖。
void Test59DetachHoverNoLeave()
{
	DetachProbe probe("ECDI_59_Hover");
	Widget& root = probe.window->GetRootWidget();

	DetachProbe::Probe* p = probe.AddProbe(root);
	probe.window->UpdateHoverState(p);
	EXPECT_TRUE(p->enter == 1);      // 进入已派发
	EXPECT_TRUE(p->leave == 0);

	// 摘树但**持有**返回值 ⇒ p 存活（便于观察修复是否清了登记）
	auto removed = root.RemoveChild(p);

	// ★★ 判别式（首版假绿后重写，如实记账）：**「不补发 Leave」在修复前后两态相同**，
	//   所以拿它当判据等于没测——摘树后 p 已脱树，`HoverTracker::Update` 的
	//   `IsInTree(oldHover)` 对「登记仍指 p」与「登记已清空」**都返回 false**
	//   ⇒ 两条分支的表现完全一致（首版因此 401 passed 里它是绿的）。
	//   ⇒ 真正的差异在**把同一个指针重新挂回树上**之后：
	//      · 登记已清（修复后）⇒ `m_hoverWidget == nullptr != p` ⇒ **重新派发 Enter**；
	//      · 登记未清（修复前）⇒ `m_hoverWidget == p` ⇒ 命中"同目标短路"⇒ **不再派发**。
	//   这是唯一不依赖新增测试缝、且两态可区分的行为指纹。
	root.AddChild(std::move(removed));          // 重新挂回（同一指针）
	probe.window->UpdateHoverState(p);

	EXPECT_TRUE(p->enter == 2);   // ★ 修复前恒为 1（同目标短路吞掉重新进入）
	EXPECT_TRUE(p->leave == 0);   // 契约 C：脱树是异常失效，**不补发** Leave
}

// ── #59-④：**深层后代**被摘树 ⇒ 也要清（判据是"落在子树内"而非"等于子树根"）──
void Test59DetachDeepDescendant()
{
	DetachProbe probe("ECDI_59_Deep");
	Widget& root = probe.window->GetRootWidget();

	// 中间容器 → 叶控件（焦点/捕获挂在**叶**上，摘的是**容器**）
	auto container = std::make_unique<Widget>();
	Widget* containerRaw = container.get();
	root.AddChild(std::move(container));

	DetachProbe::Probe* leaf = probe.AddProbe(*containerRaw);
	probe.window->SetFocusedWidget(leaf);
	probe.window->SetCaptureWidget(leaf);
	probe.window->UpdateHoverState(leaf);

	// 摘**容器**（叶是其后代）——只比"等于子树根"的实现会漏掉这三条
	auto removed = root.RemoveChild(containerRaw);

	EXPECT_TRUE(probe.window->GetFocusedWidget() == nullptr);
	EXPECT_TRUE(probe.window->GetCaptureWidget() == nullptr);
	EXPECT_TRUE(leaf->leave == 0);   // 仍不补发
}

// ── #59-⑤：正常摘树**不得**误清无关登记（反向对照）──────────────────────
// ★ 防止「一律清空」的过度修复：摘 A 不能碰 B 的焦点/捕获/hover。
void Test59DetachDoesNotClearUnrelated()
{
	DetachProbe probe("ECDI_59_Unrelated");
	Widget& root = probe.window->GetRootWidget();

	DetachProbe::Probe* a = probe.AddProbe(root);
	DetachProbe::Probe* b = probe.AddProbe(root);

	probe.window->SetFocusedWidget(b);
	probe.window->SetCaptureWidget(b);
	probe.window->UpdateHoverState(b);

	root.RemoveChild(a);   // 摘**无关的** a

	EXPECT_TRUE(probe.window->GetFocusedWidget() == b);   // ★ b 的登记必须保留
	EXPECT_TRUE(probe.window->GetCaptureWidget() == b);
	EXPECT_TRUE(b->leave == 0);
	EXPECT_TRUE(b->enter == 1);
}

// ── T31-2b：单行垂直居中位置跟随 LineHeight ──────────────────────────
void Test31LineHeightDrivesSingleLineCenter()
{
	const float kLineA = 16.0f;
	const float kLineB = 40.0f;   // ★ 换行高 ⇒ 居中位置必须随之变化

	// 控件高 100、单行文本 ⇒ 居中 offset = (100 − 行高) / 2
	auto CenterYFor = [](const char* title, float lineHeight) -> float {
		ParamProbe probe(title, 200, 200, lineHeight);
		probe.label->SetSize(200, 100);
		probe.label->SetText(std::string("abc"));   // 单行（宽 24 < 200，不 wrap）
		probe.label->SetWordWrap(false);            // ★ 走非 wrap 路径（用 LineHeight 居中）

		CommandBuffer commands;
		probe.PaintInto(commands);
		const std::vector<float> ys = ParamProbe::DrawnYs(commands);
		EXPECT_EQ(ys.size(), static_cast<std::size_t>(1));
		return ys.empty() ? -1.0f : ys[0];
	};

	const float yA = CenterYFor("ECDI_T31_2b_a", kLineA);
	const float yB = CenterYFor("ECDI_T31_2b_b", kLineB);

	EXPECT_TRUE(yA >= 0.0f && yB >= 0.0f);
	// ★ 判据 = 两值之差 == (kLineB − kLineA) / 2
	//   推导：offsetY = (H − lineHeight) / 2 ⇒ 行高**更大** ⇒ offsetY **更小**（行顶上移）
	//   yA − yB = (H − kLineA)/2 − (H − kLineB)/2 = (kLineB − kLineA)/2 = (40 − 16)/2 = +12
	EXPECT_NEAR(yA - yB, (kLineB - kLineA) / 2.0f, kEpsilon);

	// 且与公式一致（y = (控件高 − 行高) / 2）
	EXPECT_NEAR(yA, (100.0f - kLineA) / 2.0f, kEpsilon);
	EXPECT_NEAR(yB, (100.0f - kLineB) / 2.0f, kEpsilon);
}

// ── T31-2c：空行占行高（totalHeight 含空行——D29-Ⅴ 与行高的交互）──────

void Test31LineHeightEmptyLineOccupies()
{
	const float kLine = 20.0f;

	ParamProbe probe("ECDI_T31_2c", 200, 200, kLine);
	probe.label->SetSize(200, 200);
	probe.label->SetText(std::string("A\n\nB"));   // 3 行（含 1 空行）
	probe.label->SetWordWrap(true);

	// totalHeight = 3 × 行高（空行**占行高**——D29-Ⅴ）
	const Size preferred = probe.label->GetPreferredSize();
	EXPECT_NEAR(preferred.height, 3.0f * kLine, kEpsilon);

	// DrawText 命令 = 2 条（空行零命令——C29-4）
	CommandBuffer commands;
	probe.PaintInto(commands);
	EXPECT_EQ(ParamProbe::DrawnCount(commands), static_cast<std::size_t>(2));

	// ★ 两条命令的 y 差 = 2 × 行高（跨过空行）
	const std::vector<float> ys = ParamProbe::DrawnYs(commands);
	EXPECT_EQ(ys.size(), static_cast<std::size_t>(2));
	if (ys.size() == 2)
	{
		EXPECT_NEAR(ys[1] - ys[0], 2.0f * kLine, kEpsilon);
	}
}

// ── Phase 38 T38-2：Label 侧红线——`BuildTextLayout` 输出逐位不变 ───────────────

/// T38-2：`startCp` / `cpCount` / `width` / `totalHeight` 逐字段等于改前常量，
///        新增的 `ownedEnd` 为「下一行起点」口径（编辑器专用——`Label` 的任何输出都不读它）
/// @note 期望值 = Phase 38 详设 §3.1 / §3.4 的脚本实算（同一 FakeTextMeasurer 口径：8 宽 / 16 行高）。
///       ★ 改前拿不到该函数（private 且无 `text` 参数）⇒ 常量由「一比一复刻 HEAD 引擎」的
///       `tools/phase38_wrap_probe.py` 产出（本 Phase 的样本表纪律：不得手推）。
///       ★ 六串覆盖：拉丁软断点 · 硬/软混排 · 超长词硬断 · 尾部空格串 · 尾部空行 · CJK+紧随空格。
void Test38WrapLayoutOutputUnchanged()
{
	TestableLabel label("");
	FakeTextMeasurer measurer;

	struct Line{ std::size_t start; std::size_t count; float width; std::size_t owned; };
	struct Case{ const char* text; float maxWidth; std::size_t n; Line lines[3]; };
	const Case cases[] = {
		// ① 拉丁软断点：分隔空格归前行（ownedEnd(0) == start(1) == 6）
		{ "ab cd ef",      48.0f, 2, { { 0, 5, 40.0f, 6 }, { 6, 2, 16.0f, 8 }, { 0, 0, 0.0f, 0 } } },
		// ② 硬行 + 软行混排（L1→L2 是 \n 缺口：ownedEnd + 1 == start）
		{ "ab cd \nef gh", 40.0f, 3, { { 0, 2, 16.0f, 3 }, { 3, 2, 16.0f, 6 }, { 7, 5, 40.0f, 12 } } },
		// ③ 超长词硬断（无软断点 ⇒ 按字断）
		{ "abcdefgh",      26.0f, 3, { { 0, 3, 24.0f, 3 }, { 3, 3, 24.0f, 6 }, { 6, 2, 16.0f, 8 } } },
		// ④ 尾部空格串：末行 ownedEnd == count（A-15 的边界等式②）
		{ "abc   ",        40.0f, 1, { { 0, 3, 24.0f, 6 }, { 0, 0, 0.0f, 0 }, { 0, 0, 0.0f, 0 } } },
		// ⑤ 尾部空行（"ab\n" ⇒ L1 空、占行高零绘制）
		{ "ab\n",          40.0f, 2, { { 0, 2, 16.0f, 2 }, { 3, 0, 0.0f, 3 }, { 0, 0, 0.0f, 0 } } },
		// ⑥ CJK 断点 + 紧随空格（A-15 的判别面：空格归前行 ⇒ ownedEnd 4 == 下一行 start 4）
		{ "一二三 四",      24.0f, 2, { { 0, 3, 24.0f, 4 }, { 4, 1, 8.0f, 5 }, { 0, 0, 0.0f, 0 } } },
	};

	for (const auto& c : cases)
	{
		const TestableLabel::TextLayout layout = label.BuildTextLayout(measurer, c.text, c.maxWidth);
		EXPECT_EQ(layout.lines.size(), c.n);
		EXPECT_NEAR(layout.totalHeight, static_cast<float>(c.n) * 16.0f, kEpsilon);
		const std::size_t check = (layout.lines.size() < c.n) ? layout.lines.size() : c.n;
		for (std::size_t i = 0; i < check; ++i)
		{
			EXPECT_EQ(layout.lines[i].startCp, c.lines[i].start);
			EXPECT_EQ(layout.lines[i].cpCount, c.lines[i].count);      // ★ 裁剪口径（红线② 的主体）
			EXPECT_NEAR(layout.lines[i].width, c.lines[i].width, kEpsilon);
			EXPECT_EQ(layout.lines[i].ownedEnd, c.lines[i].owned);     // ★ 归属口径（新字段）
		}
	}
}

namespace {

// ── ★ Phase 44 测试夹具与辅助定义 ──

/// @brief 带判别力的假测量器（P0-2 & N1-2：行高有差别，防投毒；实现真实 6 参与 4 参 FitText）
class StyledSpansFakeMeasurer : public TextMeasurer {
public:
	Size MeasureText(const Font& font, const std::string& text) override {
		float charW = 8.0f;
		if (font.weight >= 700) {
			charW = 10.0f; // 粗体字符 10px
		} else if (font.family == "Consolas") {
			charW = 9.0f;  // mono 字符 9px
		}
		std::size_t count = 0;
		for (std::size_t i = 0; i < text.size(); ++i) {
			if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
				++count;
			}
		}
		return Size{ static_cast<float>(count) * charW, LineHeight(font) };
	}

	/// @brief 行高判别力：常规体 16px，粗体 24px（若施工期错误取用 run 的最大行高，即刻飘红）
	float LineHeight(const Font& font) override {
		if (font.weight >= 700) {
			return 24.0f;
		}
		return 16.0f; // 基类/常规行高 16px
	}

	float Ascent(const Font& font) override {
		if (font.weight >= 700) {
			return 18.0f;
		}
		return 12.0f;
	}

	/// @brief 4 参真实重载
	TextFit FitText(const Font& font, const std::string& text, std::size_t startCp, float maxWidth) override {
		float charW = 8.0f;
		if (font.weight >= 700) {
			charW = 10.0f;
		} else if (font.family == "Consolas") {
			charW = 9.0f;
		}
		std::size_t totalCp = 0;
		for (std::size_t i = 0; i < text.size(); ++i) {
			if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) ++totalCp;
		}
		if (startCp >= totalCp || maxWidth <= 0.0f) {
			return TextFit{ 0, 0.0f };
		}
		std::size_t fitted = 0;
		float curW = 0.0f;
		while (startCp + fitted < totalCp && curW + charW <= maxWidth) {
			curW += charW;
			++fitted;
		}
		return TextFit{ fitted, curW };
	}

	/// @brief 6 参真实同源重载（守护 D40-G/J 契约）
	TextFit FitText(const Font& font, const std::string& text, std::size_t startCp,
	                float maxWidth, const std::vector<char32_t>& cps,
	                const std::vector<std::uint32_t>& byteOffsets) override {
		(void)cps;
		(void)byteOffsets;
		return FitText(font, text, startCp, maxWidth);
	}
};

/// @brief 计数探针 Measurer（供 T44-4 / I44-6 判定二次重绘零测量）
class CountingStyledMeasurer : public StyledSpansFakeMeasurer {
public:
	mutable std::size_t measureCalls = 0;

	Size MeasureText(const Font& font, const std::string& text) override {
		++measureCalls;
		return StyledSpansFakeMeasurer::MeasureText(font, text);
	}
};

/// @brief 可测 StyledLabel 夹具（N0-2：mutable 默认 Fake 消除 const 指针转换编译错误）
class TestableStyledLabel : public Label {
public:
	using Label::Label;
	using TextWidget::BuildTextLayout;
	using TextWidget::TextLayout;
	using TextWidget::TextLine;
	using TextWidget::LineBoxGuardActive;
	using TextWidget::EffectiveBottomOverhang;

	void SetMeasurer(TextMeasurer* m) { m_customMeasurer = m; }

protected:
	TextMeasurer* ResolveMeasurer() const override {
		return m_customMeasurer ? m_customMeasurer : &m_defaultFake;
	}

private:
	TextMeasurer* m_customMeasurer = nullptr;
	mutable StyledSpansFakeMeasurer m_defaultFake; // mutable 允许 const 方法返回 TextMeasurer*
};

// ── T44-1：段内三段混排测量与行高单源性（P0-2 & N1-2：行高有牙防投毒）──
void Test44StyledSpansMeasurement() {
	StyledSpansFakeMeasurer measurer;
	TestableStyledLabel label;
	label.SetMeasurer(&measurer);

	// "Hello World Consolas"
	// [0, 6) "Hello " = 常规体 (6 * 8 = 48px)
	// [6, 12) "World " = 粗体 700 (6 * 10 = 60px)
	// [12, 20) "Consolas" = mono "Consolas" (8 * 9 = 72px)
	std::vector<TextSpan> spans = {
		{ 6, 6, SpanStyle{ .weight = 700 } },
		{ 12, 8, SpanStyle{ .family = "Consolas" } }
	};
	label.SetStyledText("Hello World Consolas", spans);

	const Size pref = label.GetPreferredSize();
	const float expectedW = 6 * 8.0f + 6 * 10.0f + 8 * 9.0f; // 180.0f
	EXPECT_NEAR(pref.width, expectedW, kEpsilon);

	// ★★ #91（REQ-23）**契约破坏登记**：Phase 44 不变量 **I44-7 自本批作废**。
	//    旧口径「行高恒等于基字体行高、绝不受 span 污染」→ 新口径
	//    「行高 = max(LineHeight over 全部非空 run)」（`EffectiveLineBoxFont` 取 max Ascent、
	//    平手取 max LineHeight）。所以断言从硬编码 16.0f 改为**按 max 口径复算**。
	//    ⚠ 本假件的 24.0f 是**故意毒饵**（原注释：「若施工期错误取用 run 的最大行高，即刻飘红」），
	//      **不是真实行为**：96 DPI 实测（`.workbuddy/spike/p91/probe.cpp`）Noto Sans SC /
	//      Microsoft YaHei / Consolas / SimSun / Segoe UI 五族，weight 400↔700 与 italic 开闭
	//      的 `otmMac*` LineHeight **逐位不变**，只随 family 变；真实污染幅度上限 1px
	//      （YaHei@16 粗体 `tmDescent 4→5`）。⇒ 本条只验证「机制按 max 口径运转」，
	//      **不得**被读作「粗体会把行高抬高 50%」。
	const float hBase = measurer.LineHeight(Font{});
	const float hBold = measurer.LineHeight(Font{ 16.0f, "", 700 });
	const float hMono = measurer.LineHeight(Font{ 16.0f, "Consolas", 400 });
	const float expectedH = (std::max)({ hBase, hBold, hMono });
	EXPECT_NEAR(pref.height, expectedH, kEpsilon);

	TestableStyledLabel colorOnlyLabel;
	colorOnlyLabel.SetMeasurer(&measurer);
	colorOnlyLabel.SetStyledText("Hello World", {
		TextSpan{ 0, 5, SpanStyle{ .foreground = Color::Red() } }
	});
	EXPECT_NEAR(colorOnlyLabel.GetPreferredSize().height, measurer.LineHeight(Font{}), kEpsilon);
}

// ── T44-2：折行单调性、逐行结构与 CJK 禁则同构（P0-7 物理数值严密对齐）──
void Test44StyledSpansWrap() {
	StyledSpansFakeMeasurer measurer;
	TestableStyledLabel label;
	label.SetMeasurer(&measurer);

	// 文本 = "AA BBBB CC" (AA=16, 空格=8, BBBB=40, 空格=8, CC=16)
	std::vector<TextSpan> spans = {
		{ 3, 4, SpanStyle{ .weight = 700 } } // "BBBB" 为粗体
	};
	label.SetStyledText("AA BBBB CC", spans);

	// 可用宽 limit = 50.0f（严密数值算例：首行放不下 BBBB，次行放得下 BBBB 但放不下 CC）
	const auto layout = label.BuildTextLayout(measurer, "AA BBBB CC", 50.0f);

	EXPECT_EQ(layout.lines.size(), static_cast<std::size_t>(3));
	if (layout.lines.size() < 3) return;

	// Line 0: "AA" (回退掉空格，width=16.0f, ownedEnd=3 含空格)
	EXPECT_EQ(layout.lines[0].startCp, static_cast<std::size_t>(0));
	EXPECT_EQ(layout.lines[0].cpCount, static_cast<std::size_t>(2));
	EXPECT_NEAR(layout.lines[0].width, 16.0f, kEpsilon);
	EXPECT_EQ(layout.lines[0].ownedEnd, static_cast<std::size_t>(3));
	EXPECT_EQ(layout.lines[0].runs.size(), static_cast<std::size_t>(1));
	if (!layout.lines[0].runs.empty()) {
		EXPECT_EQ(layout.lines[0].runs[0].font.weight, static_cast<std::uint16_t>(400));
	}

	// Line 1: "BBBB" (粗体 40px，ownedEnd=8 含空格)
	EXPECT_EQ(layout.lines[1].startCp, static_cast<std::size_t>(3));
	EXPECT_EQ(layout.lines[1].cpCount, static_cast<std::size_t>(4));
	EXPECT_NEAR(layout.lines[1].width, 40.0f, kEpsilon);
	EXPECT_EQ(layout.lines[1].ownedEnd, static_cast<std::size_t>(8));
	EXPECT_EQ(layout.lines[1].runs.size(), static_cast<std::size_t>(1));
	if (!layout.lines[1].runs.empty()) {
		EXPECT_EQ(layout.lines[1].runs[0].font.weight, static_cast<std::uint16_t>(700));
	}

	// Line 2: "CC" (width=16.0f, ownedEnd=10)
	EXPECT_EQ(layout.lines[2].startCp, static_cast<std::size_t>(8));
	EXPECT_EQ(layout.lines[2].cpCount, static_cast<std::size_t>(2));
	EXPECT_NEAR(layout.lines[2].width, 16.0f, kEpsilon);

	// CJK 标点行首禁则悬挂同构断言：文本 "一二。" 设置粗体后 limit=24px 时标点悬挂不单独起行
	label.SetStyledText("一二。", { { 0, 2, SpanStyle{ .weight = 700 } } });
	const auto cjkLayout = label.BuildTextLayout(measurer, "一二。", 24.0f);
	EXPECT_EQ(cjkLayout.lines.size(), static_cast<std::size_t>(1));
	if (!cjkLayout.lines.empty()) {
		EXPECT_EQ(cjkLayout.lines[0].cpCount, static_cast<std::size_t>(3));
	}
}

// ── T44-3：命令流逐 run 原样发射与累积贴合（P0 宏规范对齐）──
void Test44StyledSpansCommandStream() {
	RecordingBackend backend;
	CommandBuffer commands;
	PaintContext ctx(commands, backend);

	Label label;
	label.SetPosition(10, 20);
	label.SetSize(200, 50);
	std::vector<TextSpan> spans = {
		{ 3, 3, SpanStyle{ .weight = 700, .foreground = Color::Red() } }
	};
	label.SetStyledText("ABCDEF", spans);
	label.Paint(ctx, 0, 0);

	std::vector<DrawTextCommand> textCmds;
	for (const auto& cmd : commands) {
		if (std::holds_alternative<DrawTextCommand>(cmd)) {
			textCmds.push_back(std::get<DrawTextCommand>(cmd));
		}
	}

	EXPECT_EQ(textCmds.size(), static_cast<std::size_t>(2));
	if (textCmds.size() < 2) return;

	EXPECT_EQ(textCmds[0].text, "ABC");
	EXPECT_EQ(textCmds[0].font.weight, static_cast<std::uint16_t>(400));
	EXPECT_EQ(textCmds[1].text, "DEF");
	EXPECT_EQ(textCmds[1].font.weight, static_cast<std::uint16_t>(700));
	EXPECT_EQ(textCmds[1].color, Color::Red());

	// 坐标贴合断言
	EXPECT_NEAR(textCmds[1].pos.y, textCmds[0].pos.y, kEpsilon);
	EXPECT_TRUE(textCmds[1].pos.x > textCmds[0].pos.x);
}

// ── T44-4：#85 三臂、计数探针与 "éab" 单 run 钳制（P0-4 闭合）──
void Test44StyledSpansArmTransitions() {
	CountingStyledMeasurer measurer;
	TestableStyledLabel label;
	label.SetMeasurer(&measurer);

	std::vector<TextSpan> spans = { { 0, 3, SpanStyle{ .weight = 700 } } };
	label.SetStyledText("ABCDEF", spans);

	// 第一次绘制：触发测量并填充缓存
	CommandBuffer cmd1;
	PaintContext ctx1(cmd1, measurer);
	label.Paint(ctx1, 0, 0);
	const std::size_t initialMeasures = measurer.measureCalls;

	// Arm B: 相同文本调用 SetText，样式保持激活，且二次重绘 0 次额外测量
	label.SetText("ABCDEF");
	CommandBuffer cmdB;
	PaintContext ctxB(cmdB, measurer);
	label.Paint(ctxB, 0, 0);
	EXPECT_EQ(measurer.measureCalls, initialMeasures);

	// Arm A: 不同文本调用 SetText，样式失活，回退为单命令纯文本
	label.SetText("XYZUVW");
	CommandBuffer cmdA;
	PaintContext ctxA(cmdA, measurer);
	label.Paint(ctxA, 0, 0);
	int textCmdsA = 0;
	for (const auto& c : cmdA) if (std::holds_alternative<DrawTextCommand>(c)) ++textCmdsA;
	EXPECT_EQ(textCmdsA, 1);

	// Arm C: 换回原文本，样式门控可逆重新激活
	label.SetText("ABCDEF");
	CommandBuffer cmdC;
	PaintContext ctxC(cmdC, measurer);
	label.Paint(ctxC, 0, 0);
	int textCmdsC = 0;
	for (const auto& c : cmdC) if (std::holds_alternative<DrawTextCommand>(c)) ++textCmdsC;
	EXPECT_EQ(textCmdsC, 2);

	// 显式清空：永久清除
	label.SetStyledText("ABCDEF", {});
	CommandBuffer cmdClear;
	PaintContext ctxClear(cmdClear, measurer);
	label.Paint(ctxClear, 0, 0);
	int textCmdsClear = 0;
	for (const auto& c : cmdClear) if (std::holds_alternative<DrawTextCommand>(c)) ++textCmdsClear;
	EXPECT_EQ(textCmdsClear, 1);

	// 同字节长异码点数钳制（"abcd" 4B/4cp -> "éab" 4B/3cp）
	// span 请求 [0, 10) 必须钳制到 [0, 3) 码点空间，产出单一加粗 run
	label.SetStyledText("éab", { { 0, 10, SpanStyle{ .weight = 700 } } });
	CommandBuffer cmdEab;
	PaintContext ctxEab(cmdEab, measurer);
	label.Paint(ctxEab, 0, 0);
	std::vector<DrawTextCommand> eabCmds;
	for (const auto& c : cmdEab) {
		if (const auto* tc = std::get_if<DrawTextCommand>(&c)) {
			eabCmds.push_back(*tc);
		}
	}
	EXPECT_EQ(eabCmds.size(), static_cast<std::size_t>(1));
	if (!eabCmds.empty()) {
		EXPECT_EQ(eabCmds[0].text, "éab");
		EXPECT_EQ(eabCmds[0].font.weight, static_cast<std::uint16_t>(700));
	}
}

// ── T44-5：脏边界、Emoji、Surrogate 与非法字节容错（P0 宏规范对齐）──
void Test44StyledSpansDirtyBoundaries() {
	TestableStyledLabel label;
	// "A😀B" (A=1B, 😀=4B, B=1B)
	std::vector<TextSpan> spans = {
		{ 1, 1, SpanStyle{ .weight = 700 } }, // 刚好覆盖 emoji 单码点
		{ 10, 5, SpanStyle{ .family = "Consolas" } } // 越界 span 自动被剔除
	};
	label.SetStyledText("A\xF0\x9F\x98\x80" "B", spans);

	RecordingBackend backend;
	CommandBuffer commands;
	PaintContext ctx(commands, backend);
	label.Paint(ctx, 0, 0);

	int drawCount = 0;
	for (const auto& cmd : commands) {
		if (std::holds_alternative<DrawTextCommand>(cmd)) {
			++drawCount;
		}
	}
	EXPECT_TRUE(drawCount >= 2);

	// 非法 UTF-8 与 Surrogate 截断字节容错验证（绝不崩溃）
	label.SetStyledText("Bad\xFF\xFE\xED\xA0\x80" "End", { { 0, 20, SpanStyle{ .weight = 700 } } });
	CommandBuffer cmdBad;
	PaintContext ctxBad(cmdBad, backend);
	label.Paint(ctxBad, 0, 0); // 正常返回，无未捕获异常
}

// ── T44-6：零 spans 路径与既有纯文本逐字段位等价（C44-1 守护）──
void Test44StyledSpansZeroSpansBaseline() {
	RecordingBackend backend;

	CommandBuffer baseCmds;
	PaintContext baseCtx(baseCmds, backend);
	Label baseLabel("Bit Identical Text");
	baseLabel.SetPosition(10, 10);
	baseLabel.SetSize(200, 40);
	baseLabel.Paint(baseCtx, 0, 0);

	CommandBuffer styledCmds;
	PaintContext styledCtx(styledCmds, backend);
	Label styledLabel;
	styledLabel.SetPosition(10, 10);
	styledLabel.SetSize(200, 40);
	styledLabel.SetStyledText("Bit Identical Text", {}); // 空 spans
	styledLabel.Paint(styledCtx, 0, 0);

	EXPECT_EQ(styledCmds.size(), baseCmds.size());
	if (styledCmds.size() != baseCmds.size()) return;

	for (std::size_t i = 0; i < baseCmds.size(); ++i) {
		EXPECT_EQ(styledCmds[i].index(), baseCmds[i].index());
		if (const auto* bCmd = std::get_if<DrawTextCommand>(&baseCmds[i])) {
			const auto* sCmd = std::get_if<DrawTextCommand>(&styledCmds[i]);
			EXPECT_TRUE(sCmd != nullptr);
			if (sCmd) {
				EXPECT_NEAR(sCmd->pos.x, bCmd->pos.x, kEpsilon);
				EXPECT_NEAR(sCmd->pos.y, bCmd->pos.y, kEpsilon);
				EXPECT_EQ(sCmd->text, bCmd->text);
				EXPECT_EQ(sCmd->color, bCmd->color);
				EXPECT_NEAR(sCmd->font.size, bCmd->font.size, kEpsilon);
				EXPECT_EQ(sCmd->font.family, bCmd->font.family);
				EXPECT_EQ(sCmd->font.weight, bCmd->font.weight);
			}
		}
	}
}

// ── T44-7：多段 gap 补洞结构切片验证（P0 宏规范对齐）──
void Test44StyledSpansGapFill() {
	StyledSpansFakeMeasurer measurer;
	TestableStyledLabel label;
	label.SetMeasurer(&measurer);

	// "0123456789AB" 总长 12
	// spans: [2, 4) 粗体, [7, 9) mono
	// 期望 runs: [0, 2) 基色, [2, 4) 粗体, [4, 7) 基色, [7, 9) mono, [9, 12) 基色
	std::vector<TextSpan> spans = {
		{ 2, 2, SpanStyle{ .weight = 700 } },
		{ 7, 2, SpanStyle{ .family = "Consolas" } }
	};
	label.SetStyledText("0123456789AB", spans);

	const auto layout = label.BuildTextLayout(measurer, "0123456789AB", 500.0f);
	EXPECT_EQ(layout.lines.size(), static_cast<std::size_t>(1));
	if (layout.lines.empty()) return;

	const auto& runs = layout.lines[0].runs;
	EXPECT_EQ(runs.size(), static_cast<std::size_t>(5));
	if (runs.size() < 5) return;

	// Run 0: [0, 2)
	EXPECT_EQ(runs[0].startCp, static_cast<std::size_t>(0));
	EXPECT_EQ(runs[0].cpCount, static_cast<std::size_t>(2));
	EXPECT_EQ(runs[0].font.weight, static_cast<std::uint16_t>(400));

	// Run 1: [2, 4)
	EXPECT_EQ(runs[1].startCp, static_cast<std::size_t>(2));
	EXPECT_EQ(runs[1].cpCount, static_cast<std::size_t>(2));
	EXPECT_EQ(runs[1].font.weight, static_cast<std::uint16_t>(700));

	// Run 2: [4, 7)
	EXPECT_EQ(runs[2].startCp, static_cast<std::size_t>(4));
	EXPECT_EQ(runs[2].cpCount, static_cast<std::size_t>(3));

	// Run 3: [7, 9)
	EXPECT_EQ(runs[3].startCp, static_cast<std::size_t>(7));
	EXPECT_EQ(runs[3].cpCount, static_cast<std::size_t>(2));
	EXPECT_EQ(runs[3].font.family, "Consolas");

	// Run 4: [9, 12)
	EXPECT_EQ(runs[4].startCp, static_cast<std::size_t>(9));
	EXPECT_EQ(runs[4].cpCount, static_cast<std::size_t>(3));
}

// ── T44-8：跨字体/字重命令发射属性分立（P0 宏规范对齐）──
void Test44StyledSpansDifferentFonts() {
	RecordingBackend backend;
	CommandBuffer commands;
	PaintContext ctx(commands, backend);

	Label label;
	label.SetStyledText("PlainBold", { { 5, 4, SpanStyle{ .weight = 700 } } });
	label.Paint(ctx, 0, 0);

	std::vector<DrawTextCommand> textCmds;
	for (const auto& c : commands) {
		if (const auto* tc = std::get_if<DrawTextCommand>(&c)) {
			textCmds.push_back(*tc);
		}
	}

	EXPECT_EQ(textCmds.size(), static_cast<std::size_t>(2));
	if (textCmds.size() < 2) return;

	EXPECT_NE(textCmds[0].font.weight, textCmds[1].font.weight);
	EXPECT_EQ(textCmds[0].font.weight, static_cast<std::uint16_t>(400));
	EXPECT_EQ(textCmds[1].font.weight, static_cast<std::uint16_t>(700));
}

// ── T44-9：字体度量健全性校验（从两链一致性载体撤出并更名，P1-1）──
void Test44StyledSpansFontMetricsSanity() {
	auto engine = std::make_unique<FontEngine>();
	engine->SetDpi(96);
	engine->SetFontSource(std::make_unique<Win32FontSource>());
	const Font regFont{ 14.0f, "Segoe UI", 400 };
	const Font boldFont{ 14.0f, "Segoe UI", 700 };

	const float h1 = engine->LineHeight(regFont);
	const float h2 = engine->LineHeight(boldFont);

	EXPECT_TRUE(h1 > 0.0f);
	EXPECT_TRUE(h2 > 0.0f);
	if (h1 <= 0.0f || h2 <= 0.0f) return;

	EXPECT_NEAR(h1, h2, kEpsilon);
}

// ── T44-11：基线数值探针（P0 宏规范对齐，Ascent 有牙守卫）──
void Test44StyledSpansBaselineProbe() {
	auto engine = std::make_unique<FontEngine>();
	engine->SetDpi(96);
	engine->SetFontSource(std::make_unique<Win32FontSource>());
	const Font segoeReg{ 20.0f, "Segoe UI", 400 };
	const Font segoeBold{ 20.0f, "Segoe UI", 700 };
	const Font consolasReg{ 20.0f, "Consolas", 400 };

	const float aReg = engine->Ascent(segoeReg);
	const float aBold = engine->Ascent(segoeBold);
	const float aMono = engine->Ascent(consolasReg);

	// 守卫断言：Ascent 缺失时返回 0.0f，非真即判失败
	EXPECT_TRUE(aReg > 0.0f);
	EXPECT_TRUE(aBold > 0.0f);
	EXPECT_TRUE(aMono > 0.0f);
	if (aReg <= 0.0f || aBold <= 0.0f || aMono <= 0.0f) return;

	// 同族断言：基线 0 偏差
	EXPECT_NEAR(aReg, aBold, kEpsilon);

	// 跨族反证：断言偏差存在并记录（~7px 偏置）
	EXPECT_TRUE(std::abs(aReg - aMono) > 0.0f);
}

// ── T45-5：等价护栏双相（HEAD 录制字面量 + 进程内全 SpanStyle{} 等价 + 负对照）──
// ★ 2026-11-11：float 字段改为 `HexFloat()` 归一后的最简形式（原为 MSVC `%a` 的满位写法）。
//   数值与录制时**逐位相同**，只是去掉了无信息的尾随零 —— 归一化把两个字面量机械对上：
//   `0x1.4000000000000p+3` → `0x1.4p+3`，故这不是重新锚定，而是同一事实的等价改写。
static constexpr const char* kGoldenZeroSpan =
    "0x1.4p+3|0x1.3p+5|0x1.cp+3||400|0x0p+0|0x0p+0|0x0p+0|0x1p+0|Hello World\n";

static constexpr const char* kGoldenPhase44Spans =
    "0x1.4p+3|0x1.3p+5|0x1.cp+3|Segoe UI|700|0x1p+0|0x0p+0|0x0p+0|0x1p+0|Hello\n"
    "0x1.4p+4|0x1.3p+5|0x1.cp+3||400|0x0p+0|0x0p+0|0x0p+0|0x1p+0| \n"
    "0x1.ep+4|0x1.3p+5|0x1.cp+3|Consolas|400|0x0p+0|0x0p+0|0x1p+0|0x1p+0|World\n";

static std::string EscapeGoldenString(const std::string& s) {
    std::string res;
    res.reserve(s.size());
    for (char c : s) {
        if (c == '\\') { res += "\\\\"; }
        else if (c == '|') { res += "\\|"; }
        else if (c == '\n') { res += "\\n"; }
        else { res += c; }
    }
    return res;
}

// ── 跨 CRT 的 `%a` 归一（2026-11-11）────────────────────────────────
// MSVC 的 `%a` 把尾数补满 13 位十六进制（`0x1.4000000000000p+3`），mingw-w64 打最简形式
// （`0x1.4p+3`）——同一个 float 两种字面量，逐字节比较必然全字段不等（MinGW 单链红）。
// 去尾随零是**无损**归一：13 hex = 52 bit = double 尾数全宽，两者都精确；
// 归一后四条链产出同一字符串，golden 不再绑定某一套 CRT 的 printf 实现。
static std::string HexFloat(float value) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%a", static_cast<double>(value));
    std::string s(buf);
    const std::size_t dot = s.find('.');
    const std::size_t p = s.find('p');
    // ★ 只剥**小数点之后**的尾随零：无小数点（`0x1p+0` / `0x0p+0`）原样返回，
    //   否则会把 `0x0p+0` 削成 `0xp+0`（整数部分那个 0 是有效数字）。
    if (dot != std::string::npos && p != std::string::npos && dot < p) {
        std::size_t end = p;
        while (end > dot + 1 && s[end - 1] == '0') { --end; }
        if (end == dot + 1) { --end; }   // 尾数全零 ⇒ 连小数点一起去掉（`0x0.000…` → `0x0`）
        s.erase(end, p - end);
    }
    return s;
}

static std::string DumpDrawTextCommands(const CommandBuffer& cmds) {
    std::string out;
    for (const auto& cmd : cmds) {
        if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) {
            out += HexFloat(tc->pos.x) + "|" + HexFloat(tc->pos.y) + "|" + HexFloat(tc->font.size) + "|" + EscapeGoldenString(tc->font.family) + "|" + std::to_string(tc->font.weight) + "|";
            if (tc->font.italic) {
                out += "italic=1|";
            }
            out += HexFloat(tc->color.r) + "|" + HexFloat(tc->color.g) + "|" + HexFloat(tc->color.b) + "|" + HexFloat(tc->color.a) + "|" + EscapeGoldenString(tc->text) + "\n";
        }
    }
    return out;
}

void Test45StyledSpansGoldenSnapshot() {
    RecordingBackend backend;

    // ① 零 span 黄金相（逐位与 HEAD 基线字面量一致）
    CommandBuffer cmdsZero;
    PaintContext ctxZero(cmdsZero, backend);
    Label labelZero;
    labelZero.SetPosition(10, 20);
    labelZero.SetSize(200, 50);
    labelZero.SetStyledText("Hello World", {});
    labelZero.Paint(ctxZero, 0, 0);

    const std::string dumpZero = DumpDrawTextCommands(cmdsZero);
    EXPECT_EQ(dumpZero, std::string(kGoldenZeroSpan));

    // ② Phase 44 样式 span 黄金相（weight/family/color，逐位与 HEAD 基线字面量一致）
    CommandBuffer cmdsP44;
    PaintContext ctxP44(cmdsP44, backend);
    Label labelP44;
    labelP44.SetPosition(10, 20);
    labelP44.SetSize(200, 50);
    std::vector<TextSpan> spansP44 = {
        { 0, 5, SpanStyle{ .family = "Segoe UI", .weight = 700, .foreground = Color::Red() } },
        { 6, 5, SpanStyle{ .family = "Consolas", .weight = 400, .foreground = Color::Blue() } }
    };
    labelP44.SetStyledText("Hello World", spansP44);
    labelP44.Paint(ctxP44, 0, 0);

    const std::string dumpP44 = DumpDrawTextCommands(cmdsP44);
    EXPECT_EQ(dumpP44, std::string(kGoldenPhase44Spans));

    // ③ 进程内等价相（零 spans ≡ 全 SpanStyle{} 的 span，命令流逐位相等）
    CommandBuffer cmdsDefaultSpan;
    PaintContext ctxDefaultSpan(cmdsDefaultSpan, backend);
    Label labelDefaultSpan;
    labelDefaultSpan.SetPosition(10, 20);
    labelDefaultSpan.SetSize(200, 50);
    labelDefaultSpan.SetStyledText("Hello World", { { 0, 11, SpanStyle{} } });
    labelDefaultSpan.Paint(ctxDefaultSpan, 0, 0);

    const std::string dumpDefaultSpan = DumpDrawTextCommands(cmdsDefaultSpan);
    EXPECT_EQ(dumpDefaultSpan, dumpZero);

    // ④ 负对照（样式变更时必不等于旧黄金字面量）
    CommandBuffer cmdsNeg;
    PaintContext ctxNeg(cmdsNeg, backend);
    Label labelNeg;
    labelNeg.SetPosition(10, 20);
    labelNeg.SetSize(200, 50);
    std::vector<TextSpan> spansNeg = {
        { 0, 5, SpanStyle{ .family = "Segoe UI", .weight = 700, .foreground = Color::Green() } },
        { 6, 5, SpanStyle{ .family = "Consolas", .weight = 400, .foreground = Color::Blue() } }
    };
    labelNeg.SetStyledText("Hello World", spansNeg);
    labelNeg.Paint(ctxNeg, 0, 0);

    const std::string dumpNeg = DumpDrawTextCommands(cmdsNeg);
    EXPECT_TRUE(dumpNeg != std::string(kGoldenPhase44Spans));
}

// ── T45-1：斜体 run 命令流（每 run 恰一条 DrawText / font.italic 严格匹配 / x 累积同源 / C45-2 空相）──
void Test45ItalicRunCommandStream() {
    RecordingBackend backend;
    CommandBuffer cmds;
    PaintContext ctx(cmds, backend);

    Label label;
    label.SetPosition(10, 20);
    label.SetSize(200, 50);

    // [0, 5) Segoe UI Italic; [6, 5) Consolas Regular (italic=false)
    std::vector<TextSpan> spans = {
        { 0, 5, SpanStyle{ .family = "Segoe UI", .weight = 400, .italic = true } },
        { 6, 5, SpanStyle{ .family = "Consolas", .weight = 400, .italic = false } }
    };
    label.SetStyledText("Hello World", spans);
    label.Paint(ctx, 0, 0);

    std::vector<const DrawTextCommand*> textCmds;
    for (const auto& cmd : cmds) {
        if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) {
            textCmds.push_back(tc);
        }
    }

    EXPECT_EQ(textCmds.size(), 3u);
    if (textCmds.size() == 3u) {
        EXPECT_EQ(textCmds[0]->text, "Hello");
        EXPECT_TRUE(textCmds[0]->font.italic);

        EXPECT_EQ(textCmds[1]->text, " ");
        EXPECT_FALSE(textCmds[1]->font.italic);

        EXPECT_EQ(textCmds[2]->text, "World");
        EXPECT_FALSE(textCmds[2]->font.italic);

        // x 累积同源（C44-2 继承）
        EXPECT_TRUE(textCmds[1]->pos.x > textCmds[0]->pos.x);
        EXPECT_TRUE(textCmds[2]->pos.x > textCmds[1]->pos.x);
    }

    // C45-2 相：未显式置 italic 的 span，font.italic 恒为 false
    CommandBuffer cmdsDefault;
    PaintContext ctxDefault(cmdsDefault, backend);
    Label labelDefault;
    labelDefault.SetPosition(10, 20);
    labelDefault.SetSize(200, 50);
    labelDefault.SetStyledText("Hello World", {
        { 0, 5, SpanStyle{ .family = "Segoe UI", .weight = 700 } }
    });
    labelDefault.Paint(ctxDefault, 0, 0);

    for (const auto& cmd : cmdsDefault) {
        if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) {
            EXPECT_FALSE(tc->font.italic);
        }
    }
}

// ── T45-6：负对照①（禁用/回退 italic 覆盖 ⇒ 恰好 T45-1 italic 断言不匹配，证明非假绿）──
void Test45NegativeControlItalicMaterialization() {
    RecordingBackend backend;
    CommandBuffer cmds;
    PaintContext ctx(cmds, backend);

    Label label;
    label.SetPosition(10, 20);
    label.SetSize(200, 50);

    // 回退 italic 覆盖：span[0] 将 italic 置回 false
    std::vector<TextSpan> spans = {
        { 0, 5, SpanStyle{ .family = "Segoe UI", .weight = 400, .italic = false } },
        { 6, 5, SpanStyle{ .family = "Consolas", .weight = 400, .italic = false } }
    };
    label.SetStyledText("Hello World", spans);
    label.Paint(ctx, 0, 0);

    std::vector<const DrawTextCommand*> textCmds;
    for (const auto& cmd : cmds) {
        if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) {
            textCmds.push_back(tc);
        }
    }

    EXPECT_EQ(textCmds.size(), 3u);
    if (textCmds.size() == 3u) {
        EXPECT_FALSE(textCmds[0]->font.italic);
    }
}

// ── 批 2 专用假件：FontSizeScaledMeasurer ──
class FontSizeScaledMeasurer : public RecordingBackend {
public:
    Size MeasureText(const Font& f, const std::string& text) override {
        size_t count = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
                ++count;
        }
        return Size{ static_cast<float>(count) * f.size * 0.5f, f.size * 1.2f };
    }
    float LineHeight(const Font& f) override { return f.size * 1.2f; }
    float Ascent(const Font& f) override { return f.size * 0.8f; }
};

// ── 批 2 专用假件：CrossFamilyMeasurer ──
class CrossFamilyMeasurer : public RecordingBackend {
public:
    Size MeasureText(const Font& f, const std::string& text) override {
        size_t count = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
                ++count;
        }
        return Size{ static_cast<float>(count) * 10.0f, LineHeight(f) };
    }
    float LineHeight(const Font& f) override {
        if (f.family == "BoxFamily") return 25.0f;
        if (f.family == "RunFamily") return 40.0f;
        return 16.0f;
    }
    float Ascent(const Font& f) override {
        if (f.family == "BoxFamily") return 25.0f;
        if (f.family == "RunFamily") return 20.0f;
        return 12.0f;
    }
};

class ScaledMeasurerTextBox : public TextBox {
public:
    explicit ScaledMeasurerTextBox(TextMeasurer* m) : m_customMeasurer(m) {}
    using TextBox::TextBox;
    void SetCustomMeasurer(TextMeasurer* m) { m_customMeasurer = m; }
protected:
    TextMeasurer* ResolveMeasurer() const override {
        if (m_customMeasurer) return m_customMeasurer;
        return TextBox::ResolveMeasurer();
    }
private:
    TextMeasurer* m_customMeasurer = nullptr;
};

class TestFracMeasurer : public TextMeasurer {
public:
    Size MeasureText(const Font&, const std::string& text) override {
        size_t count = 0;
        for (size_t i = 0; i < text.size(); ++i)
            if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
                ++count;
        return Size{ static_cast<float>(count) * 8.0f, 19.2f };
    }
    float LineHeight(const Font&) override { return 19.2f; }
    float Ascent(const Font&) override { return 15.0f; }
};

// ── T45-3：行框多相测试 ──
void Test45StyledSpansLineBoxMultiPhase() {
    FontSizeScaledMeasurer scaledMeasurer;

    // ① 同高相：无 size 覆盖 ⇒ totalHeight 与 Phase 44 逐位（lineHeight * lines.size()）
    {
        TestableStyledLabel label;
        label.SetSize(100.0f, 100.0f);
        label.SetWordWrap(true);
        const Font baseFont{ 10.0f, "Family", 400 };
        label.SetFont(baseFont);
        label.SetStyledText("Line1\nLine2", {
            TextSpan{ 0, 5, SpanStyle{ .weight = 700 } }
        });
        auto layout = label.BuildTextLayout(scaledMeasurer, "Line1\nLine2", 100.0f);
        EXPECT_EQ(layout.lines.size(), 2u);
        const float baseLh = scaledMeasurer.LineHeight(baseFont);
        EXPECT_NEAR(layout.totalHeight, baseLh * 2.0f, kEpsilon);
    }

    // ② 归属相：大字号 run 在第二行 ⇒ 首行行高同涨（块级统一）
    {
        TestableStyledLabel label;
        label.SetSize(100.0f, 100.0f);
        label.SetWordWrap(true);
        label.SetFont(Font{ 10.0f, "Family", 400 });
        label.SetStyledText("Line1\nLine2", {
            TextSpan{ 6, 5, SpanStyle{ .size = 20.0f } }
        });
        auto layout = label.BuildTextLayout(scaledMeasurer, "Line1\nLine2", 100.0f);
        EXPECT_EQ(layout.lines.size(), 2u);
        EXPECT_NEAR(layout.totalHeight, 20.0f * 1.2f * 2.0f, kEpsilon);
    }

    // ③ A′ 归属相 + L45-7 可观测量：CrossFamilyMeasurer，box(25,0,0) vs run(20,10,10)
    {
        CrossFamilyMeasurer cfm;
        CommandBuffer cmds;
        PaintContext ctx(cmds, cfm);
        Label label;
        label.SetPosition(0, 0);
        label.SetSize(200, 50);
        label.SetFont(Font{ 16.0f, "BoxFamily", 400 }); // asc=25, lh=25
        label.SetStyledText("Hello World", {
            TextSpan{ 0, 5, SpanStyle{ .family = "RunFamily", .size = 16.0f } } // asc=20, lh=40
        });
        label.Paint(ctx, 0, 0);

        std::vector<const DrawTextCommand*> textCmds;
        for (const auto& cmd : cmds) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) {
                textCmds.push_back(tc);
            }
        }
        EXPECT_TRUE(textCmds.size() >= 2u);
        if (textCmds.size() >= 2u) {
            const DrawTextCommand* runCmd = nullptr;
            const DrawTextCommand* boxCmd = nullptr;
            for (const auto* tc : textCmds) {
                if (tc->font.family == "RunFamily") runCmd = tc;
                if (tc->font.family == "BoxFamily") boxCmd = tc;
            }
            EXPECT_TRUE(runCmd != nullptr);
            EXPECT_TRUE(boxCmd != nullptr);
            if (runCmd && boxCmd) {
                // pos.y(RunFamily) - pos.y(BoxFamily) = A'(box) - A'(run) = 25 - 20 = 5
                EXPECT_NEAR(runCmd->pos.y - boxCmd->pos.y, 5.0f, kEpsilon);
                // L45-7 断言：run 盒下沿 - 行框下沿 = (A'box - A'run) + LineHeight(run) - LineHeight(box) = 5 + 40 - 25 = 20 > 0
                const float runBottom = runCmd->pos.y + 40.0f;
                const float boxBottom = boxCmd->pos.y + 25.0f;
                EXPECT_NEAR(runBottom - boxBottom, 20.0f, kEpsilon);
            }
        }
    }

    // ④ 守卫与同尺不改行高相：FontSizeScaledMeasurer 下 family/weight/italic 不改变行高；
    //    纯 foreground 不触发守卫，family/weight/italic 变化才触发守卫（REQ-23）
    {
        TestableStyledLabel label;
        label.SetSize(200.0f, 100.0f);
        const Font baseFont{ 14.0f, "Consolas", 400 };
        label.SetFont(baseFont);
        const float baseH = scaledMeasurer.LineHeight(baseFont);

        label.SetStyledText("Hello World", { TextSpan{ 0, 5, SpanStyle{ .foreground = Color::Red() } } });
        EXPECT_FALSE(label.LineBoxGuardActive());

        label.SetStyledText("Hello World", { TextSpan{ 0, 5, SpanStyle{ .family = "Segoe UI" } } });
        EXPECT_TRUE(label.LineBoxGuardActive());
        EXPECT_NEAR(label.BuildTextLayout(scaledMeasurer, "Hello World", 200.0f).totalHeight, baseH, kEpsilon);

        label.SetStyledText("Hello World", { TextSpan{ 0, 5, SpanStyle{ .weight = 700 } } });
        EXPECT_TRUE(label.LineBoxGuardActive());
        EXPECT_NEAR(label.BuildTextLayout(scaledMeasurer, "Hello World", 200.0f).totalHeight, baseH, kEpsilon);

        label.SetStyledText("Hello World", { TextSpan{ 0, 5, SpanStyle{ .italic = true } } });
        EXPECT_TRUE(label.LineBoxGuardActive());
        EXPECT_NEAR(label.BuildTextLayout(scaledMeasurer, "Hello World", 200.0f).totalHeight, baseH, kEpsilon);

        label.SetStyledText("Hello World", { TextSpan{ 0, 5, SpanStyle{ .size = 28.0f } } });
        EXPECT_TRUE(label.LineBoxGuardActive());
        EXPECT_NEAR(label.BuildTextLayout(scaledMeasurer, "Hello World", 200.0f).totalHeight, 28.0f * 1.2f, kEpsilon);
    }

    // ⑤ 五站同源相：末行 lineY + lineHeight 与 block.y + totalHeight 一致
    {
        TestableStyledLabel label;
        label.SetSize(100.0f, 100.0f);
        label.SetWordWrap(true);
        label.SetFont(Font{ 10.0f, "Family", 400 });
        label.SetStyledText("Line1\nLine2\nLine3", { TextSpan{ 0, 5, SpanStyle{ .size = 20.0f } } });
        auto layout = label.BuildTextLayout(scaledMeasurer, "Line1\nLine2\nLine3", 100.0f);
        const float lh = 20.0f * 1.2f;
        const float totalH = layout.totalHeight;
        const float stepSum = static_cast<float>(layout.lines.size()) * lh;
        EXPECT_NEAR(totalH, stepSum, kEpsilon);
    }

    // ⑥ TextBox preferred 同源：size 激活 vs 假件 19.2 系
    {
        ScaledMeasurerTextBox tb(&scaledMeasurer);
        tb.SetFont(Font{ 10.0f, "Family", 400 });
        tb.SetText("Line1\nLine2");
        tb.SetStyledText("Line1\nLine2", { TextSpan{ 0, 5, SpanStyle{ .size = 20.0f } } });
        Size pref = tb.GetPreferredSize();
        EXPECT_NEAR(pref.height, 48.0f, kEpsilon);

        TestFracMeasurer fracMeasurer;
        ScaledMeasurerTextBox tbFrac(&fracMeasurer);
        tbFrac.SetText("Line1\nLine2");
        Size prefFrac = tbFrac.GetPreferredSize();
        EXPECT_NEAR(prefFrac.height, 39.0f, kEpsilon); // ceil(2 * 19.2) = 39
    }

    // ⑦ 判据一致相：密码态不激活 span，Normal 态激活
    {
        ScaledMeasurerTextBox tbPass(&scaledMeasurer);
        tbPass.SetFont(Font{ 10.0f, "Family", 400 });
        tbPass.SetText("Line1\nLine2");
        tbPass.SetStyledText("Line1\nLine2", { TextSpan{ 0, 5, SpanStyle{ .size = 30.0f } } });
        tbPass.SetEchoMode(TextBox::EchoMode::Password);
        EXPECT_NEAR(tbPass.GetPreferredSize().height, 24.0f, kEpsilon); // ceil(2 * 12.0) = 24

        tbPass.SetEchoMode(TextBox::EchoMode::Normal);
        EXPECT_NEAR(tbPass.GetPreferredSize().height, 72.0f, kEpsilon); // ceil(2 * 36.0) = 72
    }

    // ⑧ 空文本相：m_text 空 ⇒ 基字体行高
    {
        TestableStyledLabel labelEmpty;
        labelEmpty.SetFont(Font{ 12.0f, "Family", 400 });
        labelEmpty.SetText("");
        labelEmpty.SetStyledText("", { TextSpan{ 0, 0, SpanStyle{ .size = 30.0f } } });
        auto layoutEmpty = labelEmpty.BuildTextLayout(scaledMeasurer, "", 100.0f);
        EXPECT_NEAR(layoutEmpty.totalHeight, 12.0f * 1.2f, kEpsilon);
    }

    // ⑨ 零宽 span 相：cpCount == 0 的 size 覆盖 span 不触发守卫
    {
        TestableStyledLabel labelZero;
        labelZero.SetFont(Font{ 12.0f, "Family", 400 });
        labelZero.SetText("Hello");
        labelZero.SetStyledText("Hello", { TextSpan{ 0, 0, SpanStyle{ .size = 30.0f } } });
        auto layoutZero = labelZero.BuildTextLayout(scaledMeasurer, "Hello", 100.0f);
        EXPECT_NEAR(layoutZero.totalHeight, 12.0f * 1.2f, kEpsilon);
    }
}

// ── T45-4：基线共享 ──
void Test45StyledSpansBaselineShared() {
    RecordingBackend backend;
    CommandBuffer cmds;
    PaintContext ctx(cmds, backend);

    Label label;
    label.SetPosition(0, 0);
    label.SetSize(300, 100);

    // 混字号：16px 与 24px
    std::vector<TextSpan> spans = {
        { 0, 5, SpanStyle{ .size = 16.0f } },
        { 6, 5, SpanStyle{ .size = 24.0f } }
    };
    label.SetStyledText("Hello World", spans);
    label.Paint(ctx, 0, 0);

    std::vector<const DrawTextCommand*> textCmds;
    for (const auto& cmd : cmds) {
        if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) {
            textCmds.push_back(tc);
        }
    }

    EXPECT_TRUE(textCmds.size() >= 2u);
    if (textCmds.size() < 2u) return;

    // 辅助相：DIP 域 pos.y + A′(run.font) == 常数 ±1e-3
    const float baseA0 = textCmds[0]->pos.y + backend.Ascent(textCmds[0]->font);
    for (size_t i = 1; i < textCmds.size(); ++i) {
        const float baseAi = textCmds[i]->pos.y + backend.Ascent(textCmds[i]->font);
        EXPECT_NEAR(baseA0, baseAi, kEpsilon);
    }

    // 主断言：测试内复现两链量化
    // 96dpi (scale = 1.0f): GDI = trunc(y_px) + round(A'*dpi/96), GL = floor(y_px) + round(A'*dpi/96)
    const float scale96 = 1.0f;
    const int gdiBase0 = static_cast<int>(scale96 * textCmds[0]->pos.y) + static_cast<int>(std::round(backend.Ascent(textCmds[0]->font)));
    const int glBase0 = static_cast<int>(std::floor(scale96 * textCmds[0]->pos.y)) + static_cast<int>(std::round(backend.Ascent(textCmds[0]->font)));
    EXPECT_EQ(gdiBase0, glBase0);

    for (size_t i = 1; i < textCmds.size(); ++i) {
        const int gdiBaseI = static_cast<int>(scale96 * textCmds[i]->pos.y) + static_cast<int>(std::round(backend.Ascent(textCmds[i]->font)));
        const int glBaseI = static_cast<int>(std::floor(scale96 * textCmds[i]->pos.y)) + static_cast<int>(std::round(backend.Ascent(textCmds[i]->font)));
        EXPECT_EQ(gdiBase0, gdiBaseI);
        EXPECT_EQ(glBase0, glBaseI);
    }

    // 非 96dpi (例如 120dpi, scale = 1.25f): 允许 ±1px
    const float scale120 = 1.25f;
    const int gdiBase120_0 = static_cast<int>(scale120 * textCmds[0]->pos.y) + static_cast<int>(std::round(backend.Ascent(textCmds[0]->font) * 120.0f / 96.0f));
    for (size_t i = 1; i < textCmds.size(); ++i) {
        const int gdiBase120_I = static_cast<int>(scale120 * textCmds[i]->pos.y) + static_cast<int>(std::round(backend.Ascent(textCmds[i]->font) * 120.0f / 96.0f));
        EXPECT_TRUE(std::abs(gdiBase120_0 - gdiBase120_I) <= 1);
    }
}

// ── T45-8：两链一致性（分相）──
void Test45StyledSpansTwoChainConsistency() {
    auto engine = std::make_unique<FontEngine>();
    engine->SetDpi(96);
    engine->SetFontSource(std::make_unique<Win32FontSource>());

    // 1. 真斜体面族选面验证 (Segoe UI)
    const Font segoeReg{ 16.0f, "Segoe UI", 400, false };
    const Font segoeItalic{ 16.0f, "Segoe UI", 400, true };
    const auto idReg = engine->FaceIdFor(segoeReg.family, segoeReg.weight, false);
    const auto idItalic = engine->FaceIdFor(segoeItalic.family, segoeItalic.weight, true);
    EXPECT_NE(idReg, 0u);
    EXPECT_NE(idItalic, 0u);
    EXPECT_NE(idReg, idItalic);

    // 2. O45-3 契约：真斜体面与常规面的 Ascent 一致 (hhea 盒相同)
    const float aReg = engine->Ascent(segoeReg);
    const float aItalic = engine->Ascent(segoeItalic);
    EXPECT_TRUE(aReg > 0.0f);
    EXPECT_NEAR(aReg, aItalic, kEpsilon);

    // 3. 无真斜体族合成斜切验证 (例如 SimSun；Phase 46 CB-1c：I45-italic-fallback 作废)
    const auto idCjkReg = engine->FaceIdFor("SimSun", 400, false);
    const auto idCjkItalic = engine->FaceIdFor("SimSun", 400, true);
    if (idCjkReg != 0u) {
        EXPECT_NE(idCjkReg, idCjkItalic);
    }

    // 4. 混合字号基线量化对齐 (14px 与 20px)
    const Font fontSmall{ 14.0f, "Segoe UI", 400, false };
    const Font fontLarge{ 20.0f, "Segoe UI", 400, false };
    const float aSmall = engine->Ascent(fontSmall);
    const float aLarge = engine->Ascent(fontLarge);
    EXPECT_TRUE(aSmall > 0.0f);
    EXPECT_TRUE(aLarge > 0.0f);

    const float ySmall = aLarge - aSmall;
    EXPECT_NEAR(ySmall + aSmall, aLarge, kEpsilon);

    // 96dpi 整数像素量化基线
    const int baseIntLarge = static_cast<int>(std::floor(0.0f)) + static_cast<int>(std::round(aLarge));
    const int baseIntSmall = static_cast<int>(std::floor(ySmall)) + static_cast<int>(std::round(aSmall));
    EXPECT_EQ(baseIntLarge, baseIntSmall);
}

} // namespace

// ── #91/#92/#93：跨族基线与守卫、下伸 overhang、AutoSize ceil 防截断 ──────

class OverhangMeasurer : public RecordingBackend {
public:
    Size MeasureText(const Font& f, const std::string& text) override {
        size_t count = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
                ++count;
        }
        return Size{ static_cast<float>(count) * 8.0f, LineHeight(f) };
    }
    float LineHeight(const Font& f) override {
        if (f.family == "NotoOverhang") return 20.0f;
        if (f.family == "SmallZero") return 18.0f;
        return 18.0f;
    }
    float Ascent(const Font& f) override {
        if (f.family == "NotoOverhang") return 15.0f;
        if (f.family == "SmallZero") return 14.0f;
        return 14.0f;
    }
    float Descent(const Font& f) override {
        if (f.family == "NotoOverhang") return 9.0f; // 15 + 9 - 20 = 4.0f overhang
        if (f.family == "SmallZero") return 4.0f;    // 14 + 4 - 18 = 0.0f overhang
        return 4.0f;
    }
};

class PrecisionMeasurer : public RecordingBackend {
public:
    float fixedWidth = 0.0f;
    float fixedHeight = 0.0f;
    Size MeasureText(const Font&, const std::string&) override {
        return Size{ fixedWidth, fixedHeight };
    }
    float LineHeight(const Font&) override { return fixedHeight; }
    float Ascent(const Font&) override { return fixedHeight * 0.75f; }
    float Descent(const Font&) override { return fixedHeight * 0.25f; }
};

class TestableMeasurerButton : public Button {
public:
    using Button::Button;
    void SetMeasurer(TextMeasurer* m) { m_customMeasurer = m; }
protected:
    TextMeasurer* ResolveMeasurer() const override {
        return m_customMeasurer ? m_customMeasurer : Button::ResolveMeasurer();
    }
private:
    TextMeasurer* m_customMeasurer = nullptr;
};

// ── T1（#91 / REQ-23）：同 size 跨族/字重/斜体基线共享 & 负对照 guard ──
void Test91MixedFamilyBaselineAndGuard() {
    CrossFamilyMeasurer crossMeasurer;

    // ① 负对照：纯 foreground 覆盖 + 同字体属性冗余覆盖均不触发 LineBoxGuardActive()
    {
        TestableStyledLabel label;
        label.SetFont(Font{ 15.0f, "Consolas", 400, false });
        label.SetStyledText("code only", {
            TextSpan{ 0, 4, SpanStyle{ .foreground = Color::Red() } }
        });
        EXPECT_FALSE(label.LineBoxGuardActive());

        label.SetStyledText("code same", {
            TextSpan{ 0, 4, SpanStyle{ .family = "Consolas", .weight = 400, .italic = false } }
        });
        EXPECT_FALSE(label.LineBoxGuardActive());
    }

    // ② 单行无 wrap：Base = Consolas (LH=16, A=12) + Span = RunFamily (LH=40, A=20)，无 .size
    {
        TestableStyledLabel label;
        label.SetMeasurer(&crossMeasurer);
        label.SetPosition(0, 0);
        label.SetFont(Font{ 15.0f, "Consolas", 400 });
        label.SetStyledText("code run", {
            TextSpan{ 5, 3, SpanStyle{ .family = "RunFamily" } }
        });
        EXPECT_TRUE(label.LineBoxGuardActive());
        EXPECT_TRUE(label.AutoSize());
        EXPECT_EQ(label.GetHeight(), 40);

        CommandBuffer cmds;
        PaintContext ctx(cmds, crossMeasurer);
        label.Paint(ctx, 0, 0);

        std::vector<const DrawTextCommand*> texts;
        for (const auto& c : cmds) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&c)) texts.push_back(tc);
        }
        EXPECT_EQ(texts.size(), 2u);
        if (texts.size() == 2u) {
            const float b0 = texts[0]->pos.y + crossMeasurer.Ascent(texts[0]->font);
            const float b1 = texts[1]->pos.y + crossMeasurer.Ascent(texts[1]->font);
            EXPECT_NEAR(b0, b1, kEpsilon);
            EXPECT_NEAR(texts[0]->pos.y, 8.0f, kEpsilon); // lineY(0) + boxA(20) - ascent(12)
            EXPECT_NEAR(texts[1]->pos.y, 0.0f, kEpsilon); // lineY(0) + boxA(20) - ascent(20)
        }
    }

    // ③ 多行 wrap（挂窗使 IsWrapLayoutActive 生效）：RunFamily Span 触发行框放大，双行共基线且 line step = 40
    {
        Application app;
        RenderServices services{
            std::make_unique<GDIBackend>(),
            std::make_unique<CrossFamilyMeasurer>()
        };
        Window& window = app.Create("ECDI_T91_WrapLabel", 240, 160, std::move(services));

        auto owned = std::make_unique<Label>();
        Label* label = owned.get();
        window.GetRootWidget().AddChild(std::move(owned));
        label->SetPosition(0, 0);
        label->SetWordWrap(true);
        label->SetSize(120, 100);
        label->SetFont(Font{ 15.0f, "Consolas", 400 });
        label->SetStyledText("ab cd\nef gh", {
            TextSpan{ 3, 2, SpanStyle{ .family = "RunFamily" } },
            TextSpan{ 9, 2, SpanStyle{ .family = "RunFamily" } }
        });

        EXPECT_NEAR(label->GetPreferredSize().height, 80.0f, kEpsilon);

        CommandBuffer cmds;
        auto& m = window.GetTextMeasurer();
        PaintContext ctx(cmds, m);
        label->Paint(ctx, 0, 0);

        std::vector<const DrawTextCommand*> texts;
        for (const auto& c : cmds) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&c)) texts.push_back(tc);
        }
        EXPECT_EQ(texts.size(), 4u);
        if (texts.size() == 4u) {
            const float line0Base = texts[0]->pos.y + m.Ascent(texts[0]->font);
            const float line0RunBase = texts[1]->pos.y + m.Ascent(texts[1]->font);
            const float line1Base = texts[2]->pos.y + m.Ascent(texts[2]->font);
            const float line1RunBase = texts[3]->pos.y + m.Ascent(texts[3]->font);
            EXPECT_NEAR(line0Base, line0RunBase, kEpsilon);
            EXPECT_NEAR(line1Base, line1RunBase, kEpsilon);
            EXPECT_NEAR(line1Base - line0Base, 40.0f, kEpsilon);
        }
        window.Release();
    }
}

// ── T3 + T4a（#92 / REQ-24）：BottomOverhang 居中对齐、Wrap 步进与零 overhang 负对照 ──
void Test92TextWidgetOverhangCenteringAndWrap() {
    OverhangMeasurer overhangMeasurer;

    // ① AutoSize Label（single-line）：preferred 含 overhang(+4)，居中 pos.y == 0
    {
        TestableStyledLabel label;
        label.SetMeasurer(&overhangMeasurer);
        label.SetFont(Font{ 15.0f, "NotoOverhang", 400 });
        label.SetText("gjqpy");
        EXPECT_NEAR(label.EffectiveBottomOverhang(overhangMeasurer), 4.0f, kEpsilon);
        EXPECT_NEAR(label.GetPreferredSize().height, 24.0f, kEpsilon);
        EXPECT_TRUE(label.AutoSize());
        EXPECT_EQ(label.GetHeight(), 24);

        CommandBuffer cmds;
        PaintContext ctx(cmds, overhangMeasurer);
        label.Paint(ctx, 0, 0);
        std::vector<const DrawTextCommand*> texts;
        for (const auto& c : cmds) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&c)) texts.push_back(tc);
        }
        EXPECT_EQ(texts.size(), 1u);
        if (texts.size() == 1u) {
            EXPECT_NEAR(texts[0]->pos.y, 0.0f, kEpsilon);
        }
    }

    // ② Button 固定高 H=40 居中：offsetY = (40 - (20 + 4)) / 2 = 8.0f（旧行为 10.0f）
    {
        TestableMeasurerButton btn("gjqpy");
        btn.SetMeasurer(&overhangMeasurer);
        btn.SetFont(Font{ 15.0f, "NotoOverhang", 400 });
        btn.SetSize(120, 40);

        CommandBuffer cmds;
        PaintContext ctx(cmds, overhangMeasurer);
        btn.Paint(ctx, 0, 0);
        std::vector<const DrawTextCommand*> texts;
        for (const auto& c : cmds) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&c)) texts.push_back(tc);
        }
        EXPECT_EQ(texts.size(), 1u);
        if (texts.size() == 1u) {
            EXPECT_NEAR(texts[0]->pos.y, 8.0f, kEpsilon);
        }
    }

    // ③ Wrap 多行（挂窗使 IsWrapLayoutActive 生效）：preferred = lines * lineHeight + overhang (44)，但行距步进仍 = lineHeight (20)
    {
        Application app;
        RenderServices services{
            std::make_unique<GDIBackend>(),
            std::make_unique<OverhangMeasurer>()
        };
        Window& window = app.Create("ECDI_T92_WrapOverhang", 240, 160, std::move(services));

        auto owned = std::make_unique<Label>();
        Label* label = owned.get();
        window.GetRootWidget().AddChild(std::move(owned));
        label->SetWordWrap(true);
        label->SetFont(Font{ 15.0f, "NotoOverhang", 400 });
        label->SetText("Line1\nLine2");
        label->SetSize(200, 100);
        EXPECT_NEAR(label->GetPreferredSize().height, 44.0f, kEpsilon);
        EXPECT_TRUE(label->AutoSize());
        EXPECT_EQ(label->GetHeight(), 44);

        CommandBuffer cmds;
        PaintContext ctx(cmds, window.GetTextMeasurer());
        label->Paint(ctx, 0, 0);
        std::vector<const DrawTextCommand*> texts;
        for (const auto& c : cmds) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&c)) texts.push_back(tc);
        }
        EXPECT_EQ(texts.size(), 2u);
        if (texts.size() == 2u) {
            EXPECT_NEAR(texts[0]->pos.y, 0.0f, kEpsilon);
            EXPECT_NEAR(texts[1]->pos.y - texts[0]->pos.y, 20.0f, kEpsilon);
        }
        window.Release();
    }

    // ④ 混排 max overhang：Base(SmallZero, overhang=0) + Span(NotoOverhang, overhang=4)
    {
        TestableStyledLabel label;
        label.SetMeasurer(&overhangMeasurer);
        label.SetFont(Font{ 15.0f, "SmallZero", 400 });
        label.SetStyledText("code gjqpy", {
            TextSpan{ 5, 5, SpanStyle{ .family = "NotoOverhang" } }
        });
        EXPECT_NEAR(label.EffectiveBottomOverhang(overhangMeasurer), 4.0f, kEpsilon);
        EXPECT_NEAR(label.GetPreferredSize().height, 24.0f, kEpsilon);
    }

    // ⑤ 负对照（zero-overhang 字体）：SmallZero（Ascent+Descent == LineHeight == 18）逐位不变
    {
        TestableStyledLabel label;
        label.SetMeasurer(&overhangMeasurer);
        label.SetFont(Font{ 15.0f, "SmallZero", 400 });
        label.SetText("gjqpy");
        EXPECT_NEAR(label.EffectiveBottomOverhang(overhangMeasurer), 0.0f, kEpsilon);
        EXPECT_NEAR(label.GetPreferredSize().height, 18.0f, kEpsilon);

        TestableMeasurerButton btn("gjqpy");
        btn.SetMeasurer(&overhangMeasurer);
        btn.SetFont(Font{ 15.0f, "SmallZero", 400 });
        btn.SetSize(120, 40);
        CommandBuffer cmds;
        PaintContext ctx(cmds, overhangMeasurer);
        btn.Paint(ctx, 0, 0);
        std::vector<const DrawTextCommand*> texts;
        for (const auto& c : cmds) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&c)) texts.push_back(tc);
        }
        EXPECT_EQ(texts.size(), 1u);
        if (texts.size() == 1u) {
            EXPECT_NEAR(texts[0]->pos.y, 11.0f, kEpsilon); // (40 - 18) / 2
        }
    }
}

// ── T5（#93 / REQ-22）：Widget::AutoSize ceil 进位与浮点边界防御 ──
void Test93WidgetAutoSizeCeilPrecision() {
    auto runCase = [](float w, float h, int expectedW, int expectedH) {
        PrecisionMeasurer precision;
        precision.fixedWidth = w;
        precision.fixedHeight = h;
        TestableStyledLabel label;
        label.SetMeasurer(&precision);
        label.SetText("x");
        label.SetSize(200, 200);
        EXPECT_TRUE(label.AutoSize());
        EXPECT_EQ(label.GetWidth(), expectedW);
        EXPECT_EQ(label.GetHeight(), expectedH);
    };

    // 20.8 / 61.2 -> 21 / 62（旧 lround 会把 61.2 截成 61）
    runCase(20.8f, 61.2f, 21, 62);
    // 浮点微扰 18.00001f -> 不因 1e-5f 进位成 19
    runCase(18.0f, 18.0f + 1e-5f, 18, 18);
    // 超出阈值 18.01f -> 正确进位成 19
    runCase(18.01f, 18.01f, 19, 19);
    // 非正钳位 0
    runCase(0.0f, -0.5f, 0, 0);
}

// ── Phase 48：SpanStyle::background 测试（T48-1, T48-2, T48-3, T48-6）──

namespace {

class FixedSpanBgMeasurer final : public TextMeasurer {
public:
    float baseCharWidth = 10.0f;
    float largeCharWidth = 16.0f;

    Size MeasureText(const Font& font, const std::string& text) override {
        size_t cpCount = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
                ++cpCount;
            }
        }
        const float cw = (font.size >= 20.0f) ? largeCharWidth : baseCharWidth;
        return Size{ static_cast<float>(cpCount) * cw, LineHeight(font) };
    }

    float LineHeight(const Font& font) override {
        return (font.size >= 20.0f) ? 28.0f : 20.0f;
    }

    float Ascent(const Font& font) override {
        return (font.size >= 20.0f) ? 22.0f : 15.0f;
    }

    float Descent(const Font& font) override {
        return (font.size >= 20.0f) ? 6.0f : 5.0f;
    }
};

} // namespace

// T48-1：同源自洽（单行 + 软折行跨两行）与跨 DPI 响应
void Test48SpanBackgroundAlignAndDpi() {
    const Color bg = Color::FromRGBA8(220, 224, 230);

    // ①-a 单行同源自洽
    {
        FixedSpanBgMeasurer measurer;
        TestableStyledLabel label;
        label.SetMeasurer(&measurer);
        label.SetFont(Font{ 14.0f, "Consolas", 400 });
        label.SetSize(200, 40);
        label.SetStyledText("abcdEFGH", {
            TextSpan{ 4, 4, SpanStyle{ .background = bg } }
        });

        CommandBuffer cmds;
        PaintContext ctx(cmds, measurer);
        label.Paint(ctx, 0, 0);

        std::vector<const DrawRectCommand*> rects;
        std::vector<const DrawTextCommand*> texts;
        for (const auto& cmd : cmds) {
            if (const auto* rc = std::get_if<DrawRectCommand>(&cmd)) rects.push_back(rc);
            if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) texts.push_back(tc);
        }
        EXPECT_EQ(rects.size(), 1u);
        EXPECT_EQ(texts.size(), 2u);
        if (rects.size() == 1u && texts.size() == 2u) {
            EXPECT_NEAR(rects[0]->rect.x, texts[1]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.x, 40.0f, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.width, 40.0f, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.height, 20.0f, kEpsilon);
            EXPECT_TRUE(rects[0]->color == bg);
        }
    }

    // ①-b 软折行跨两行（同一 span 被软断点切分到两行，各画一块底色）
    {
        Application app;
        auto ownedMeasurer = std::make_unique<FixedSpanBgMeasurer>();
        RenderServices services{
            std::make_unique<GDIBackend>(),
            std::move(ownedMeasurer)
        };
        Window& window = app.Create("ECDI_T48_WrapBg", 200, 160, std::move(services));

        auto owned = std::make_unique<Label>();
        Label* label = owned.get();
        window.GetRootWidget().AddChild(std::move(owned));
        label->SetFont(Font{ 14.0f, "Consolas", 400 });
        label->SetWordWrap(true);
        label->SetSize(60, 100);
        // "abcde fghij" 折为 "abcde" [0,5) 与 "fghij" [6,11)；span [2,7) 覆盖 "cde"(3) + "fgh"(3)
        label->SetStyledText("abcde fghij", {
            TextSpan{ 2, 7, SpanStyle{ .background = bg } }
        });

        CommandBuffer cmds;
        PaintContext ctx(cmds, window.GetTextMeasurer());
        label->Paint(ctx, 0, 0);

        std::vector<const DrawRectCommand*> rects;
        std::vector<const DrawTextCommand*> texts;
        for (const auto& cmd : cmds) {
            if (const auto* rc = std::get_if<DrawRectCommand>(&cmd)) rects.push_back(rc);
            if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) texts.push_back(tc);
        }
        EXPECT_EQ(rects.size(), 2u);
        EXPECT_EQ(texts.size(), 4u); // "ab", "cde", "fgh", "ij"
        if (rects.size() == 2u && texts.size() == 4u) {
            EXPECT_NEAR(rects[0]->rect.x, texts[1]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.x, 20.0f, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.width, 30.0f, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.y, texts[1]->pos.y, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.y, 30.0f, kEpsilon); // Label 默认垂直居中：(100 - 40) / 2 = 30
            EXPECT_NEAR(rects[1]->rect.x, texts[2]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[1]->rect.x, 0.0f, kEpsilon);
            EXPECT_NEAR(rects[1]->rect.width, 30.0f, kEpsilon);
            EXPECT_NEAR(rects[1]->rect.y, texts[2]->pos.y, kEpsilon);
            EXPECT_NEAR(rects[1]->rect.y, 50.0f, kEpsilon);
        }
        window.Release();
    }

    // ② 跨 DPI 响应（DIP 命令流在字宽不变时逐位一致；1.5x 字宽变化时跟随新宽）
    {
        FixedSpanBgMeasurer measurer;
        TestableStyledLabel label;
        label.SetMeasurer(&measurer);
        label.SetFont(Font{ 14.0f, "Consolas", 400 });
        label.SetSize(200, 40);
        label.SetStyledText("abcdEFGH", {
            TextSpan{ 4, 4, SpanStyle{ .background = bg } }
        });

        CommandBuffer cmds1x;
        PaintContext ctx1x(cmds1x, measurer);
        label.Paint(ctx1x, 0, 0);

        // 模拟 1.5x DPI 下测量字宽变化
        measurer.baseCharWidth = 12.0f;
        label.SetStyledText("abcdEFGH", {
            TextSpan{ 4, 4, SpanStyle{ .background = bg } }
        });
        CommandBuffer cmds15x;
        PaintContext ctx15x(cmds15x, measurer);
        label.Paint(ctx15x, 0, 0);

        const DrawRectCommand* r1x = nullptr;
        const DrawRectCommand* r15x = nullptr;
        for (const auto& cmd : cmds1x) {
            if (const auto* rc = std::get_if<DrawRectCommand>(&cmd)) r1x = rc;
        }
        for (const auto& cmd : cmds15x) {
            if (const auto* rc = std::get_if<DrawRectCommand>(&cmd)) r15x = rc;
        }
        EXPECT_TRUE(r1x != nullptr && r15x != nullptr);
        if (r1x && r15x) {
            EXPECT_NEAR(r1x->rect.width, 40.0f, kEpsilon);
            EXPECT_NEAR(r15x->rect.width, 48.0f, kEpsilon);
        }
    }
}

// T48-2：同行混字号与斜体时底色顶底齐平且全行底色先于 DrawText
void Test48SpanBackgroundMixedLineBoxOrder() {
    FixedSpanBgMeasurer measurer;
    TestableStyledLabel label;
    label.SetMeasurer(&measurer);
    label.SetFont(Font{ 14.0f, "Consolas", 400 });
    label.SetSize(300, 50);

    const Color bg1 = Color::FromRGBA8(210, 220, 230);
    const Color bg2 = Color::FromRGBA8(230, 210, 220);
    label.SetStyledText("smallBIGtail", {
        TextSpan{ 0, 5, SpanStyle{ .italic = true, .size = 14.0f, .background = bg1 } },
        TextSpan{ 5, 3, SpanStyle{ .italic = true, .size = 22.0f, .background = bg2 } }
    });

    CommandBuffer cmds;
    PaintContext ctx(cmds, measurer);
    label.Paint(ctx, 0, 0);

    std::vector<size_t> rectIndices;
    std::vector<const DrawRectCommand*> rects;
    size_t firstTextIndex = cmds.size();
    for (size_t i = 0; i < cmds.size(); ++i) {
        if (const auto* rc = std::get_if<DrawRectCommand>(&cmds[i])) {
            rectIndices.push_back(i);
            rects.push_back(rc);
        } else if (std::holds_alternative<DrawTextCommand>(cmds[i]) && firstTextIndex == cmds.size()) {
            firstTextIndex = i;
        }
    }

    EXPECT_EQ(rects.size(), 2u);
    if (rects.size() == 2u) {
        EXPECT_TRUE(rectIndices[0] < firstTextIndex);
        EXPECT_TRUE(rectIndices[1] < firstTextIndex);
        EXPECT_NEAR(rects[0]->rect.y, rects[1]->rect.y, kEpsilon);
        EXPECT_NEAR(rects[0]->rect.height, 28.0f, kEpsilon);
        EXPECT_NEAR(rects[1]->rect.height, 28.0f, kEpsilon);
    }
}

// T48-3：无 background 的混排 spans 下 DrawRectCommand 计数为 0
void Test48SpanBackgroundZeroWhenUnset() {
    RecordingBackend backend;
    CommandBuffer cmds;
    PaintContext ctx(cmds, backend);

    Label label;
    label.SetPosition(10, 20);
    label.SetSize(200, 50);
    label.SetStyledText("Hello World", {
        { 0, 5, SpanStyle{ .family = "Segoe UI", .weight = 700, .foreground = Color::Red() } },
        { 6, 5, SpanStyle{ .family = "Consolas", .weight = 400, .foreground = Color::Blue() } }
    });
    label.Paint(ctx, 0, 0);

    int rectCount = 0;
    for (const auto& cmd : cmds) {
        if (std::holds_alternative<DrawRectCommand>(cmd)) {
            ++rectCount;
        }
    }
    EXPECT_EQ(rectCount, 0);
}

// T48-6：仅变更 SpanStyle::background 时 m_prefRuns 缓存正确刷新
void Test48SpanBackgroundCacheRefresh() {
    FixedSpanBgMeasurer measurer;
    TestableStyledLabel label;
    label.SetMeasurer(&measurer);
    label.SetSize(200, 40);

    label.SetStyledText("code", { TextSpan{ 0, 4, SpanStyle{ .background = Color::Red() } } });
    CommandBuffer cmds1;
    PaintContext ctx1(cmds1, measurer);
    label.Paint(ctx1, 0, 0);

    label.SetStyledText("code", { TextSpan{ 0, 4, SpanStyle{ .background = Color::Blue() } } });
    CommandBuffer cmds2;
    PaintContext ctx2(cmds2, measurer);
    label.Paint(ctx2, 0, 0);

    const DrawRectCommand* r1 = nullptr;
    const DrawRectCommand* r2 = nullptr;
    for (const auto& cmd : cmds1) {
        if (const auto* rc = std::get_if<DrawRectCommand>(&cmd)) r1 = rc;
    }
    for (const auto& cmd : cmds2) {
        if (const auto* rc = std::get_if<DrawRectCommand>(&cmd)) r2 = rc;
    }
    EXPECT_TRUE(r1 != nullptr && r2 != nullptr);
    if (r1 && r2) {
        EXPECT_TRUE(r1->color == Color::Red());
        EXPECT_TRUE(r2->color == Color::Blue());
    }
}

// ── Phase 49 T49-9：SetShowFocusRect 通用 setter 边界（同值 no-op / 真变仅重绘）──
void Test49ShowFocusRectSetterContract()
{
    // ① 无窗口：同值 no-op，焦点与选中态不变
    CheckBox detached("Detached");
    detached.SetChecked(true);
    detached.SetShowFocusRect(true);
    detached.SetShowFocusRect(false);
    detached.SetShowFocusRect(false);
    EXPECT_FALSE(detached.ShowFocusRect());
    EXPECT_TRUE(detached.IsChecked());
    EXPECT_FALSE(detached.HasFocus());

    // ② 真窗口：同值不脏 region 不启动画；真变脏 region 且不置布局脏
    ECDI::Test::WindowProbe probe("ECDI_T49_9");
    probe.hwnd = ::FindWindowW(nullptr, L"ECDI_T49_9");
    EXPECT_TRUE(probe.hwnd != nullptr);

    auto btnPtr = std::make_unique<Button>("FocusBtn");
    btnPtr->SetPosition(10, 10);
    btnPtr->SetSize(80, 30);
    Button* btn = btnPtr.get();
    probe.window->GetRootWidget().AddChild(std::move(btnPtr));

    probe.ShowAndSettle();
    probe.window->SetFocusedWidget(btn);
    probe.window->GetAnimationManager().Tick(std::chrono::milliseconds(200));
    probe.PumpOneFrame();
    probe.ClearRegion();

    // 同值 true -> true：严格 no-op
    btn->SetShowFocusRect(true);
    EXPECT_FALSE(probe.RegionDirty());
    EXPECT_FALSE(probe.window->GetAnimationManager().HasActive());
    EXPECT_TRUE(btn->HasFocus());

    // 真变 true -> false：请求重绘且不触发布局脏
    btn->SetShowFocusRect(false);
    EXPECT_TRUE(probe.RegionDirty());
    EXPECT_FALSE(btn->NeedsLayout());
    EXPECT_TRUE(btn->HasFocus());
    EXPECT_TRUE(probe.window->GetAnimationManager().HasActive());
}

// ── Phase 49 T49-10：Button / TextBox 双向切换（D49-5a：去绘制硬门控，150ms 平滑淡变）──
void Test49ButtonAndTextBoxFocusRectToggle()
{
    auto findFocusRect = [](const CommandBuffer& cmds) -> const DrawFocusRectCommand* {
        for (const auto& cmd : cmds) {
            if (const auto* fr = std::get_if<DrawFocusRectCommand>(&cmd)) {
                return fr;
            }
        }
        return nullptr;
    };
    auto findText = [](const CommandBuffer& cmds) -> const DrawTextCommand* {
        for (const auto& cmd : cmds) {
            if (const auto* dt = std::get_if<DrawTextCommand>(&cmd)) {
                return dt;
            }
        }
        return nullptr;
    };

    const Color focusBorder = Color::FromRGBA8(50, 140, 240, 255);

    // 1) Button
    {
        Application app;
        Window& window = app.Create("ECDI_T49_10_Btn", 400, 300, CreateDefaultRenderServices());
        auto btnPtr = std::make_unique<Button>("OK");
        btnPtr->SetSize(100, 32);
        btnPtr->SetStyle(ButtonStyleOverride{ .border = focusBorder });
        Button* btn = btnPtr.get();
        window.GetRootWidget().AddChild(std::move(btnPtr));

        auto paintCmds = [btn]() {
            RecordingBackend measurer;
            CommandBuffer cmds;
            PaintContext ctx(cmds, measurer);
            btn->Paint(ctx, 0, 0);
            return cmds;
        };

        AnimationManager& anim = window.GetAnimationManager();
        window.SetFocusedWidget(btn);
        anim.Tick(std::chrono::milliseconds(200));
        EXPECT_TRUE(findFocusRect(paintCmds()) != nullptr);

        // true -> false 中间帧仍发射半透明 DrawFocusRect（证明绘制侧硬门控已移除）
        btn->SetShowFocusRect(false);
        anim.Tick(std::chrono::milliseconds(75));
        {
            const CommandBuffer cmds = paintCmds();
            const DrawFocusRectCommand* fr = findFocusRect(cmds);
            EXPECT_TRUE(fr != nullptr);
            if (fr) {
                EXPECT_TRUE(fr->color.a > 0.01f && fr->color.a < 0.99f);
            }
        }

        anim.Tick(std::chrono::milliseconds(150));
        EXPECT_TRUE(findFocusRect(paintCmds()) == nullptr);
        EXPECT_FALSE(anim.HasActive());

        // false -> true 中间帧恢复淡入
        btn->SetShowFocusRect(true);
        anim.Tick(std::chrono::milliseconds(75));
        {
            const CommandBuffer cmds = paintCmds();
            const DrawFocusRectCommand* fr = findFocusRect(cmds);
            EXPECT_TRUE(fr != nullptr);
            if (fr) {
                EXPECT_TRUE(fr->color.a > 0.01f && fr->color.a < 0.99f);
            }
        }

        // 交错切换无旧目标回写
        btn->SetShowFocusRect(false);
        anim.Tick(std::chrono::milliseconds(50));
        btn->SetShowFocusRect(true);
        anim.Tick(std::chrono::milliseconds(200));
        {
            const CommandBuffer cmds = paintCmds();
            const DrawFocusRectCommand* fr = findFocusRect(cmds);
            EXPECT_TRUE(fr != nullptr);
            if (fr) {
                EXPECT_NEAR(fr->color.a, 1.0f, 0.01f);
            }
        }
        EXPECT_TRUE(btn->HasFocus());
        window.Release();
    }

    // 2) TextBox（同步校验文本内缩 pos.x 不受开关影响）
    {
        Application app;
        Window& window = app.Create("ECDI_T49_10_TB", 400, 300, CreateDefaultRenderServices());
        auto tbPtr = std::make_unique<TextBox>();
        tbPtr->SetSize(160, 32);
        tbPtr->SetStyle(TextBoxStyleOverride{ .border = focusBorder });
        tbPtr->SetText("Hello");
        TextBox* tb = tbPtr.get();
        window.GetRootWidget().AddChild(std::move(tbPtr));

        auto paintCmds = [tb]() {
            RecordingBackend measurer;
            CommandBuffer cmds;
            PaintContext ctx(cmds, measurer);
            tb->Paint(ctx, 0, 0);
            return cmds;
        };

        AnimationManager& anim = window.GetAnimationManager();
        window.SetFocusedWidget(tb);
        anim.Tick(std::chrono::milliseconds(200));
        const CommandBuffer baseCmds = paintCmds();
        EXPECT_TRUE(findFocusRect(baseCmds) != nullptr);
        const DrawTextCommand* baseText = findText(baseCmds);
        EXPECT_TRUE(baseText != nullptr);
        const float baseTextX = baseText ? baseText->pos.x : 0.0f;

        tb->SetShowFocusRect(false);
        anim.Tick(std::chrono::milliseconds(75));
        {
            const CommandBuffer cmds = paintCmds();
            const DrawFocusRectCommand* fr = findFocusRect(cmds);
            EXPECT_TRUE(fr != nullptr);
            if (fr) {
                EXPECT_TRUE(fr->color.a > 0.01f && fr->color.a < 0.99f);
            }
            const DrawTextCommand* dt = findText(cmds);
            EXPECT_TRUE(dt != nullptr);
            if (dt) {
                EXPECT_NEAR(dt->pos.x, baseTextX, 0.01f);
            }
        }

        anim.Tick(std::chrono::milliseconds(150));
        EXPECT_TRUE(findFocusRect(paintCmds()) == nullptr);
        EXPECT_FALSE(anim.HasActive());

        tb->SetShowFocusRect(true);
        anim.Tick(std::chrono::milliseconds(75));
        {
            const CommandBuffer cmds = paintCmds();
            const DrawFocusRectCommand* fr = findFocusRect(cmds);
            EXPECT_TRUE(fr != nullptr);
            if (fr) {
                EXPECT_TRUE(fr->color.a > 0.01f && fr->color.a < 0.99f);
            }
        }

        tb->SetShowFocusRect(false);
        anim.Tick(std::chrono::milliseconds(50));
        tb->SetShowFocusRect(true);
        anim.Tick(std::chrono::milliseconds(200));
        {
            const CommandBuffer cmds = paintCmds();
            const DrawFocusRectCommand* fr = findFocusRect(cmds);
            EXPECT_TRUE(fr != nullptr);
            if (fr) {
                EXPECT_NEAR(fr->color.a, 1.0f, 0.01f);
            }
            const DrawTextCommand* dt = findText(cmds);
            EXPECT_TRUE(dt != nullptr);
            if (dt) {
                EXPECT_NEAR(dt->pos.x, baseTextX, 0.01f);
            }
        }
        EXPECT_TRUE(tb->HasFocus());
        window.Release();
    }
}

// ── Phase 50 T50-1：TextWidget strikethrough / underline 对齐、混排、软折行与字号厚度 ──
void Test50SpanDecorationsAlignAndWrap()
{
    FixedSpanBgMeasurer measurer; // base=10px/cp, lineHeight=20, ascent=15

    // ① 单行混排：strikethrough、underline、双装饰同时开启、前景色继承与渲染序
    {
        TestableStyledLabel label;
        label.SetMeasurer(&measurer);
        label.SetFont(Font{ 14.0f, "Consolas", 400 });
        label.SetTextColor(Color::Black());
        label.SetSize(300, 40);

        // "AA BB CC DD" (11 chars)
        // [0,2)="AA" strike(Red), [3,2)="BB" underline(Blue), [6,2)="CC" both(Green), [9,2)="DD" plain
        label.SetStyledText("AA BB CC DD", {
            TextSpan{ 0, 2, SpanStyle{ .foreground = Color::Red(),   .strikethrough = true } },
            TextSpan{ 3, 2, SpanStyle{ .foreground = Color::Blue(),  .underline     = true } },
            TextSpan{ 6, 2, SpanStyle{ .foreground = Color::Green(), .strikethrough = true, .underline = true } }
        });

        CommandBuffer cmds;
        PaintContext ctx(cmds, measurer);
        label.Paint(ctx, 0, 0);

        std::vector<const DrawRectCommand*> rects;
        std::vector<const DrawTextCommand*> texts;
        size_t lastTextIdx = 0;
        size_t firstRectIdx = cmds.size();
        for (size_t i = 0; i < cmds.size(); ++i) {
            if (const auto* tc = std::get_if<DrawTextCommand>(&cmds[i])) {
                texts.push_back(tc);
                lastTextIdx = i;
            } else if (const auto* rc = std::get_if<DrawRectCommand>(&cmds[i])) {
                rects.push_back(rc);
                if (firstRectIdx == cmds.size()) firstRectIdx = i;
            }
        }

        // 6 runs: "AA", " ", "BB", " ", "CC", " DD"
        EXPECT_EQ(texts.size(), 6u);
        // 4 decoration rects: AA(strike), BB(under), CC(strike), CC(under)
        EXPECT_EQ(rects.size(), 4u);
        EXPECT_TRUE(firstRectIdx > lastTextIdx); // 装饰线在文本之后发射

        if (rects.size() == 4u && texts.size() == 6u) {
            // AA strike
            EXPECT_NEAR(rects[0]->rect.x, texts[0]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.width, 20.0f, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.height, 1.0f, kEpsilon);
            EXPECT_TRUE(rects[0]->color == Color::Red());

            // BB underline
            EXPECT_NEAR(rects[1]->rect.x, texts[2]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[1]->rect.width, 20.0f, kEpsilon);
            EXPECT_NEAR(rects[1]->rect.height, 1.0f, kEpsilon);
            EXPECT_TRUE(rects[1]->color == Color::Blue());

            // CC strike & underline: strikeY < underlineY
            EXPECT_NEAR(rects[2]->rect.x, texts[4]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[3]->rect.x, texts[4]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[2]->rect.width, 20.0f, kEpsilon);
            EXPECT_NEAR(rects[3]->rect.width, 20.0f, kEpsilon);
            EXPECT_TRUE(rects[2]->rect.y < rects[3]->rect.y);
            EXPECT_TRUE(rects[2]->color == Color::Green());
            EXPECT_TRUE(rects[3]->color == Color::Green());
        }
    }

    // ② 软折行跨行：同一带 underline + strikethrough 的 span 跨两行各发射线段
    {
        Application app;
        auto ownedMeasurer = std::make_unique<FixedSpanBgMeasurer>();
        RenderServices services{
            std::make_unique<GDIBackend>(),
            std::move(ownedMeasurer)
        };
        Window& window = app.Create("ECDI_T50_WrapDeco", 200, 160, std::move(services));

        auto owned = std::make_unique<Label>();
        Label* label = owned.get();
        window.GetRootWidget().AddChild(std::move(owned));
        label->SetFont(Font{ 14.0f, "Consolas", 400 });
        label->SetWordWrap(true);
        label->SetSize(60, 100);
        // "abcde fghij" 折为 "abcde" [0,5) 与 "fghij" [6,11)；span [2,7) 跨行覆盖 "cde"(3) + "fgh"(3)
        label->SetStyledText("abcde fghij", {
            TextSpan{ 2, 7, SpanStyle{ .foreground = Color::Blue(), .strikethrough = true, .underline = true } }
        });

        CommandBuffer cmds;
        PaintContext ctx(cmds, window.GetTextMeasurer());
        label->Paint(ctx, 0, 0);

        std::vector<const DrawRectCommand*> rects;
        std::vector<const DrawTextCommand*> texts;
        for (const auto& cmd : cmds) {
            if (const auto* rc = std::get_if<DrawRectCommand>(&cmd)) rects.push_back(rc);
            if (const auto* tc = std::get_if<DrawTextCommand>(&cmd)) texts.push_back(tc);
        }
        EXPECT_EQ(texts.size(), 4u); // "ab", "cde", "fgh", "ij"
        EXPECT_EQ(rects.size(), 4u); // line0: strike+under, line1: strike+under
        if (rects.size() == 4u && texts.size() == 4u) {
            EXPECT_NEAR(rects[0]->rect.x, texts[1]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[0]->rect.width, 30.0f, kEpsilon);
            EXPECT_NEAR(rects[1]->rect.x, texts[1]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[1]->rect.width, 30.0f, kEpsilon);
            EXPECT_TRUE(rects[0]->rect.y < rects[1]->rect.y);

            EXPECT_NEAR(rects[2]->rect.x, texts[2]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[2]->rect.width, 30.0f, kEpsilon);
            EXPECT_NEAR(rects[3]->rect.x, texts[2]->pos.x, kEpsilon);
            EXPECT_NEAR(rects[3]->rect.width, 30.0f, kEpsilon);
            EXPECT_TRUE(rects[2]->rect.y < rects[3]->rect.y);
            EXPECT_TRUE(rects[2]->rect.y > rects[1]->rect.y);
        }
        window.Release();
    }

    // ③ 混字号：24.0f 线厚为 2.0f 且下划线不溢出 lineBox 下界
    {
        TestableStyledLabel label;
        label.SetMeasurer(&measurer);
        label.SetFont(Font{ 14.0f, "Consolas", 400 });
        label.SetSize(300, 60);
        label.SetStyledText("smallBIG", {
            TextSpan{ 0, 5, SpanStyle{ .size = 14.0f, .underline = true } },
            TextSpan{ 5, 3, SpanStyle{ .size = 24.0f, .underline = true } }
        });

        CommandBuffer cmds;
        PaintContext ctx(cmds, measurer);
        label.Paint(ctx, 0, 0);

        std::vector<const DrawRectCommand*> rects;
        for (const auto& cmd : cmds) {
            if (const auto* rc = std::get_if<DrawRectCommand>(&cmd)) rects.push_back(rc);
        }
        EXPECT_EQ(rects.size(), 2u);
        if (rects.size() == 2u) {
            EXPECT_NEAR(rects[0]->rect.height, 1.0f, kEpsilon); // 14/14 = 1
            EXPECT_NEAR(rects[1]->rect.height, 2.0f, kEpsilon); // floor(24/14 + 0.5) = 2
            const float boxTop = (60.0f - 28.0f) / 2.0f; // FixedSpanBgMeasurer: size=24 -> lh=28
            const float boxBottom = boxTop + 28.0f;
            EXPECT_TRUE(rects[0]->rect.y >= boxTop && rects[0]->rect.y + rects[0]->rect.height <= boxBottom + kEpsilon);
            EXPECT_TRUE(rects[1]->rect.y >= boxTop && rects[1]->rect.y + rects[1]->rect.height <= boxBottom + kEpsilon);
        }
    }
}

// ── Phase 50 T50-2：负对照与缓存刷新（未开启装饰零命令、仅改装饰位必刷新）──
void Test50SpanDecorationsNegativeControl()
{
    RecordingBackend backend;
    Label baseLabel;
    baseLabel.SetPosition(10, 20);
    baseLabel.SetSize(200, 50);
    baseLabel.SetStyledText("Hello World", {
        { 0, 5, SpanStyle{ .family = "Segoe UI", .weight = 700, .foreground = Color::Red() } },
        { 6, 5, SpanStyle{ .family = "Consolas", .weight = 400, .foreground = Color::Blue() } }
    });

    Label explicitFalseLabel;
    explicitFalseLabel.SetPosition(10, 20);
    explicitFalseLabel.SetSize(200, 50);
    explicitFalseLabel.SetStyledText("Hello World", {
        { 0, 5, SpanStyle{ .family = "Segoe UI", .weight = 700, .foreground = Color::Red(),  .strikethrough = false, .underline = false } },
        { 6, 5, SpanStyle{ .family = "Consolas", .weight = 400, .foreground = Color::Blue(), .strikethrough = false, .underline = false } }
    });

    CommandBuffer cmdsBase;
    PaintContext ctxBase(cmdsBase, backend);
    baseLabel.Paint(ctxBase, 0, 0);

    CommandBuffer cmdsFalse;
    PaintContext ctxFalse(cmdsFalse, backend);
    explicitFalseLabel.Paint(ctxFalse, 0, 0);

    EXPECT_EQ(cmdsBase.size(), cmdsFalse.size());
    for (const auto& cmd : cmdsFalse) {
        EXPECT_FALSE(std::holds_alternative<DrawRectCommand>(cmd));
    }

    // 仅变更 strikethrough / underline 必须刷新 m_prefRuns 缓存
    FixedSpanBgMeasurer measurer;
    TestableStyledLabel label;
    label.SetMeasurer(&measurer);
    label.SetSize(200, 40);
    label.SetStyledText("link", { TextSpan{ 0, 4, SpanStyle{ .underline = false } } });

    CommandBuffer c1;
    PaintContext p1(c1, measurer);
    label.Paint(p1, 0, 0);
    int rect1 = 0;
    for (const auto& cmd : c1) if (std::holds_alternative<DrawRectCommand>(cmd)) ++rect1;
    EXPECT_EQ(rect1, 0);

    label.SetStyledText("link", { TextSpan{ 0, 4, SpanStyle{ .underline = true } } });
    CommandBuffer c2;
    PaintContext p2(c2, measurer);
    label.Paint(p2, 0, 0);
    int rect2 = 0;
    for (const auto& cmd : c2) if (std::holds_alternative<DrawRectCommand>(cmd)) ++rect2;
    EXPECT_EQ(rect2, 1);
}

// ── Phase 50 T50-3：Label 单行/折行 HitTestCodepoint / HitTestSpan / GetCursorAt / SetOnSpanClick ──
void Test50SpanHitTestCursorAndClick()
{
    Application app;
    auto ownedMeasurer = std::make_unique<FixedSpanBgMeasurer>(); // base=10px/cp, lh=20
    RenderServices services{
        std::make_unique<GDIBackend>(),
        std::move(ownedMeasurer)
    };
    Window& window = app.Create("ECDI_T50_LabelInteract", 320, 200, std::move(services));

    // ① 单行 Label（含 CJK UTF-8 多字节 + 粗体无 id span + 链接 span）
    auto owned = std::make_unique<Label>();
    Label* label = owned.get();
    label->SetPosition(10, 20);
    label->SetSize(260, 40); // single line vertical center: startPos.y = (40 - 20)/2 = 10
    label->SetFont(Font{ 14.0f, "Consolas", 400 });
    // "中文 abcd 测试" -> 码点: 0:'中' 1:'文' 2:' ' 3:'a' 4:'b' 5:'c' 6:'d' 7:' ' 8:'测' 9:'试' (10 cps, 100px wide)
    label->SetStyledText("中文 abcd 测试", {
        TextSpan{ 0, 2, SpanStyle{ .weight = 700 } }, // 纯样式，id 为空
        TextSpan{ 3, 4, SpanStyle{ .foreground = Color::Blue(), .underline = true, .cursor = CursorShape::Hand }, "https://example.com" }
    });

    std::vector<SpanHit> clicks;
    label->SetOnSpanClick([&](const SpanHit& hit) {
        clicks.push_back(hit);
    });
    window.GetRootWidget().AddChild(std::move(owned));

    // 坐标命中验证（局部坐标 y=15 在 [10, 30) 行框内）
    EXPECT_FALSE(label->HitTestCodepoint(Point{ -1.0f, 15.0f }).has_value());
    EXPECT_FALSE(label->HitTestCodepoint(Point{ 150.0f, 15.0f }).has_value());
    EXPECT_FALSE(label->HitTestCodepoint(Point{ 35.0f, 5.0f }).has_value());
    EXPECT_FALSE(label->HitTestCodepoint(Point{ 35.0f, 35.0f }).has_value());

    const auto cpCjk = label->HitTestCodepoint(Point{ 15.0f, 15.0f });
    EXPECT_TRUE(cpCjk.has_value() && *cpCjk == 1u);
    const auto spanBold = label->HitTestSpan(Point{ 15.0f, 15.0f });
    EXPECT_TRUE(spanBold.has_value() && spanBold->id.empty());

    const auto hitLink = label->HitTestSpan(Point{ 45.0f, 15.0f }); // cp 4 ('b')
    EXPECT_TRUE(hitLink.has_value());
    if (hitLink) {
        EXPECT_EQ(hitLink->cpIndex, 4u);
        EXPECT_EQ(hitLink->startCp, 3u);
        EXPECT_EQ(hitLink->cpCount, 4u);
        EXPECT_EQ(hitLink->id, std::string("https://example.com"));
    }

    // 光标查询：控件局部 GetCursorAt + Window::OnQueryCursor
    EXPECT_TRUE(label->GetCursorAt(45, 15) == CursorShape::Hand);
    EXPECT_TRUE(label->GetCursorAt(15, 15) == CursorShape::Arrow); // 粗体无 cursor 覆盖
    EXPECT_TRUE(label->GetCursorAt(150, 15) == CursorShape::Arrow); // 空白处
    EXPECT_TRUE(static_cast<const PlatformWindowHost&>(window).OnQueryCursor(10 + 45, 20 + 15) == CursorShape::Hand);
    EXPECT_TRUE(static_cast<const PlatformWindowHost&>(window).OnQueryCursor(10 + 15, 20 + 15) == CursorShape::Arrow);

    // 通过真实 Application 事件链测试点击（窗口坐标 = label 绝对坐标 + 局部坐标）
    {
        // 点击链接 [3, 7) -> 触发一次回调并消费事件
        MouseButtonDownEvent down(&window, 10 + 45, 20 + 15, MouseButton::Left);
        MouseButtonUpEvent up(&window, 10 + 55, 20 + 15, MouseButton::Left);
        app.OnEvent(down);
        app.OnEvent(up);
        EXPECT_TRUE(down.IsHandled());
        EXPECT_TRUE(up.IsHandled());
        EXPECT_EQ(clicks.size(), 1u);
        if (clicks.size() == 1u) {
            EXPECT_EQ(clicks[0].id, std::string("https://example.com"));
            EXPECT_EQ(clicks[0].cpIndex, 5u);
        }

        // 拖出链接再松开 -> 不触发回调
        MouseButtonDownEvent dragDown(&window, 10 + 45, 20 + 15, MouseButton::Left);
        MouseButtonUpEvent dragUp(&window, 10 + 150, 20 + 15, MouseButton::Left);
        app.OnEvent(dragDown);
        app.OnEvent(dragUp);
        EXPECT_TRUE(dragDown.IsHandled());
        EXPECT_TRUE(dragUp.IsHandled());
        EXPECT_EQ(clicks.size(), 1u);

        // 点击纯样式粗体（id 为空）-> 不触发也不消费
        MouseButtonDownEvent boldDown(&window, 10 + 15, 20 + 15, MouseButton::Left);
        MouseButtonUpEvent boldUp(&window, 10 + 15, 20 + 15, MouseButton::Left);
        app.OnEvent(boldDown);
        app.OnEvent(boldUp);
        EXPECT_FALSE(boldDown.IsHandled());
        EXPECT_FALSE(boldUp.IsHandled());
        EXPECT_EQ(clicks.size(), 1u);

        // 右键点击链接 -> 不触发
        MouseButtonDownEvent rightDown(&window, 10 + 45, 20 + 15, MouseButton::Right);
        MouseButtonUpEvent rightUp(&window, 10 + 45, 20 + 15, MouseButton::Right);
        app.OnEvent(rightDown);
        app.OnEvent(rightUp);
        EXPECT_EQ(clicks.size(), 1u);
    }

    // ② 回调内重入更新 SetStyledText 与清空回调安全性
    label->SetOnSpanClick([&](const SpanHit& hit) {
        clicks.push_back(hit);
        label->SetStyledText("updated", {});
        label->SetOnSpanClick({});
    });
    {
        MouseButtonDownEvent down(&window, 10 + 45, 20 + 15, MouseButton::Left);
        MouseButtonUpEvent up(&window, 10 + 45, 20 + 15, MouseButton::Left);
        app.OnEvent(down);
        app.OnEvent(up);
        EXPECT_TRUE(up.IsHandled());
        EXPECT_EQ(clicks.size(), 2u);
        EXPECT_EQ(label->GetText(), std::string("updated"));
    }

    // ③ 折行 Label：同一 span 跨两行均可命中、光标为 Hand、点击正常触发
    label->SetWordWrap(true);
    label->SetSize(60, 100); // 2 lines: y=[30,50), [50,70)
    label->SetStyledText("abcde fghij", {
        TextSpan{ 2, 7, SpanStyle{ .underline = true, .cursor = CursorShape::Hand }, "wrap-link" }
    });
    clicks.clear();
    label->SetOnSpanClick([&](const SpanHit& hit) { clicks.push_back(hit); });
    EXPECT_TRUE(label->GetCursorAt(25, 35) == CursorShape::Hand); // line0 "cde" [2,5)
    EXPECT_TRUE(label->GetCursorAt(15, 55) == CursorShape::Hand); // line1 "fgh" [6,9)
    EXPECT_TRUE(label->GetCursorAt(5, 35) == CursorShape::Arrow); // line0 "ab" [0,2)
    {
        MouseButtonDownEvent down(&window, 10 + 15, 20 + 55, MouseButton::Left);
        MouseButtonUpEvent up(&window, 10 + 15, 20 + 55, MouseButton::Left);
        app.OnEvent(down);
        app.OnEvent(up);
        EXPECT_EQ(clicks.size(), 1u);
        if (clicks.size() == 1u) {
            EXPECT_EQ(clicks[0].id, std::string("wrap-link"));
        }
    }

    window.Release();
}

void ECDI::Test::RegisterWidgetTests()
{
    GetTestRegistry().Add("Widget.PanelPaint", &TestPanelPaint);
    GetTestRegistry().Add("Widget.LabelPaint", &TestLabelPaint);
    GetTestRegistry().Add("Widget.ButtonPaint", &TestButtonPaint);
    GetTestRegistry().Add("Widget.ShowFocusRectToggle", &TestShowFocusRectToggle);
    GetTestRegistry().Add("Widget.WidgetTree", &TestWidgetTree);
    GetTestRegistry().Add("Widget.PanelSetStyle", &TestPanelSetStyle);
    GetTestRegistry().Add("Widget.PanelInputPassThrough", &TestPanelInputPassThrough);
    GetTestRegistry().Add("Widget.ButtonFastHoverLeaveCancelsAnimation", &TestButtonFastHoverLeaveCancelsAnimation);
    GetTestRegistry().Add("Widget.ButtonHover", &TestButtonHover);                    // P1
    GetTestRegistry().Add("Widget.ButtonHoverPressedPriority", &TestButtonHoverPressedPriority);  // P1
    GetTestRegistry().Add("Widget.ButtonFocusBorderTransition", &TestButtonFocusBorderTransition);
    GetTestRegistry().Add("Widget.PanelShapeRounded", &TestPanelShapeRounded);        // P1
    GetTestRegistry().Add("Widget.PanelShapeBorderRing", &TestPanelShapeBorderRing);  // P1
    GetTestRegistry().Add("PreferredSize.Default", &TestPreferredSizeDefault);         // 9.8
    GetTestRegistry().Add("Label.PreferredMeasured", &TestLabelPreferredMeasured);     // 9.8
    GetTestRegistry().Add("Label.AutoSizeResizes", &TestLabelAutoSizeResizes);         // 9.8
    GetTestRegistry().Add("AutoSize.StretchMutex", &TestAutoSizeStretchMutex);         // 9.8
    GetTestRegistry().Add("AutoSize.SameSizeNoOp", &TestAutoSizeSameSizeNoOp);         // 9.8
    GetTestRegistry().Add("AutoSize.PureGeometry", &TestAutoSizePureGeometry);         // 9.8
    GetTestRegistry().Add("AutoSize.LastCallWins", &TestAutoSizeLastCallWins);         // 9.8
    GetTestRegistry().Add("TextWidget.PrefFingerprintHit",      &Test28PrefFingerprintHit);         // T28-3a
    GetTestRegistry().Add("TextWidget.PrefFingerprintInvalidate", &Test28PrefFingerprintInvalidation); // T28-3b
    GetTestRegistry().Add("TextWidget.WrapLatinBasic",          &Test29WrapLatinBasic);           // T29-1
    GetTestRegistry().Add("TextWidget.WrapCjkKinsuku",          &Test29WrapCjkKinsuku);           // T29-2
    GetTestRegistry().Add("TextWidget.WrapWidthDynamics",       &Test29WrapWidthDynamics);        // T29-3
    GetTestRegistry().Add("TextWidget.WrapEmptyLines",          &Test29WrapEmptyLines);           // T29-WRAP-1
    GetTestRegistry().Add("TextWidget.WrapSameWidthNoRebuild",  &Test29WrapSameWidthNoRebuild);   // T29-WRAP-3
    GetTestRegistry().Add("TextWidget.WrapFingerprintIncludesWeight", &Test36WrapFingerprintIncludesWeight);   // T36-7
    GetTestRegistry().Add("TextWidget.WrapDefaultOffZeroFit",   &Test29WrapDefaultOffZeroFit);    // A2 结构判据（批二）
    GetTestRegistry().Add("TextWidget.WrapDefaultOff",          &Test29WrapDefaultOff);           // T29-4（批三：命令流逐字段基线）
    GetTestRegistry().Add("TextWidget.WrapDegenerate",          &Test29WrapDegenerate);           // T29-5（批三：退化边界）
    GetTestRegistry().Add("TextWidget.WrapKinsukuOverflow",     &Test29WrapKinsukuOverflow);      // T29-WRAP-2（批三：微超不吞普通字符）
    GetTestRegistry().Add("TextWidget.WrapLayoutOutputUnchanged", &Test38WrapLayoutOutputUnchanged); // T38-2（Phase 38 批 1）
    GetTestRegistry().Add("TextWidget.BubbleEndToEnd",          &Test29BubbleEndToEnd);           // T29-6（批三：气泡端到端 + A4）
    GetTestRegistry().Add("Button.TextAlignmentModes",          &Test30ButtonAlignmentModes);     // T30-2（批一）
    GetTestRegistry().Add("Button.TextAlignmentOverride",       &Test30ButtonAlignmentOverride);  // T30-3（批一）
    // ── Phase 31 批二：行高的下游布局行为 ──
    GetTestRegistry().Add("TextWidget.LineHeightMultiLineStep", &Test31LineHeightDrivesMultiLineStep);   // T31-2a
    GetTestRegistry().Add("TextWidget.LineHeightSingleLineCenter", &Test31LineHeightDrivesSingleLineCenter); // T31-2b
    GetTestRegistry().Add("TextWidget.LineHeightEmptyLine",     &Test31LineHeightEmptyLineOccupies);   // T31-2c

    // ── 审计 H7（#65）：键盘/焦点通道与鼠标通道的可见/禁用语义对齐 ──
    GetTestRegistry().Add("Keyboard.FocusCollectionFiltersInvisible", &Test65FocusCollectionFiltersInvisible);
    GetTestRegistry().Add("Keyboard.FocusCollectionFiltersDisabled",  &Test65FocusCollectionFiltersDisabled);
    GetTestRegistry().Add("Keyboard.DispatchSkipsDisabled",           &Test65DispatchSkipsDisabled);

    // ── 审计 #59 / H6：非拥有 Widget 指针的失效清理 ──
    GetTestRegistry().Add("Detach.ClearsFocus",              &Test59DetachClearsFocus);
    GetTestRegistry().Add("Detach.ClearsCapture",            &Test59DetachClearsCapture);
    GetTestRegistry().Add("Detach.HoverNoLeave",             &Test59DetachHoverNoLeave);
    GetTestRegistry().Add("Detach.DeepDescendant",           &Test59DetachDeepDescendant);
    GetTestRegistry().Add("Detach.DoesNotClearUnrelated",    &Test59DetachDoesNotClearUnrelated);

    // ── ★ Phase 40：码点→字节偏移表（T40-1 表项等价 / T40-8 键变必重建）──
    GetTestRegistry().Add("Text.CpByteTable.MatchesSequenceLength", &Test40TableMatchesSequenceLength);
    GetTestRegistry().Add("Text.CpByteTable.RebuiltOnKeyChange",    &Test40TableRebuiltOnKeyChange);
    // ── ★ Phase 40 批 2：GDI 倍增窗口等价（T40-7）──
    GetTestRegistry().Add("Text.FitText.GdiWindowedEqualsLegacy",    &Test40GdiWindowedEqualsLegacy);

    // ── ★ Phase 44：段内内联样式测试（T44-1..9, T44-11）──
    GetTestRegistry().Add("TextWidget.StyledSpansMeasurement",       &Test44StyledSpansMeasurement);
    GetTestRegistry().Add("TextWidget.StyledSpansWrap",              &Test44StyledSpansWrap);
    GetTestRegistry().Add("TextWidget.StyledSpansCommandStream",      &Test44StyledSpansCommandStream);
    GetTestRegistry().Add("TextWidget.StyledSpansArmTransitions",    &Test44StyledSpansArmTransitions);
    GetTestRegistry().Add("TextWidget.StyledSpansDirtyBoundaries",   &Test44StyledSpansDirtyBoundaries);
    GetTestRegistry().Add("TextWidget.StyledSpansZeroSpansBaseline", &Test44StyledSpansZeroSpansBaseline);
    GetTestRegistry().Add("TextWidget.StyledSpansGapFill",           &Test44StyledSpansGapFill);
    GetTestRegistry().Add("TextWidget.StyledSpansDifferentFonts",    &Test44StyledSpansDifferentFonts);
    GetTestRegistry().Add("TextWidget.StyledSpansFontMetricsSanity", &Test44StyledSpansFontMetricsSanity);
    GetTestRegistry().Add("TextWidget.StyledSpansBaselineProbe",     &Test44StyledSpansBaselineProbe);
    GetTestRegistry().Add("TextWidget.StyledSpansGoldenSnapshot",     &Test45StyledSpansGoldenSnapshot);
    GetTestRegistry().Add("TextWidget.StyledSpansItalicCommandStream", &Test45ItalicRunCommandStream);        // T45-1
    GetTestRegistry().Add("TextWidget.StyledSpansNegativeControlItalic", &Test45NegativeControlItalicMaterialization); // T45-6
    GetTestRegistry().Add("TextWidget.StyledSpansLineBoxMultiPhase",   &Test45StyledSpansLineBoxMultiPhase);     // T45-3
    GetTestRegistry().Add("TextWidget.StyledSpansBaselineShared",      &Test45StyledSpansBaselineShared);        // T45-4
    GetTestRegistry().Add("TextWidget.StyledSpansTwoChainConsistency", &Test45StyledSpansTwoChainConsistency);  // T45-8
    GetTestRegistry().Add("TextWidget.MixedFamilyBaselineAndGuard",    &Test91MixedFamilyBaselineAndGuard);      // #91 (T1)
    GetTestRegistry().Add("TextWidget.OverhangCenteringAndWrap",       &Test92TextWidgetOverhangCenteringAndWrap); // #92 (T3/T4a)
    GetTestRegistry().Add("Widget.AutoSizeCeilPrecision",              &Test93WidgetAutoSizeCeilPrecision);      // #93 (T5)
    // ── ★ Phase 48：SpanStyle::background（T48-1, T48-2, T48-3, T48-6）──
    GetTestRegistry().Add("TextWidget.SpanBackgroundAlignAndDpi",      &Test48SpanBackgroundAlignAndDpi);        // T48-1
    GetTestRegistry().Add("TextWidget.SpanBackgroundMixedLineBoxOrder",&Test48SpanBackgroundMixedLineBoxOrder);  // T48-2
    GetTestRegistry().Add("TextWidget.SpanBackgroundZeroWhenUnset",    &Test48SpanBackgroundZeroWhenUnset);      // T48-3
    GetTestRegistry().Add("TextWidget.SpanBackgroundCacheRefresh",     &Test48SpanBackgroundCacheRefresh);       // T48-6
    // ── ★ Phase 49：焦点视觉开关契约（T49-9, T49-10）──
    GetTestRegistry().Add("Widget.ShowFocusRectSetterContract",        &Test49ShowFocusRectSetterContract);      // T49-9
    GetTestRegistry().Add("Widget.ButtonAndTextBoxFocusRectToggle",    &Test49ButtonAndTextBoxFocusRectToggle);  // T49-10
    // ── ★ Phase 50：SpanStyle 文本装饰与行内 span 交互命中（T50-1, T50-2, T50-3）──
    GetTestRegistry().Add("TextWidget.SpanDecorationsAlignAndWrap",    &Test50SpanDecorationsAlignAndWrap);      // T50-1
    GetTestRegistry().Add("TextWidget.SpanDecorationsNegativeControl", &Test50SpanDecorationsNegativeControl);  // T50-2
    GetTestRegistry().Add("TextWidget.SpanHitTestCursorAndClick",      &Test50SpanHitTestCursorAndClick);        // T50-3
}
