#include "ECDI/Window/Window.h"

#include "Platform/Win32/Win32PlatformWindow.h"
#include "ECDI/Widget/TextBox.h"
#include "ECDI/Widget/Panel.h"
#include "ECDI/Application/Application.h"
#include "ECDI/Widget/Widget.h"
#include "ECDI/Core/ECDIAssert.h"
#include "ECDI/Core/Logger.h"          // Phase 32：Degraded 不可请求 / Show 后配置期 Warning
#include "ECDI/Core/Point.h"
#include "ECDI/Core/String.h"
#include "ECDI/Animation/Easing.h"
#include "ECDI/EventSystem/Input/KeyBoard/KeyDownEvent.h"
#include "ECDI/EventSystem/Window/WindowCloseRequsted.h"
#include "ECDI/Render/PaintContext.h"

#include <algorithm>   // Phase 32：std::clamp（tint → 清屏色的 ToByte 语义）
#include <cmath>       // std::lround（浮层滑入位移取整）
#include <cstdint>     // Phase 32：衬底清屏色 AABBGGRR
#include <string>
#include <memory>
#include <system_error>
#include <variant>
#include <vector>

namespace ECDI{

namespace{

	constexpr int   kOverlayTransitionMs = 150;   ///< 浮层/Tooltip 显隐淡入淡出时长（EaseOut）
	constexpr float kOverlaySlidePx      = 6.0f;  ///< 锚点浮层轻量滑入/滑出距离（DIP）

	void ComputeOverlaySlideOffset(const OverlayOptions& opts, float& outX, float& outY) noexcept{
		outX = 0.0f;
		outY = 0.0f;
		if (opts.layer == OverlayLayer::Modal || opts.anchorWidget == nullptr){
			return;
		}
		switch (opts.placement){
			case AnchorPlacement::Below: outY = -kOverlaySlidePx; break;
			case AnchorPlacement::Above: outY =  kOverlaySlidePx; break;
			case AnchorPlacement::Left:  outX =  kOverlaySlidePx; break;
			case AnchorPlacement::Right: outX = -kOverlaySlidePx; break;
		}
	}

	void MultiplyCommandAlpha(RenderCommand& cmd, float alpha) noexcept{
		std::visit([alpha](auto& c){
			using T = std::decay_t<decltype(c)>;
			if constexpr (std::is_same_v<T, DrawRectCommand>
				|| std::is_same_v<T, DrawTextCommand>
				|| std::is_same_v<T, DrawLineCommand>
				|| std::is_same_v<T, DrawArcCommand>
				|| std::is_same_v<T, DrawRoundedRectCommand>
				|| std::is_same_v<T, DrawImageCommand>
				|| std::is_same_v<T, DrawFocusRectCommand>){
				c.color.a *= alpha;
			}
		}, cmd);
	}

}

// ★★ 审计 M3 / M4（仅订正注释——不改行为）：本类的判空风格**故意不统一**，
//   理由是两个成员的存在性保证**不同**：
//     · `m_platformWindow`：**初始化列表里必建**（见 `Window.h` 成员声明与构造器）
//       ⇒ 对象一旦构造完成，它恒非空 ⇒ 转发型方法（`SetChromeMode` /
//         `SetCaptionHeight` / `SetResizeInset` / `SetWindowLayer` / `SetBounds` /
//         `GetPlatformWindow`）**无需判空**；少数方法（`Invalidate` /
//         `GetDpiScale` / `SetFileDropEnabled`）仍判空是**防御性冗余**
//         （保留不动——不是缺陷，删掉反而增加风险）。
//     · `m_rootWidget`：构造期**确实可能为 null**（它在 Window 构造体里创建，
//       而 `WM_PAINT` 等回调可在构造完成前到达——条 108）⇒ `PaintFrame`
//       对它的判空是**必需**的。
//   ⇒ 审计 M3（两类风格并存）与 M4（`PaintFrame` 判了 root 不判 platform）
//     都**不是缺陷**，而是上述两成员存在性差异的正确反映。
//     ★ 「统一风格」在此处是**反向操作**：给 platform 转发补判空是死代码，
//       去掉 root 判空会引入 UB。故只订正注释、说明口径。

namespace {

// 5.4.4：DFS 收集可聚焦控件（树前序：父 → 子；匿名 namespace——Window 内部辅助，非公开能力）
// ★ 审计 H7（#65）：与 `Widget::HitTest` 的语义对齐——
//   **不可见的节点 ⇒ 整棵子树跳过**（`HitTest:117-121` 正是如此：入口即 return nullptr，
//   子节点根本没机会被访问）；**不可用（disabled）的节点 ⇒ 自身不收，但子树仍可聚焦**
//   （与 `HitTest:124-128` 一致——那里也只 return 自身，不阻止递归）。
//   修复前只判 `CanFocus()` ⇒ 一个 `SetVisible(false)` 的 TextBox 仍能被 Tab 聚焦并接受键入
//   （用户看不见内容在变）；一个 `SetEnabled(false)` 的控件仍响应键盘。
// ⚠️ 「不可见跳整棵子树」是**刻意与 HitTest 对齐**的选择：焦点语义与命中语义必须同源，
//   否则会出现「Tab 能到、鼠标点不到」的幽灵焦点（比两个通道都不过滤更糟）。
void CollectFocusables(Widget* node, std::vector<Widget*>& out){

	if (!node->IsVisible()){

		return;   // 不可见 ⇒ 整棵子树不可聚焦（同 HitTest 的入口门控）

	}

	if (node->IsEnabled() && node->CanFocus()){

		out.push_back(node);

	}

	for (size_t i = 0; i < node->GetChildCount(); ++i){

		CollectFocusables(node->GetChildAt(i), out);

	}

}

}

Window::Window(Application& app,const std::string& title, int width, int height,
               RenderServices services)
	: m_application(app)
	, m_renderBackend(std::move(services.renderer))
	, m_textMeasurer(std::move(services.measurer))
	, m_renderer(*m_renderBackend)   // 决策 34：Renderer 持 RenderingBackend&——⚠️ m_renderBackend 声明在 m_renderer 前
	, m_platformWindow(std::make_unique<Win32PlatformWindow>(*this, title, width, height))
	, m_animationManager(*m_platformWindow){   // 9.6：能力接缝——manager 只持 PlatformWindow&（声明顺序保证 *m_platformWindow 先构造）

	// 9.6：elapsed 锚点重置钩子——timer 启动时刻起算首次 tick 的 elapsed（防 epoch 累积跳变）
	m_animationManager.SetOnTimerStarted([this]{

		m_lastAnimationTick = std::chrono::steady_clock::now();

	});

	// 7.1.4：句柄注入经 PlatformRenderContext（取代 7.1.1 过渡 SetHwnd(GetHandle())——
	// Window 不再接触 HWND；识别发生在平台实现内部 static_cast）
	m_renderBackend->Initialize(m_platformWindow->GetRenderContext());

	// ★ Phase 26：与后端**同源同序**（详设契约 C-3）——测量器亦取窗口 DPI（D-8 闭合）。
	m_textMeasurer->Initialize(m_platformWindow->GetRenderContext());

	// ★ #72-①ⓑ：失败信号——后端 Initialize 失败（RDP / 无 GPU 虚机 / WGL 不可用等）
	//   不再「白屏 + 无声」：Initialize 内部已记录成因，此处补**后果级** Error（窗口将空白渲染）。
	//   刻意不硬失败：GDI 链 IsReady 恒 true 永不触发；GL 失败时窗口仍可运行（空白帧 +
	//   定时器活着——失败路径已验证更新区域）；调用方按 `BackendFactory.h` 契约自查
	//   IsReady 决定退出策略，框架不代作决定。
	if (!m_renderBackend->IsReady())
	{
		Logger::Log(LogLevel::Error,
			L"Window: render backend not ready after Initialize; window will render blank (#72-1)");
	}

	// 创建 RootWidget（Widget 树的根节点，代表窗口客户区）
	m_rootWidget = std::make_unique<Widget>();

	// 5.4.1：根与 Window 建立关联（Widget::Invalidate/HasFocus 上溯到根后走它）
	m_rootWidget->SetWindow(this);

	// ★ Phase 42：构造浮层根节点与三级容器（全部冻结为 Panel 语义，ContainsPoint 恒 false）
	m_overlayRoot = std::make_unique<Panel>();
	m_overlayRoot->SetWindow(this);

	auto normal = std::make_unique<Panel>();
	auto modal = std::make_unique<Panel>();
	auto tooltip = std::make_unique<Panel>();

	m_normalLayer = normal.get();
	m_modalLayer = modal.get();
	m_tooltipLayer = tooltip.get();

	// 挂载顺序冻结：Normal (0) -> Modal (1) -> Tooltip (2)
	m_overlayRoot->AddChild(std::move(normal));
	m_overlayRoot->AddChild(std::move(modal));
	m_overlayRoot->AddChild(std::move(tooltip));

	// 9.5 R4：Hover 状态机注入树根（契约 C 验证锚点——m_rootWidget 就绪后设置）
	m_hoverTracker.SetTreeRoot(m_rootWidget.get());
	m_hoverTracker.SetSecondaryTreeRoot(m_overlayRoot.get());

	FRAMEWORK_ASSERT(m_rootWidget != nullptr);
	FRAMEWORK_ASSERT(m_overlayRoot != nullptr);

	// 初始客户区尺寸（平台窗口构造后查询——GetClientSize 返回框架层 Size；
	// 不用 OnResized 回调：构造时 m_rootWidget 尚未创建，顺序问题）
	// SetSize 接收 int（客户区像素本就是整数，float → int 显式转换消除 C4244）
	const Size clientSize = m_platformWindow->GetClientSize();
	const int clientWidth = static_cast<int>(clientSize.width);
	const int clientHeight = static_cast<int>(clientSize.height);

	m_rootWidget->SetSize(clientWidth, clientHeight);

	// ★ P0-1/2 根治：强制初始化尺寸！防止 0×0 视口剔除导致浮层整树一帧都不画
	m_overlayRoot->SetSize(clientWidth, clientHeight);
	m_normalLayer->SetSize(clientWidth, clientHeight);
	m_modalLayer->SetSize(clientWidth, clientHeight);
	m_tooltipLayer->SetSize(clientWidth, clientHeight);
	m_overlayRoot->Arrange();

}

void Window::Show() {

	if (m_platformWindow != nullptr) {

		m_platformWindow->Show();

	}

	m_shown = true;   // Phase 32：Show() 调用事实（配置期闸门判据——「API 调用事实」非「系统当前可见」）

}

void Window::Hide() {

	// Phase 14 R12：Show 的对称——隐藏 ≠ 销毁（不触发 WindowDestroyedEvent，窗口仍在册）
	if (m_platformWindow != nullptr) {

		m_platformWindow->Hide();

	}

}

void Window::SetFileDropEnabled(bool enabled) {

	// Phase 14 R8：转发平台能力（默认关闭——零回归底线）
	if (m_platformWindow != nullptr) {

		m_platformWindow->SetFileDropEnabled(enabled);

	}

}

Widget& Window::GetRootWidget() noexcept {

	return *m_rootWidget;

}

Widget& Window::GetOverlayRoot() noexcept {

	FRAMEWORK_ASSERT(m_overlayRoot != nullptr);
	return *m_overlayRoot;

}

// ★ Phase 35：Application 访问器（实现在此——头文件只前置声明 Application，避免 Header 环）
Application& Window::GetApplication() const noexcept {

	return m_application;

}

void Window::PaintFrame()
{
	if (m_rootWidget == nullptr){
		return;
	}

	// 步骤 1：帧首双根布局结算（Phase 41 管线接缝）
	m_rootWidget->SettleLayoutIfDirty();
	if (m_overlayRoot != nullptr) {
		m_overlayRoot->SettleLayoutIfDirty();
	}

	// 步骤 2：锚点跟随自动重定位（带同值守卫防每帧置脏）
	UpdateOverlayPositions();

	// 决策 10/13/33：完整编排，严格配对
	m_commands.clear();                              // 决策 4：复用缓冲
	const Size clientSize = m_platformWindow->GetClientSize();
	PaintContext ctx(m_commands, *m_textMeasurer,
	                 Rect{ 0.0f, 0.0f, static_cast<float>(clientSize.width), static_cast<float>(clientSize.height) });

	// 步骤 4：主内容树绘制（Layer 0）
	m_rootWidget->Paint(ctx, 0, 0);

	// 步骤 5：浮层树绘制（Layer 1 —— 初始全客户区裁切栈，完全隔离主树局部 PushClip）
	if (m_overlayRoot != nullptr && HasVisibleOverlays()) {
		PaintOverlayTree(ctx);
	}

	SyncBackdropSurface();                            // Phase 32（D32-H）：衬底实际态 → 后端（变化才下发）
	m_renderer.BeginFrame(m_backgroundColor);         // 决策 13：转发（Phase 18：携带本帧背景色）
	m_renderer.Execute(m_commands, GetDpiScale());   // Phase 20.1：每帧取窗口 DPI 缩放（不缓存 ⇒ 跨屏下一帧自动跟随）
	m_renderer.EndFrame();

	// ★ P0-3 根治：帧末清空延迟析构队列，确保浮层对象不在回调栈中被提前释放
	m_pendingDestroyOverlays.clear();
}

bool Window::Release() noexcept {

	if (m_platformWindow==nullptr) {

		return true;

	}

	return m_platformWindow->Release();

}

Window::~Window()noexcept {

	Release();

}

Widget* Window::GetFocusedWidget() const noexcept{

	return m_focusedWidget;

}

void Window::Invalidate(){

	// 5.4.1：整个客户区无效 → WM_PAINT → PaintFrame（平台实现双缓冲自动重绘）
	if (m_platformWindow){

		m_platformWindow->Invalidate();

	}

}

TextMeasurer& Window::GetTextMeasurer() noexcept{

	// 7.1.4：独立测量器（GDITextMeasurer——拆类后不再兼后端）——返回抽象接口不暴露具体实现
	return *m_textMeasurer;

}

PlatformWindow& Window::GetPlatformWindow() noexcept{

	// 8.5.1：平台能力入口（剪贴板/Timer 等）——薄返回抽象接口，实现是 Win32PlatformWindow
	return *m_platformWindow;

}

float Window::GetDpiScale() const noexcept{

	// Phase 20 R7/G4：薄转发到平台层（D-SEAM-1 第 ② 步——**应用层唯一入口**；
	// 契约与事实来源都在平台层，与 Invalidate / GetWindowState 同转发风格）。
	if (!m_platformWindow){

		return 1.0f;   // 平台窗口未就绪：恒等退化（与 G5 一致——不返回未定义值）

	}

	return m_platformWindow->GetDpiScale();

}

// ── Phase 12 WindowChrome（配置期四件套 + 运行期三方法）──────────────
// 全部为纯转发——契约判据（m_shown / m_chromeConfigured）在平台层，
// Window 不重复实现（单一真相源；与既有 Invalidate 转发同风格）。

void Window::SetChromeMode(ChromeMode mode){

	m_platformWindow->SetChromeMode(mode);

}

// ── Phase 32：窗口衬底（配置期）────────────────────────────────────────
// ★ 与 chrome 四件套「判据在平台层、Window 纯转发」不同：请求态与 tint 是**决策层状态**
//   （Phase 18 底色同构——单一真相源在 Window）⇒ Degraded 忽略与 Show 闸门必须在
//   Window 侧先于存储生效，否则平台已忽略而 Window 侧请求态已被改写 ⇒ 两层失同步。

void Window::SetWindowBackdrop(BackdropMode mode, const Color& tint){

	if (mode == BackdropMode::Degraded){

		// D32-M：Degraded 只读——完全忽略且不改变既有请求态
		Logger::Log(LogLevel::Warning,
			L"WindowBackdrop: Degraded is not a requestable mode - ignored");

		return;

	}

	if (m_shown){

		Logger::Log(LogLevel::Warning,
			L"WindowBackdrop: SetWindowBackdrop ignored after Show() - config-time only");

		return;

	}

	m_backdropRequested = mode;
	m_backdropTint = tint;

	// 平台默认 no-op（批二 override 才真正应用——批一仅状态与转发通路）
	m_platformWindow->SetWindowBackdrop(mode, tint);

}

WindowBackdropState Window::GetWindowBackdropState() const noexcept {

	WindowBackdropState state;
	state.requested = m_backdropRequested;

	if (m_platformWindow != nullptr){

		const WindowBackdropState platform = m_platformWindow->GetWindowBackdropState();
		state.actual = platform.actual;
		state.applied = platform.applied;

	}

	return state;

}

// ── Phase 32（D32-H/R）：衬底实际态 → 渲染后端（帧首同步，**变化才下发**）──────
// 平台在 Show()/重应用后产出 actual；本函数把它翻译为后端的清屏语义：
//   Acrylic   = tint RGB + A=0（C32-12：材质透出 + tint 观感由缓冲承载）；
//   Degraded  = 预乘白 0.8 = 0xCCCCCCCC（R-c 固定形态，P4/P5 实证）；
//   None/未应用 = 不下发（后端保持既有清屏路径——逐位同 Phase 18，A6①）。
// 轮询式（每帧一次虚调用）而非事件回调：无新接缝、重应用天然跟随（详设 §4 △2 注）。

namespace {   // Window.cpp 局部：tint → 缓冲清屏色（**0x00RRGGBB**，A=0——C32-12）

std::uint32_t ComposeTintClearRGB(const Color& tint)
{
	const auto toByte = [](float v)
	{
		const float clamped = std::clamp(v, 0.0f, 1.0f);
		return static_cast<std::uint32_t>(clamped * 255.0f + 0.5f);
	};
	// ★ E-B2-4（批四实测勘误）：缓冲字节序 BGRA（byte0=B）+ 小端 DWORD ⇒
	// **byte0 = 值的 bits 0-7 = B**、byte2 = bits 16-23 = R ⇒ 布局 = **0x00RRGGBB**。
	// 首版按「AABBGGRR」组装成 (b<<16)|(g<<8)|r ⇒ R/B 互换（E2E 抓屏定位：
	// SBS clear=002B2E38 而期望 00382E2B）。A 通道恒 0（材质区透出）。
	return (toByte(tint.r) << 16) | (toByte(tint.g) << 8) | toByte(tint.b);
}

}   // namespace

void Window::SyncBackdropSurface()
{

	BackdropMode mode = BackdropMode::None;
	std::uint32_t clear = 0;

	if (m_platformWindow != nullptr){

		const WindowBackdropState state = m_platformWindow->GetWindowBackdropState();

		if (state.applied && state.actual == BackdropMode::Acrylic){

			mode = BackdropMode::Acrylic;
			clear = ComposeTintClearRGB(m_backdropTint);      // tint RGB 承载观感（C32-12；0x00RRGGBB——E-B2-4）

		} else if (state.applied && state.actual == BackdropMode::Degraded){

			mode = BackdropMode::Degraded;
			clear = 0xCCCCCCCCu;   // 预乘白 0.8（R-c；tint 形参不参与降级——固定白）

		}

	}

	if (!m_backdropSurfaceSynced || mode != m_backdropModePushed || clear != m_backdropClearPushed){

		m_renderer.SetBackdropSurface(mode, clear);
		m_backdropModePushed = mode;
		m_backdropClearPushed = clear;
		m_backdropSurfaceSynced = true;

	}

}

void Window::SetCaptionHeight(int height){

	m_platformWindow->SetCaptionHeight(height);

}

void Window::SetResizeInset(int inset){

	m_platformWindow->SetResizeInset(inset);

}

void Window::SetWindowLayer(WindowLayer layer){

	m_platformWindow->SetWindowLayer(layer);

}

void Window::SetMinimumSize(int width, int height){

	m_platformWindow->SetMinimumSize(width, height);

}

void Window::SetBackgroundColor(const Color& color){

	// Phase 18：改自身成员（**不是**转发平台层——与 SetCaptionHeight 一类的形制不同）
	m_backgroundColor = color;

	// 职责契约（O1）：改了可见状态 → **自身**负责请求重绘（同 TextBox.cpp:189 的既定写法）
	Invalidate();

}

// ── Phase 31：窗口几何（运行期——纯转发，契约与判据在平台层）──────────

void Window::SetBounds(const Rect& bounds){

	// 与 SetWindowLayer / Minimize 同款纯转发（判据 = 非法输入校验 + 运行期门控，均在平台层）
	// ★ m_platformWindow 在构造初始化列表必建 ⇒ 不需要判空（同 SetChromeMode :216）
	m_platformWindow->SetBounds(bounds);

}

Rect Window::GetBounds() const{

	// ★ 判空（与 GetDpiScale :200 同款——const 只读访问器的防御风格）
	if (!m_platformWindow){

		return Rect{};

	}

	return m_platformWindow->GetBounds();

}

void Window::Minimize(){

	m_platformWindow->Minimize();

}

void Window::Maximize(){

	m_platformWindow->Maximize();

}

void Window::Restore(){

	m_platformWindow->Restore();

}

// ── Phase 13：窗口状态查询（R3）──────────────────────────────────

WindowState Window::GetWindowState() const noexcept{

	return m_platformWindow->GetWindowState();

}

// ── Phase 13：关闭请求入口（R4——语义层/可拦截；与系统 X 同路径）────

void Window::RequestClose(){

	WindowCloseRequestedEvent event(this);

	// 同步派发（先例：Application::Create 手动派发 WindowCreatedEvent）
	m_application.OnEvent(event);

}

// ── Phase 13：客户区可交互命中（R2——Host 契约实现）──────────────

Widget* Window::HitTestWindow(int x, int y) const noexcept {
	// 1. 优先探测浮层树
	if (m_overlayRoot != nullptr) {
		// [A] 模态层最高优先（跳过正在播关闭动画的浮层）
		if (m_modalLayer != nullptr && m_modalLayer->GetChildCount() > 0) {
			bool hasActiveModal = false;
			for (size_t i = m_modalLayer->GetChildCount(); i > 0; --i) {
				Widget* child = m_modalLayer->GetChildAt(i - 1);
				if (IsOverlayClosing(child)) {
					continue;
				}
				hasActiveModal = true;
				const int localX = x - static_cast<int>(child->GetX());
				const int localY = y - static_cast<int>(child->GetY());
				if (Widget* hit = child->HitTest(localX, localY)) {
					return hit;
				}
			}
			// ★ 模态兜底：只要存在活动模态层，点击无论是否命中浮层实体，绝不回落主树！
			if (hasActiveModal) {
				return nullptr;
			}
		}

		// [B] 普通浮层层（跳过正在播关闭动画的浮层）
		if (m_normalLayer != nullptr && m_normalLayer->GetChildCount() > 0) {
			for (size_t i = m_normalLayer->GetChildCount(); i > 0; --i) {
				Widget* child = m_normalLayer->GetChildAt(i - 1);
				if (IsOverlayClosing(child)) {
					continue;
				}
				const int localX = x - static_cast<int>(child->GetX());
				const int localY = y - static_cast<int>(child->GetY());
				if (Widget* hit = child->HitTest(localX, localY)) {
					return hit;
				}
			}
		}

		// [C] 直接挂在 m_overlayRoot 上的其它子节点（低阶原语挂载，排除 m_tooltipLayer）
		for (size_t i = m_overlayRoot->GetChildCount(); i > 0; --i) {
			Widget* child = m_overlayRoot->GetChildAt(i - 1);
			if (child == m_tooltipLayer || child == m_modalLayer || child == m_normalLayer) {
				continue;
			}
			const int localX = x - static_cast<int>(child->GetX());
			const int localY = y - static_cast<int>(child->GetY());
			if (Widget* hit = child->HitTest(localX, localY)) {
				return hit;
			}
		}

		// ★ m_tooltipLayer 故意跳过 HitTest：Tooltip 纯视觉，永不截留输入
	}

	// 2. 回落探测主内容树
	if (m_rootWidget != nullptr) {
		return m_rootWidget->HitTest(x, y);
	}
	return nullptr;
}

bool Window::IsClientInteractiveAt(int x, int y) const noexcept{

	Widget* hit = HitTestWindow(x, y);

	// D9 判据：命中「消费鼠标输入的控件」才算可交互——命中纯显示控件（如标题 Label）仍走 HTCAPTION
	return hit != nullptr && hit->ConsumesMouseInput();

}

// ── 动画系统（9.6）──────────────────────────────────────────────

void Window::OnAnimationTick(){

	// d3：steady_clock 真实 elapsed——WM_TIMER 无时间戳，固定步进会累积漂移；
	// 锚点由 timer 启动钩子重置（首次 tick 的 elapsed 从 timer 启动时刻起算）
	const auto now = std::chrono::steady_clock::now();

	const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
		now - m_lastAnimationTick);

	m_lastAnimationTick = now;

	// d9：Tick(elapsed) 参数化——Window 纯转发，零动画逻辑
	m_animationManager.Tick(elapsed);

}

AnimationManager& Window::GetAnimationManager() noexcept{

	return m_animationManager;

}

void Window::SetCaptureWidget(Widget* widget){

	// 5.4.2：隐式捕获——Down 命中设置、Up 后释放；非拥有指针（生命周期随 Widget 树）
	// ★★ 审计 #60 / C3：**同一次调用的两半**——框架登记 + 真实系统捕获。
	//   修复前本函数**只赋值**（「隐式捕获」纯框架记账，OS 层从未被告知）⇒ 拖拽/滚条
	//   越出客户区收不到 `WM_MOUSEMOVE` ⇒ 不跟手（**无自愈路径**，C3 的核心后果）。
	//   ⇒ 现在两半同步：`m_captureWidget`（框架路由判据）+ `PlatformWindow::SetMouseCapture`
	//     （OS 路由判据）。**必须有捕获目标才向 OS 申请捕获**——无目标却抓系统捕获会让
	//     本窗口吞掉全部鼠标消息而框架无人可派发（比不捕获更糟）。
	// ⚠️ 幂等：同目标重复设置时**不重复调** OS API（避免 `::SetCapture` 重入与无谓系统调用）。
	const bool wasCaptured = (m_captureWidget != nullptr);
	const bool willCapture = (widget != nullptr);

	m_captureWidget = widget;

	if (willCapture == wasCaptured){

		return;   // 状态未跨「无捕获 ⇄ 有捕获」边界 ⇒ OS 侧无需变更

	}

	if (m_platformWindow != nullptr){

		m_platformWindow->SetMouseCapture(willCapture);

	}

}

Widget* Window::GetCaptureWidget() const noexcept{

	return m_captureWidget;

}

void Window::OnCaptureLost(){

	// ★ 审计 #60 / C3：捕获被系统/第三方夺走时的框架侧清理（平台层经 Host 契约上报）。
	// ⚠️ **只清框架登记，不再回调平台**——此时捕获已不在本窗口，任何 `::ReleaseCapture`
	//   都会误伤对方（详见 `PlatformWindowHost::OnCaptureLost` 契约段）。
	// ⚠️ **不补发 Up**：与 #59 的摘树注销同族语义——「异常失效」不等于「正常抬起」，
	//   补发会让控件以为用户松了手（可能触发点击/提交等业务后果）。
	//   若控件自身有按下态需要复位，由它在下一次 Down 时自愈（既有 F1 语义：Down 永远重走 HitTest）。
	m_captureWidget = nullptr;

}

CursorShape Window::OnQueryCursor(int x, int y) const noexcept{

	Widget* hit = HitTestWindow(x, y);
	if (hit == nullptr){
		return CursorShape::Arrow;
	}
	const Point abs = hit->GetAbsolutePosition();
	return hit->GetCursorAt(x - static_cast<int>(std::lround(abs.x)),
	                        y - static_cast<int>(std::lround(abs.y)));

}

void Window::OnMouseLeftWindow(){

	// ★ #72-③：鼠标真实离开窗口 = **正常离开**语义（区别于 #59 脱树异常失效的不补发）——
	// 对最后悬停控件派发 OnMouseLeave 并清空 hover（Update(nullptr) 单入口：
	// Leave → 后续 Enter 的顺序契约由 HoverTracker 保证）。
	UpdateHoverState(nullptr);

}

void Window::UpdateHoverState(Widget* newTarget){

	// 9.5 R4 方案 A：委托纯逻辑单元（HoverTracker——不依赖 Window 平台细节）
	m_hoverTracker.Update(newTarget);

}

// ── ★ 审计 #59 / H6：非拥有 Widget 指针的失效清理 ──────────────────────────

namespace{

/// @brief `widget` 是否落在 `subtreeRoot` 子树内（**含子树根自身**）
/// @details 沿父链上溯到 `subtreeRoot` 即命中。⚠️ 必须在摘树**清除父指针之前**调用——
///          链一断就无法判定包含关系。
/// @note 匿名 ns 内部辅助（非 Window 成员）：不读 Window 任何状态，纯粹是「子树包含」判据。
bool IsWithinSubtree(const Widget* widget, const Widget* subtreeRoot) noexcept{

	for (const Widget* current = widget; current != nullptr; current = current->GetParent()){

		if (current == subtreeRoot){

			return true;

		}

	}

	return false;

}

}

void Window::ForgetSubtree(const Widget* subtreeRoot) noexcept{

	if (subtreeRoot == nullptr){

		return;

	}

	// ① 焦点登记：落在被摘子树内 ⇒ 置空。
	//    ★ **不补发** `OnFocusLost`——脱树是异常失效（头文件契约段已写明理由）
	if (m_focusedWidget != nullptr && IsWithinSubtree(m_focusedWidget, subtreeRoot)){

		m_focusedWidget = nullptr;

	}

	// ② 捕获登记：同上（**不补发** Up——置空后 Up 派发自然退化为"按命中测试找目标"，
	//    语义合理且无回调副作用）
	if (m_captureWidget != nullptr && IsWithinSubtree(m_captureWidget, subtreeRoot)){

		m_captureWidget = nullptr;

	}

	// ③ hover 登记：委托 HoverTracker（契约 C 同款语义——不补发 Leave）
	m_hoverTracker.ForgetSubtree(subtreeRoot);

	// ④ 浮层条目（Phase 42 新增面）：非拥有指针注销。
	//    ★ 只置标志、只置空，不 erase、不调 HideOverlay ——
	//      本函数运行在 RemoveChild 调用栈内，此刻可能正处于 m_overlayEntries 的遍历中
	//      （UpdateOverlayPositions:1182）；改容器大小或递归回 RemoveChild 都会打穿
	//      既有防线（HideOverlay:1078 的「先收集再递归」+ :1189 的「erase 后立刻 break」）。
	//
	//    ★ 记账：Phase 42 引入的非拥有指针共 **5 类**，逐条对应关系如下
	//      （① 焦点 / ② 捕获 / ③ hover 在上方，此处为 ④ 起）：
	//        ④a exemptWidget   —— 本段处理（应用侧自有控件）
	//        ④b anchorWidget   —— 本段处理（应用侧自有控件）
	//        ④c previousFocus  —— 本段处理（应用侧自有控件）
	//        ④d ownerOverlay   —— 批 B（指向浮层自身）
	//        ④e entry.widget   —— 批 B（指向浮层自身）
	//      ④a~④c 指向**应用侧自有控件**，应用侧随时销毁都是合法用法 ⇒ 必须在此注销；
	//      否则各自的使用点即失效（④b 每帧取几何会 UAF 读、④a 每次点击做指针比较会误判，
	//      详见各分支注释——两类的失效形态**不同**，不要合并成一句「都是 UAF」）。
	for (auto& entry : m_overlayEntries) {
		if (entry.options.anchorWidget != nullptr
			&& IsWithinSubtree(entry.options.anchorWidget, subtreeRoot)) {
			entry.stale = true;
			entry.options.anchorWidget = nullptr;
		}
		// ④a 豁免控件（与 ④b 锚点同族：都指向**应用侧自有控件**，都是「浮层存在的理由」）
		//    ★ 定性记账（勿照抄外部报告的措辞）：`IsWithinSubtree(node, subtreeRoot)` 只沿
		//      **node** 上溯，`subtreeRoot` 仅参与指针比较、**不解引用** ⇒ 调用点
		//      `IsWithinSubtree(hit, options.exemptWidget)`（Application::OnMouseButtonDown
		//      的 light dismiss 判定）**不会**因 exemptWidget 悬垂而 UAF 读。
		//      真实风险有两条：
		//        ① 登记不完整 = 违反本函数的分工契约（悬垂一律由摘树时注销）；
		//        ② 幽灵豁免——`hit == options.exemptWidget` 是裸指针比较，控件销毁后
		//           同一地址被新控件复用时，点那个**无关**新控件会被误判为豁免 ⇒ 浮层关不掉。
		//    ★ 处置取 stale（而非仅置空）：触发按钮已不存在，浮层再无 toggle 入口，
		//      继续滞留即用户侧看到的「屏上留一套旧下拉」。与 ④b 同族同处置，
		//      由 UpdateOverlayPositions 帧首统一关闭（不在此处调 HideOverlay——理由同段首）。
		if (entry.options.exemptWidget != nullptr
			&& IsWithinSubtree(entry.options.exemptWidget, subtreeRoot)) {
			entry.stale = true;
			entry.options.exemptWidget = nullptr;
		}
		if (entry.previousFocus != nullptr
			&& IsWithinSubtree(entry.previousFocus, subtreeRoot)) {
			entry.previousFocus = nullptr;
		}
		// ④d 逻辑父浮层（批 B）：父浮层被摘除销毁 ⇒ 子浮层失去依附，级联关闭。
		//    置 stale 并置空 ownerOverlay 指针，避免后续解引用。
		if (entry.ownerOverlay != nullptr
			&& IsWithinSubtree(entry.ownerOverlay, subtreeRoot)) {
			entry.stale = true;
			entry.ownerOverlay = nullptr;
			entry.options.ownerOverlay = nullptr;
		}
		// ④e 浮层节点自身（批 B）：应用侧越权直接 RemoveChild 摘树。
		//    ★ 致命红线：此时 entry.widget 正在脱树栈内，绝对不能调 HideOverlay
		//      （HideOverlay 内部调 RemoveChild 导致二次脱树/UAF）；
		//    ★ 处置：置空 widget 裸指针消解悬垂，标记 stale，并级联将其子浮层标记为 stale。
		//      后续由 UpdateOverlayPositions 识别 widget == nullptr 走跳过 RemoveChild 的纯条目清理。
		if (entry.widget != nullptr
			&& IsWithinSubtree(entry.widget, subtreeRoot)) {
			Widget* deadWidget = entry.widget;
			entry.widget = nullptr;
			entry.stale = true;
			for (auto& childEntry : m_overlayEntries) {
				if (childEntry.ownerOverlay == deadWidget) {
					childEntry.stale = true;
					childEntry.ownerOverlay = nullptr;
					childEntry.options.ownerOverlay = nullptr;
				}
			}
		}
	}

}

bool Window::IsWidgetInTree(const Widget* widget) const noexcept{

	if (widget == nullptr || (m_rootWidget == nullptr && m_overlayRoot == nullptr)){

		return false;

	}

	// 沿父链上溯：到达 RootWidget 或 OverlayRoot 即「仍在树内」。
	// ⚠️ 本方法**不防悬垂指针**（上溯即 UAF）——只判「已脱树但**仍存活**」，
	//    悬垂由 `ForgetSubtree` 在摘树时消除（头文件已写明这条边界）。
	for (const Widget* current = widget; current != nullptr; current = current->GetParent()){

		if (current == m_rootWidget.get() || current == m_overlayRoot.get()){

			return true;

		}

	}

	return false;

}

void Window::SetFocusedWidget(Widget* widget){

	// 5.4.3：同控件短路——避免重复设置触发 Lost+Gained 空转
	if (m_focusedWidget == widget){

		return;

	}

	// ★ 审计 #59 / §7.3：**不得把「属于本窗口」建立在断言上**。
	//   原实现只有 `FRAMEWORK_ASSERT(current == &GetRootWidget())`——Release 下断言为空
	//   ⇒ 一个**已脱树**的 widget 会被静默接受为焦点，随即在下一个按键上被解引用
	//   （正是 H6 的 UAF 路径①的 Release 侧入口）。
	//   修法用**保留运行时分支**的既有纪律（同 `Application.cpp:176-178`）：
	//   不属于本树 ⇒ 视为「清除焦点」（与传 nullptr 等价），并保留断言供 Debug 暴露缺陷。
	if (widget != nullptr && !IsWidgetInTree(widget)){

		FRAMEWORK_ASSERT(false);   // Debug：暴露"给本窗口设了外部控件"这一框架级误用

		widget = nullptr;          // Release：收敛为清除焦点，不解引用可疑指针
	}

	// 5.4.3：通知旧焦点失去（数据变更前）
	if (m_focusedWidget){

		m_focusedWidget->OnFocusLost();

	}

	m_focusedWidget = widget;

	if (widget != nullptr){

		// 5.4.3：通知新焦点获得
		widget->OnFocusGained();

	}

	// 5.4.3：焦点变化重绘（设新/清空都重绘）
	Invalidate();

}

void Window::HandleKeyDown(const KeyDownEvent& event){

	// ★ Phase 42：ESC 键框架层优先拦截关闭活动浮层（在 Tab 导航之前）
	if (event.GetKeyCode() == KeyCode::Escape){
		auto* topOverlay = GetTopActiveOverlay();
		if (topOverlay != nullptr && topOverlay->options.closeOnEsc){
			HideOverlay(nullptr);
			return;
		}
	}

	// 5.4.4 + 5.5.2：Tab 框架拦截（焦点导航是 Window 职责）；Shift+Tab 反向（5.4 债务落地）
	if (event.GetKeyCode() == KeyCode::Tab){

		FocusNext(event.IsShiftDown() ? -1 : 1);

		return;

	}

	if (m_focusedWidget){

		// ★ 审计 H7（#65）：键盘派发前查 IsEnabled——鼠标通道的命中测试**已**过滤禁用
		//   （`Widget::HitTest:124-128`），键盘通道原先不查 ⇒ 一个 `SetEnabled(false)` 的
		//   控件仍响应键盘（用户可见的错误行为：按钮看着是灰的、按回车却触发）。
		//   ⚠️ 只查 IsEnabled、不查 IsVisible：能成为焦点说明收集时可见（CollectFocusables
		//      已过滤），运行期被隐藏是「焦点悬空」问题（属 §7.1 失效机制线，不在本条）。
		if (m_focusedWidget->IsEnabled()){

			// ★★ Phase 35：键盘是**单收件人**派发（不冒泡）——但要防「回调里删掉自己」：
			//   这里先取一份**局部副本**，回调里 `RequestRemove()` 摘树/清焦点都只改成员，
			//   不会把局部副本变成悬垂（对象已进 Application 的延迟队列，派发结束才析构）。
			//   ⚠️ 为什么不经 Application 的钉住区：窗口的焦点是控件回调的**唯一**入口，
			//      而 `m_focusedWidget->OnKeyDown` 之后这里**不再访问** `m_focusedWidget`
			//      ——局部副本已足够，无需把 Application 拖进 Window 的派发路径。
			Widget* target = m_focusedWidget;

			target->OnKeyDown(event);

		}

	}

}

void Window::NotifyIMEComposition(){

	// MVP 技术债（显式记录）：Window 临时识别具体控件 TextBox（框架内首例"Window 认识具体控件"）。
	// 可接受理由：fail-safe——非 TextBox 焦点时跳过更新，IME 交系统默认行为；
	// 而 Widget 基类虚函数方案会把候选窗钉死在 (0,0)（fail-wrong）。
	// 演进路径：第二个可编辑控件出现时 → 抽象 EditableTextWidget，
	// dynamic_cast<TextBox*> 升级为 dynamic_cast<EditableTextWidget*>。
	// （7.1.1：平台调用已下沉 Win32PlatformWindow——本方法只剩框架逻辑，无 Win32 类型）
	if (auto* textBox = dynamic_cast<TextBox*>(m_focusedWidget)){

		// v1.0.3：IME 组合时同步插入点（双通道——系统 caret + ImmSetCompositionWindow 都在平台层）
		// 7.1.3：GetCaretClientGeometry（CaretGeometry——改名 + 参数升级）
		UpdateTextInputCaret(textBox->GetCaretClientGeometry());

	}

}

void Window::NotifyIMECompositionUpdate(const std::string& compositionText){

	// 8.5.1：转发焦点 TextBox——更新组合状态（模型 B：覆盖 m_text 临时区间）
	if (auto* textBox = dynamic_cast<TextBox*>(m_focusedWidget)){

		textBox->UpdateComposition(compositionText);

	}

}

void Window::NotifyIMECompositionCommit(const std::string& resultText){

	// 8.5.1：转发焦点 TextBox——组合区间转正式文本（C7：GCS_RESULTSTR 唯一来源）
	if (auto* textBox = dynamic_cast<TextBox*>(m_focusedWidget)){

		textBox->CommitComposition(resultText);

	}

}

void Window::UpdateTextInputCaret(const CaretGeometry& geometry){

	// 7.1.1 薄转发：平台实现（SetCaretPos + ImmSetCompositionWindow 双通道）在 Win32PlatformWindow
	if (m_platformWindow){

		m_platformWindow->UpdateTextInputCaret(geometry);

	}

}

void Window::DestroyTextInputCaret(){

	// 7.1.1 薄转发
	if (m_platformWindow){

		m_platformWindow->DestroyTextInputCaret();

	}

}

// ── PlatformWindowHost 实现（7.1.1：平台事件 → 框架响应）──

void Window::OnPaint(){

	PaintFrame();

}

void Window::OnResized(int width, int height){

	if (m_rootWidget){
		m_rootWidget->SetSize(width, height);
		m_rootWidget->Arrange();
	}
	if (m_overlayRoot){
		m_overlayRoot->SetSize(width, height);
		if (m_normalLayer) m_normalLayer->SetSize(width, height);
		if (m_modalLayer) m_modalLayer->SetSize(width, height);
		if (m_tooltipLayer) m_tooltipLayer->SetSize(width, height);
		m_overlayRoot->Arrange();
	}

}

void Window::OnExitSizeMove(){

	// 5.6 v1.0.3 修复（2026-08-15 验证）：窗口移动/缩放结束后刷新文本输入插入点。
	// 根因：TSF 输入法组合中已显示候选窗时**缓存位置**，不重新查询 GetCaretPos——
	// 仅 SetCaretPos 更新系统 caret 不够，候选窗停在旧屏幕位置（实测"飘屏幕中部"）。
	// 修复：销毁+重建系统 caret，强制 TSF 缓存失效重新查询（下一键 WM_IME_COMPOSITION 亦触发刷新）。
	// 焦点非 TextBox 时 NotifyIMEComposition 内部 fail-safe 跳过（caret 销毁无害）。
	DestroyTextInputCaret();
	NotifyIMEComposition();   // 重建（UpdateTextInputCaret 懒创建 + SetCaretPos + Imm 刷新）

}

Window* Window::GetWindow() const noexcept{

	return const_cast<Window*>(this);

}

void Window::OnEvent(const Event& event){

	// 事件转发（框架内，7.1.5 注释转正）：Application 是事件最终入口（EventRouter 基类）——
	// 平台事件 → Host::OnEvent → Window → Application 分发链（HitTest/Bubbling/焦点）
	m_application.OnEvent(event);

}

void Window::OnIMEComposition(){

	// 7.1.2 方案 B：平台层状态同步区上报 → 转发既有框架逻辑（候选窗定位）
	NotifyIMEComposition();

}

void Window::OnIMECompositionUpdate(const std::string& compositionText){

	// 8.5.1：Host 契约——平台层 GCS_COMPSTR 上报 → 转发焦点控件（组合串更新）
	NotifyIMECompositionUpdate(compositionText);

}

void Window::OnIMECompositionCommit(const std::string& resultText){

	// 8.5.1：Host 契约——平台层 GCS_RESULTSTR 上报 → 转发焦点控件（组合提交）
	NotifyIMECompositionCommit(resultText);

}

void Window::FocusNext(int direction){

	// 5.4.4：树前序收集 CanFocus 控件 → 当前焦点 index + direction → 循环取模
	std::vector<Widget*> focusables;

	// ★ Phase 42：若存在活动的模态浮层，Focus Trap 闭环：只收集模态层内的可聚焦控件
	if (m_modalLayer != nullptr && m_modalLayer->GetChildCount() > 0) {
		CollectFocusables(m_modalLayer, focusables);
	} else {
		if (m_rootWidget != nullptr) {
			CollectFocusables(m_rootWidget.get(), focusables);
		}
		if (m_normalLayer != nullptr && m_normalLayer->GetChildCount() > 0) {
			CollectFocusables(m_normalLayer, focusables);
		}
	}

	if (focusables.empty()){

		return;

	}

	int index = -1;

	for (size_t i = 0; i < focusables.size(); ++i){

		if (focusables[i] == m_focusedWidget){

			index = static_cast<int>(i);

			break;

		}

	}

	const int size = static_cast<int>(focusables.size());

	const int next = (index < 0) ? 0 : (index + direction + size) % size;

	SetFocusedWidget(focusables[next]);

}

bool Window::ShowOverlay(std::unique_ptr<Widget> overlayWidget, const OverlayOptions& options) {
	if (overlayWidget == nullptr) return false;

	Panel* targetLayer = nullptr;
	switch (options.layer) {
		case OverlayLayer::Normal:  targetLayer = m_normalLayer; break;
		case OverlayLayer::Modal:   targetLayer = m_modalLayer; break;
		case OverlayLayer::Tooltip: targetLayer = m_tooltipLayer; break;
	}
	if (targetLayer == nullptr) return false;

	Widget* rawWidget = overlayWidget.get();
	targetLayer->AddChild(std::move(overlayWidget));

	OverlayEntry entry;
	entry.widget = rawWidget;
	entry.options = options;
	entry.ownerOverlay = const_cast<Widget*>(options.ownerOverlay);
	entry.previousFocus = m_focusedWidget;

	// 若浮层内含可聚焦控件，转移焦点
	std::vector<Widget*> focusables;
	CollectFocusables(rawWidget, focusables);
	if (!focusables.empty()){
		SetFocusedWidget(focusables.front());
	}

	if (options.animate){
		float startSlideX = 0.0f;
		float startSlideY = 0.0f;
		ComputeOverlaySlideOffset(options, startSlideX, startSlideY);
		entry.opacity = 0.0f;
		entry.slideOffsetX = startSlideX;
		entry.slideOffsetY = startSlideY;

		m_overlayEntries.push_back(std::move(entry));
		m_animationManager.Start(
			m_overlayEntries.back().animToken,
			0.0f,
			1.0f,
			std::chrono::milliseconds(kOverlayTransitionMs),
			Easing::EaseOut,
			[this, rawWidget, startSlideX, startSlideY](float p){
				if (OverlayEntry* e = FindOverlayEntry(rawWidget)){
					if (!e->closing){
						e->opacity = p;
						e->slideOffsetX = startSlideX * (1.0f - p);
						e->slideOffsetY = startSlideY * (1.0f - p);
					}
				}
			});
	}
	else{
		entry.opacity = 1.0f;
		entry.slideOffsetX = 0.0f;
		entry.slideOffsetY = 0.0f;
		m_overlayEntries.push_back(std::move(entry));
	}

	UpdateOverlayPositions();
	Invalidate();
	return true;
}

bool Window::HideOverlay(Widget* overlayWidget){
	if (m_isClosingOverlay || m_overlayEntries.empty()) {
		return false;
	}

	Widget* target = overlayWidget;
	if (target == nullptr) {
		OverlayEntry* top = GetTopActiveOverlay();
		if (top == nullptr) return false;
		target = top->widget;
	}

	auto it = std::find_if(m_overlayEntries.begin(), m_overlayEntries.end(),
	                       [target](const OverlayEntry& e){ return e.widget == target; });
	if (it == m_overlayEntries.end() || it->closing) {
		return false;
	}

	m_isClosingOverlay = true;

	// 1. 先收集所有以 target 为 owner 的子孙浮层（防迭代器失效与递归死循环）
	std::vector<Widget*> childrenToClose;
	for (const auto& e : m_overlayEntries) {
		if (e.ownerOverlay == target && e.widget != nullptr && !e.stale && !e.closing) {
			childrenToClose.push_back(e.widget);
		}
	}
	for (Widget* child : childrenToClose) {
		m_isClosingOverlay = false;
		HideOverlay(child);
		m_isClosingOverlay = true;
	}

	// 重新定位 target 项
	it = std::find_if(m_overlayEntries.begin(), m_overlayEntries.end(),
	                  [target](const OverlayEntry& e){ return e.widget == target; });
	if (it == m_overlayEntries.end() || it->closing) {
		m_isClosingOverlay = false;
		return true;
	}

	// 2. 立即归还焦点（不阻塞用户继续操作底层控件）
	Widget* prevFocus = it->previousFocus;
	if (prevFocus != nullptr && IsWidgetInTree(prevFocus) && prevFocus->IsEnabled()){
		SetFocusedWidget(prevFocus);
	} else if (m_focusedWidget != nullptr && (!IsWidgetInTree(m_focusedWidget) || IsWithinSubtree(m_focusedWidget, target))){
		SetFocusedWidget(nullptr);
	}

	// 3. 若需要播放关闭动画且非失效条目：标为 closing，保留在层中播完淡出后再卸载
	if (it->options.animate && !it->stale && it->widget != nullptr){
		it->closing = true;
		const float startOpacity = it->opacity;
		const float startSlideX  = it->slideOffsetX;
		const float startSlideY  = it->slideOffsetY;
		float endSlideX = 0.0f;
		float endSlideY = 0.0f;
		ComputeOverlaySlideOffset(it->options, endSlideX, endSlideY);

		m_isClosingOverlay = false;

		m_animationManager.Start(
			it->animToken,
			0.0f,
			1.0f,
			std::chrono::milliseconds(kOverlayTransitionMs),
			Easing::EaseOut,
			[this, target, startOpacity, startSlideX, startSlideY, endSlideX, endSlideY](float p){
				if (OverlayEntry* e = FindOverlayEntry(target)){
					e->opacity = startOpacity * (1.0f - p);
					e->slideOffsetX = startSlideX + (endSlideX - startSlideX) * p;
					e->slideOffsetY = startSlideY + (endSlideY - startSlideY) * p;
				}
			},
			[this, target]{
				FinalizeOverlayClose(target);
			});

		Invalidate();
		return true;
	}

	// 4. 同步关闭路径（animate == false 或 stale 失效条目）
	m_isClosingOverlay = false;
	FinalizeOverlayClose(target);
	return true;
}

void Window::FinalizeOverlayClose(Widget* target){
	auto it = std::find_if(m_overlayEntries.begin(), m_overlayEntries.end(),
	                       [target](const OverlayEntry& e){ return e.widget == target; });
	if (it == m_overlayEntries.end()) {
		return;
	}

	OverlayEntry entry = std::move(*it);
	m_overlayEntries.erase(it);

	Panel* targetLayer = nullptr;
	switch (entry.options.layer) {
		case OverlayLayer::Normal:  targetLayer = m_normalLayer; break;
		case OverlayLayer::Modal:   targetLayer = m_modalLayer; break;
		case OverlayLayer::Tooltip: targetLayer = m_tooltipLayer; break;
	}
	if (targetLayer != nullptr && entry.widget != nullptr) {
		auto removed = targetLayer->RemoveChild(entry.widget);
		if (removed) {
			m_pendingDestroyOverlays.push_back(std::move(removed));
		}
	}

	if (entry.options.onClosed != nullptr){
		entry.options.onClosed();
	}

	Invalidate();
}

Window::OverlayEntry* Window::FindOverlayEntry(const Widget* widget) noexcept {
	for (auto& e : m_overlayEntries) {
		if (e.widget == widget) return &e;
	}
	return nullptr;
}

const Window::OverlayEntry* Window::FindOverlayEntry(const Widget* widget) const noexcept {
	for (const auto& e : m_overlayEntries) {
		if (e.widget == widget) return &e;
	}
	return nullptr;
}

bool Window::IsOverlayClosing(const Widget* widget) const noexcept {
	const OverlayEntry* e = FindOverlayEntry(widget);
	return e != nullptr && e->closing;
}

void Window::PaintOverlayTree(PaintContext& ctx) {
	if (m_overlayRoot == nullptr) return;

	auto paintLayer = [this, &ctx](Panel* layer) {
		if (layer == nullptr || !layer->IsVisible()) return;
		const size_t count = layer->GetChildCount();
		for (size_t i = 0; i < count; ++i) {
			Widget* child = layer->GetChildAt(i);
			if (child == nullptr || !child->IsVisible()) continue;

			const OverlayEntry* entry = FindOverlayEntry(child);
			if (entry == nullptr) {
				child->Paint(ctx, 0, 0);
				continue;
			}
			if (entry->opacity <= 0.001f) {
				continue;
			}

			const int dx = static_cast<int>(std::lround(entry->slideOffsetX));
			const int dy = static_cast<int>(std::lround(entry->slideOffsetY));
			const size_t cmdStart = m_commands.size();
			child->Paint(ctx, dx, dy);

			if (entry->opacity < 0.999f) {
				for (size_t k = cmdStart; k < m_commands.size(); ++k) {
					MultiplyCommandAlpha(m_commands[k], entry->opacity);
				}
			}
		}
	};

	paintLayer(m_normalLayer);
	paintLayer(m_modalLayer);
	paintLayer(m_tooltipLayer);

	// 兼容直接挂载在 m_overlayRoot 上的低阶测试节点
	const size_t rootChildren = m_overlayRoot->GetChildCount();
	for (size_t i = 0; i < rootChildren; ++i) {
		Widget* child = m_overlayRoot->GetChildAt(i);
		if (child == m_normalLayer || child == m_modalLayer || child == m_tooltipLayer) {
			continue;
		}
		if (child != nullptr && child->IsVisible()) {
			child->Paint(ctx, 0, 0);
		}
	}
}

bool Window::HasActiveOverlay(std::optional<OverlayLayer> layer) const noexcept {
	if (!layer.has_value()){
		for (const auto& entry : m_overlayEntries) {
			if (!entry.stale && !entry.closing && entry.widget != nullptr) return true;
		}
		return false;
	}
	for (const auto& entry : m_overlayEntries){
		if (entry.options.layer == *layer && !entry.stale && !entry.closing && entry.widget != nullptr) return true;
	}
	return false;
}

bool Window::HasVisibleOverlays() const noexcept {
	for (const auto& entry : m_overlayEntries) {
		if (!entry.stale && entry.widget != nullptr) return true;
	}
	if (m_overlayRoot != nullptr) {
		if (m_overlayRoot->GetChildCount() > 3) return true;
		if (m_normalLayer && m_normalLayer->GetChildCount() > 0) return true;
		if (m_modalLayer && m_modalLayer->GetChildCount() > 0) return true;
		if (m_tooltipLayer && m_tooltipLayer->GetChildCount() > 0) return true;
	}
	return false;
}

Window::OverlayEntry* Window::GetTopActiveOverlay() noexcept {
	if (m_overlayEntries.empty()) return nullptr;

	// ★ 严格按最高非空层级倒查：Tooltip -> Modal -> Normal
	const OverlayLayer searchTiers[] = { OverlayLayer::Tooltip, OverlayLayer::Modal, OverlayLayer::Normal };
	for (OverlayLayer tier : searchTiers) {
		for (auto it = m_overlayEntries.rbegin(); it != m_overlayEntries.rend(); ++it) {
			if (it->options.layer == tier && !it->stale && !it->closing && it->widget != nullptr) {
				return &(*it);
			}
		}
	}
	return nullptr;
}

bool Window::IsWithinSubtree(const Widget* node, const Widget* subtreeRoot) const noexcept {
	if (node == nullptr || subtreeRoot == nullptr) return false;
	for (const Widget* cur = node; cur != nullptr; cur = cur->GetParent()){
		if (cur == subtreeRoot) return true;
	}
	return false;
}

void Window::UpdateOverlayPositions() {
	if (m_overlayEntries.empty() || m_platformWindow == nullptr) return;
	const Size clientSize = m_platformWindow->GetClientSize();
	const int clientWidth = static_cast<int>(clientSize.width);
	const int clientHeight = static_cast<int>(clientSize.height);

	for (size_t i = 0; i < m_overlayEntries.size(); ++i) {
		auto& entry = m_overlayEntries[i];

		// ★ 失效条目：所引控件已销毁 ⇒ 关闭浮层。
		//   必须放在 anchorWidget 空检查之前——stale 且 anchorWidget 已置空的条目
		//   若被 continue 跳过，就永远关不掉了。
		if (entry.stale) {
			if (entry.widget == nullptr) {
				// ★ B1（2026-10-31）：浮层节点自身已外部脱树（ForgetSubtree 中已置空 entry.widget），
				//   跳过 targetLayer->RemoveChild 避免二次脱树与 UAF 读。
				auto onClosed = std::move(entry.options.onClosed);
				Widget* prevFocus = entry.previousFocus;
				m_overlayEntries.erase(m_overlayEntries.begin() + i);
				if (prevFocus != nullptr && IsWidgetInTree(prevFocus) && prevFocus->IsEnabled()) {
					SetFocusedWidget(prevFocus);
				} else if (m_focusedWidget != nullptr && !IsWidgetInTree(m_focusedWidget)) {
					SetFocusedWidget(nullptr);
				}
				if (onClosed != nullptr) {
					onClosed();
				}
				Invalidate();
				break;
			}
			HideOverlay(entry.widget);
			break;   // 复用既有 break 防失效迭代（HideOverlay 内部 erase）
		}

		if (entry.options.anchorWidget == nullptr) continue;

		// 锚点脱树守卫：自动关闭
		if (!IsWidgetInTree(entry.options.anchorWidget)){
			HideOverlay(entry.widget);
			break;
		}

		const Point apt = entry.options.anchorWidget->GetAbsolutePosition();
		const int aw = entry.options.anchorWidget->GetWidth();
		const int ah = entry.options.anchorWidget->GetHeight();
		const int ow = entry.widget->GetWidth();
		const int oh = entry.widget->GetHeight();

		int targetX = static_cast<int>(apt.x);
		int targetY = static_cast<int>(apt.y) + ah; // 默认 Below

		if (entry.options.placement == AnchorPlacement::Below) {
			if (targetY + oh > clientHeight && static_cast<int>(apt.y) - oh >= 0) {
				targetY = static_cast<int>(apt.y) - oh; // 翻转为 Above
			}
		} else if (entry.options.placement == AnchorPlacement::Above) {
			targetY = static_cast<int>(apt.y) - oh;
			if (targetY < 0 && static_cast<int>(apt.y) + ah + oh <= clientHeight) {
				targetY = static_cast<int>(apt.y) + ah; // 翻转为 Below
			}
		}

		targetX = std::clamp(targetX, 0, (std::max)(0, clientWidth - ow));
		targetY = std::clamp(targetY, 0, (std::max)(0, clientHeight - oh));

		// 同值守卫：防止每帧重布局
		if (entry.widget->GetX() != targetX || entry.widget->GetY() != targetY) {
			entry.widget->SetPosition(targetX, targetY);
		}
	}
}

} // namespace ECDI
