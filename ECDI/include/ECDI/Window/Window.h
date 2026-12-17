#pragma once

#include "ECDI/Core/Point.h"
#include "ECDI/Core/Rect.h"   // Phase 31：SetBounds/GetBounds 的几何类型
#include "ECDI/Animation/AnimationManager.h"
#include "ECDI/Platform/PlatformWindowHost.h"
#include "ECDI/Widget/CaretGeometry.h"
#include "ECDI/Widget/HoverTracker.h"
#include "ECDI/Render/RenderServices.h"
#include "ECDI/Render/BackendFactory.h"
#include "ECDI/Render/RenderingBackend.h"
#include "ECDI/Render/Renderer.h"
#include "ECDI/Render/RenderCommand.h"
#include "ECDI/Render/TextMeasurer.h"
#include "ECDI/Window/ChromeMode.h"
#include "ECDI/Window/WindowBackdrop.h"
#include "ECDI/Window/WindowLayer.h"
#include "ECDI/Window/WindowState.h"
#include "ECDI/Window/OverlayTypes.h"

#include <string>
#include <memory>
#include <chrono>
#include <cstdint>   // Phase 32：衬底清屏色 AABBGGRR
#include <optional>

namespace ECDI{

class PlatformWindow;   // 前置声明（unique_ptr 成员——平台抽象，7.1.1）
class Application;
class Widget;
class Panel;            // ★ Phase 42：浮层三层 Layer 声明
class KeyDownEvent;
class Event;            // 前置声明（OnEvent 引用参数——7.1.2）

/// @brief 框架层 Window 封装
/// @details
/// 拥有 RootWidget、Focus 状态和 PlatformWindow（平台抽象——7.1.1 起零 Win32）。
/// Window 实现 PlatformWindowHost 契约：平台事件（绘制/尺寸/移动结束）→ Host 回调 → 框架响应。
/// 平台细节（HWND/WindowProc/消息翻译/IME 调用）全部在 Win32PlatformWindow。
///
/// 禁止拷贝和移动（Widget 树节点地址稳定 + PlatformWindow 生命周期绑定）。
///
/// ── 所有权与生命周期契约（`docs/dev/window-ownership.md` 初设 v1.1 §4.1 / §4.2）────────
/// Window 对象由 Application 持有并负责生命周期管理；**调用者不得对 Window\* 执行 delete**。
/// Window::Release() 仅负责释放**平台窗口资源**，不负责销毁 Window 对象。
/// 创建：Application::Create()（**当前唯一实际构造入口**——本类构造器为 private，
/// 构造权限经 `friend class Application` 授予 Application）。
class Window : public PlatformWindowHost {
	public:

		// 禁止拷贝 / 禁止移动（留在 public——deleted 函数在 public 区诊断信息更清晰）
		Window(const Window&) = delete;
		Window& operator=(const Window&) = delete;
		Window(Window&&) = delete;
		Window& operator=(Window&&) = delete;

		/// @brief 析构（**保持 public**——B5b：对象所有权由 Application 承担，
		/// 用契约而非访问控制禁止外部 delete；私有化会使 unique_ptr 的 default_delete 编译失败）
		~Window()noexcept;

		/// @brief 显示窗口
		void Show();

		/// @brief 隐藏窗口（Phase 14 R12——Show 的对称；不销毁 HWND，可再次 Show）
		/// @details 与 Release() 的区别：**隐藏 ≠ 销毁**。隐藏后窗口对象与 HWND 均存活，
		/// 仅不可见（不进任务栏）。常驻应用「关闭主窗口但保留托盘」的实现路径 = Hide() 而非 Release()。
		/// @pre Show() 之前调用记 Warning 并忽略（运行期 API——同 Minimize）
		void Hide();

		/// @brief 启用 / 停用本窗口的文件拖入（Phase 14 R8；默认关闭）
		/// @details 启用后拖入文件到本窗口会派发 DropFilesEvent（走既有 HitTest + Bubbling）。
		/// @pre Show() 之前调用记 Warning 并忽略
		void SetFileDropEnabled(bool enabled);

		/// @brief 获取 RootWidget（Widget 树的根节点，代表窗口客户区）
		Widget& GetRootWidget() noexcept;

		/// @brief 获取浮层根容器（底阶原语，几何覆盖全客户区）
		Widget& GetOverlayRoot() noexcept;

		/// @brief 弹出浮层（移交所有权）
		/// @param overlayWidget 待弹出的浮层 Widget（所有权移交 Window）
		/// @param options 浮层配置选项
		/// @return true = 成功弹出；false = 参数非法或状态冲突
		bool ShowOverlay(std::unique_ptr<Widget> overlayWidget, const OverlayOptions& options = {});

		/// @brief 关闭指定浮层（若传入 nullptr 则关闭当前活动顶层浮层）
		/// @param overlayWidget 待关闭的浮层原始指针（nullptr = 关闭顶层）
		/// @return true = 成功关闭；false = 浮层不存在或正在关闭
		bool HideOverlay(Widget* overlayWidget = nullptr);

		/// @brief 是否存在活动浮层（无参检查任意浮层，传参检查指定层）
		bool HasActiveOverlay(std::optional<OverlayLayer> layer = std::nullopt) const noexcept;

		/// @brief 所属 Application（★ Phase 35：`Widget::RequestRemove` 需要判断「是否在派发中」）
		/// @details B2 引用成员（窗口必有主）⇒ 恒非空、无生命周期悬空问题。
		///          对外暴露为公共只读访问器，是为了让「控件 → 应用」这条既有关系显式化
		///          （此前无访问器——`Widget::FindApplication` 曾因此拿不到 Application）。
		///          ⚠️ 只返回引用、非拥有；**不在任何派发/析构回调里缓存它**。
		Application& GetApplication() const noexcept;   // 定义在 Window.cpp（Application 完整类型处）

		/// @brief 销毁底层窗口句柄（转调 m_platformWindow->Release——幂等）
		/// @details **仅释放平台窗口资源**（销毁 HWND）；**不销毁 Window 对象**——
		/// 对象所有权归 Application（见类注释「所有权与生命周期契约」段）。
		bool Release()noexcept;

		/// @brief 设置当前拥有键盘焦点的 Widget
		/// @param widget 目标 Widget，必须属于当前窗口的 Widget 树；nullptr 表示清除焦点
		/// @pre widget != nullptr 时，必须可通过 Parent 链回溯到 RootWidget
		void SetFocusedWidget(Widget* widget);

		/// @brief 获取当前拥有键盘焦点的 Widget（可能为 nullptr）
		Widget* GetFocusedWidget() const noexcept;

		/// @brief 请求重绘整个客户区（Widget::Invalidate 上溯到根后调用 → WM_PAINT → PaintFrame）
		void Invalidate();

		/// @brief 获取文本测量器（7.1.4：m_textMeasurer——独立测量器，拆类后不再兼后端）
		/// @details 控件经 protected GetWindow() 获取——非 Paint 时刻测量（点击定位光标等）
		TextMeasurer& GetTextMeasurer() noexcept;

		/// @brief 获取平台窗口（8.5.1；控件经 protected GetWindow() 获取——平台能力入口）
		/// @details 剪贴板/Timer 等平台能力经此访问（与 GetTextMeasurer 同模式；
		/// 返回抽象接口——实现是 Win32PlatformWindow，框架层零 Win32 类型）
		PlatformWindow& GetPlatformWindow() noexcept;

		/// @brief 本窗口的 DPI 缩放比（Phase 20 R7 / G4；1.0 = 100%）
		/// @return 窗口所在显示器的 DPI ÷ 96（1.0 / 1.25 / 1.5 / 2.0 …）；**查询失败 ⇒ 1.0**
		/// @details **应用层唯一入口**——薄转发到平台层（D-SEAM-1 第 ② 步：契约与
		/// 事实来源都在平台层；与 `Invalidate` / `GetWindowState` 同风格）。
		/// 用途：应用按 DPI 自行调整资源（图标 / 位图 / 自定义绘制）时读取。
		/// @note **框架自身不用它**——Widget / 布局 / 事件一律 DIP，换算只发生在
		/// 平台边界（Phase 20 R3 架构约束）。
		float GetDpiScale() const noexcept;

		// ── Phase 12：WindowChrome（配置期——构造后 / Show() 前调用）──────

		/// @brief 设置窗口 chrome 形态（R1）
		/// @param mode Normal（系统标题栏）/ Borderless（客户区扩满整窗）
		/// @pre 必须在 Show() 之前调用（配置期——见初设 §9.1 决策 D1）；
		/// Show() 之后调用记 Warning 并忽略（不抛异常）。
		/// ⚠️ **一次确定**（详设 D-CHROME-1）：配置期内重复调用一律 Warning + 忽略。
		void SetChromeMode(ChromeMode mode);

		/// @brief 设置自定义标题栏高度（R3；逻辑坐标 DIP）
		/// @pre 必须在 Show() 之前调用（同 SetChromeMode 生命周期契约）
		/// @details 仅 Borderless 模式有意义（Normal 模式系统标题栏不由本参数控制）；
		/// 决定 WM_NCHITTEST 中 HTCAPTION 命中区的高度（顶部起算）。
		void SetCaptionHeight(int height);

		/// @brief 设置缩放热区宽度（R3；逻辑坐标 DIP）
		/// @pre 必须在 Show() 之前调用（同 SetChromeMode 生命周期契约）
		/// @details 八向 resize 的命中宽度（四边 + 四角各向内 inset）。
		void SetResizeInset(int inset);

		/// @brief 设置窗口层级档位（R10）
		/// @pre 必须在 Show() 之前调用（与 chrome 三件套同组——配置期 API）
		/// @details 档位语义见 WindowLayer 定义；实现手段（WM_WINDOWPOSCHANGING /
		/// reparent / WinEventHook）为平台细节，公共 API 不承诺任何具体机制。
		void SetWindowLayer(WindowLayer layer);

		// ── ★ REQ-13（harness 账本）：窗口最小尺寸（运行期 API——Show 前后均可）──

		/// @brief 设置窗口最小尺寸（★ REQ-13——客户区逻辑坐标 DIP；<= 0 = 该轴不设下限）
		/// @details 薄转发到平台层（D-SEAM-1 三步惯例的第 ② 步）。下限描述的是**客户区**
		///   （与 `GetClientSize` 同口径）——客户区↔整窗的换算是框架规则，留在框架内。
		/// @note **运行期有效**（不要求 `Show()`）——与相邻的 chrome 四件套（配置期一次确定）
		///   不同：下限只是被读取的配置，没有需要一次确定的状态。
		/// @note 与 `SetBounds` 的关系：低于下限的 `SetBounds` 会被系统夹住，本方法**不**替调用方
		///   放大窗口（`SetBounds` 的「请求语义 / 读回值以 `GetBounds` 为准」照样成立）。
		void SetMinimumSize(int width, int height);

		// ── Phase 32：窗口衬底（Frosted Backdrop——配置期 API）──────────────

		/// @brief 设置窗口衬底（Phase 32——整窗雾面材质 + 控件不透明，详设 D32-A/M/Q）
		/// @param mode 衬底模式。★ `Degraded` 不可请求——传入记 Warning 并**完全忽略**
		///        （不改变既有请求态，D32-M）。
		/// @param tint 雾面色调（**唯一权威来源**，D32-Q）：alpha 分量驱动 DWM 材质浓淡、
		///        RGB 分量作为缓冲清屏色（材质可见时该色以「加性泄漏」呈现——探针 7 M1 定律）。
		/// @pre 必须在 Show() 之前调用（配置期——同 SetChromeMode 生命周期契约）；
		/// Show() 之后调用记 Warning 并忽略（不抛异常）。实际应用在 `Show()` 时发生，
		/// 结果经 `GetWindowBackdropState()` 查询（A7 生命周期：applied/actual）。
		/// @note 已知限制：内容像素 RGB 恰等于 tint RGB 时哨兵不可判（材质透过该像素）——
		///       建议 tint 与内容主色错开；AA 边缘混色亦可能碰触（实测基线 0/38400，probe8 TC1）。
		void SetWindowBackdrop(BackdropMode mode, const Color& tint);

		/// @brief 查询衬底状态（Phase 32——请求态 vs 实际态，详设 D32-C/M）
		/// @details `requested` = 本地持久意图；`actual`/`applied` = 平台最近一次应用事实。
		/// `Show()` 前 `applied == false`（未应用 ≠ 应用失败）；平台默认实现返回
		/// `{None, None, false}` = 「该平台未实现此能力」（外部评审 P2-6）。
		[[nodiscard]] WindowBackdropState GetWindowBackdropState() const noexcept;

		// ── Phase 18：窗口客户区底色（运行期 API——Show 前后均可）────────────

		/// @brief 设置窗口客户区底色（Phase 18）
		/// @details 该色是渲染链路的**唯一默认值来源**：`Window` 持有，每帧经
		/// `Renderer::BeginFrame(色)` 送入后端清屏；后端**不持有**默认值、也不感知窗口。
		/// 恢复默认即 `SetBackgroundColor(Color::White())`（默认值 = 白，故无需单独的 Reset API）。
		/// ⚠️ **副作用**：改状态 **+ 请求重绘**（`Invalidate()`）——下一次 `WM_PAINT` 生效，
		/// 不是同步重绘。依据既有职责契约「谁改了可见状态，谁负责请求重绘」（同 TextBox）。
		/// ⚠️ **alpha 被忽略**：清屏为实色（`COLORREF` 无 alpha 通道），本相位**不做**半透明窗口
		/// （属 Phase 9 Alpha 合成范畴）——连「`a == 0` 就跳过清屏」这类分支也不做。
		/// @param color 底色（默认 `Color::White()` = 改动前的行为）
		void SetBackgroundColor(const Color& color);

		// ── Phase 31：窗口几何（运行期——Create 返回后即可用）────────────

		/// @brief 设置窗口边界（★ Phase 31——**请求语义**，见 `PlatformWindow::SetBounds`）
		/// @param bounds **屏幕坐标**（DIP）：左上角 + **总尺寸（含边框和标题栏）**——
		///        与 `Application::Create(width, height)` **同口径**（`Application.h:65-66`）。
		///        ★ `x/y` 可为负（多屏布局）；`width/height` **必须为正**。
		/// @details ★ **请求而非保证**：系统可调整（超屏被移回 / 最大化态下受 `WM_GETMINMAXINFO` 影响）
		///          ⇒ **读回值以 `GetBounds` 为准**，本方法**不补偿、不臆测**（Phase 12 D-COMP-1 同族）。
		///          ★ **一次平台调用同时提交位置与尺寸**（避免框架用两次独立调用**主动制造**中间状态）；
		///          **不承诺**系统不在设置过程中派发尺寸/位置消息（`WM_SIZE` 同步派发是预期行为）。
		///          ★ **非法输入被拒绝**：非有限值（NaN/±Inf）/ 尺寸非正 / 超范围 ⇒ Warning + 忽略
		///          （**不静默规范化**——不猜测调用者意图）。
		/// @pre `Create` 返回后即可用（★ 不要求 `Show()`——避免「先显示再移动」的闪烁；
		///      依据 Phase 22 `ApplyStartupSize` 的既有先例：完全构造后调 `SetWindowPos` 是安全的）。
		void SetBounds(const Rect& bounds);

		/// @brief 读取窗口边界（屏幕坐标、DIP、含边框总尺寸）
		/// @details **如实反映系统当前值**（非「上次 `SetBounds` 的入参」）——
		///          二者不同属正常（系统调整 / DPI 变更 / 最大化）。
		///          ★ **单位恒 DIP**，按**窗口当前 DPI** 折回（跨屏后以新屏 DPI 解释）。
		///          ★ 读回量化为**整数 DIP**（框架几何口径——物理像素天然为整数）。
		/// @pre 同 `SetBounds`（`Create` 返回后；★ 平台窗口未就绪 ⇒ 返回空 `Rect`）
		[[nodiscard]] Rect GetBounds() const;

		// ── ★ REQ-19-B：系统文件管理器定位 / 外部默认程序打开 ──────────────

		/// @brief 在系统文件管理器中显示并选中指定路径（UTF-8；薄转发平台层）
		[[nodiscard]] bool RevealInFileManager(const std::string& path);

		/// @brief 使用系统默认程序打开外部目标（URL 或文件/目录路径，UTF-8；薄转发平台层）
		[[nodiscard]] bool OpenExternal(const std::string& target);

		// ── Phase 12：窗口状态（运行期——**Show() 之后**才有效）────────

		/// @brief 最小化窗口——状态变化经 WindowStateChanged 事件回流
		/// @pre Show() 之前调用记 Warning 并忽略（运行期 API——见初设 §9.2）
		void Minimize();

		/// @brief 最大化窗口
		/// @pre 同 Minimize
		void Maximize();

		/// @brief 还原窗口（最小化态/最大化态通用）
		/// @pre 同 Minimize
		void Restore();

		/// @brief 查询当前窗口状态（Phase 13 R3——转发平台层；**事实唯一来源在平台层**）
		/// @details 与 `Minimize/Maximize/Restore` 同组为「运行期状态面」；查询本身无 @pre
		/// （未 Show 时返回平台缓存的初始态 restored——即「现在是什么」的诚实回答）。
		/// @note 无状态缓存：本方法不做 Window 侧影子状态（避免双份维护——D6 / O4）。
		WindowState GetWindowState() const noexcept;

		/// @brief 请求关闭本窗口（Phase 13 R4——**框架侧关闭请求入口**）
		/// @details 语义 = 「用户请求关闭」：构造 `WindowCloseRequestedEvent` 派发给 Application，
		/// 与系统 X（`WM_CLOSE` → 平台翻译同一事件）**完全同路径** ⇒ 应用的 `OnWindowCloseRequested`
		/// 拦截逻辑对自绘关闭按钮同样生效（D8）。
		/// **同步派发**：调用即完成派发与全部 handler 执行，返回时拦截逻辑已跑完（无队列 / 无延迟）
		/// ——与 `Application::Create` 手动派发 `WindowCreatedEvent` 同款先例。
		/// ⚠️ 与 `Release()` 的区别：`Release()` 是**销毁句柄**（资源层，幂等），
		/// `RequestClose()` 是**请求**（语义层，可被拦截 / 可被拒绝——拦截方不调 `Release()` 即可）。
		/// @pre 无（Show 前后均可调用——语义层请求不依赖窗口可见性）
		void RequestClose();

		/// @brief 动画统一 tick 到达入口（9.6；Application::OnTimer 保留 timerId 分支直调——不经焦点派发链）
		/// @details 计算 steady_clock 真实 elapsed（d3）转调 m_animationManager.Tick(elapsed)（d9 参数化）；
		/// Window 纯转发，零动画逻辑
		void OnAnimationTick();

		/// @brief 获取本窗口动画管理器（9.6；控件经 protected GetWindow() 访问——S1 状态色过渡入口）
		AnimationManager& GetAnimationManager() noexcept;

		/// @brief 设置鼠标捕获控件（5.4.2 隐式捕获：Down 命中即捕获；Up 后释放）
		/// @param widget 捕获目标（后续 MouseMove/Up 直接派发给它，跳过 HitTest）；nullptr 释放
		void SetCaptureWidget(Widget* widget);

		/// @brief 获取当前鼠标捕获控件（无捕获返回 nullptr）
		Widget* GetCaptureWidget() const noexcept;

		/// @brief 键盘按键按下入口（5.4.4；Application::OnKeyDown 路由到这里）
		/// @details Tab → FocusNext（框架拦截，焦点导航是 Window 职责）；否则派发给焦点控件
		void HandleKeyDown(const KeyDownEvent& event);

		/// @brief IME 组合窗口定位（5.6；翻译器 WM_IME_START/COMPOSITION 直调）
		/// @details MVP：焦点控件是 TextBox 时，把候选窗口移到光标位置
		/// （TextBox 给客户区坐标 → 转调 m_platformWindow->UpdateTextInputCaret）。
		/// 非 TextBox 焦点直接返回（fail-safe：IME 交系统默认行为，不写错位置）。
		/// dynamic_cast<TextBox*> 为 Phase 5 遗留债务（7.1.1 不处理——EditableTextWidget 以后做）。
		void NotifyIMEComposition();

		/// @brief IME 组合串内容更新（8.5.1；平台层 OnIMECompositionUpdate 回调转发）
		/// @details 转发焦点 TextBox：更新组合状态（模型 B——覆盖 m_text 临时区间）。
		/// dynamic_cast<TextBox*> 为既有债务（同 NotifyIMEComposition——EditableTextWidget 以后做）。
		void NotifyIMECompositionUpdate(const std::string& compositionText);

		/// @brief IME 组合提交（8.5.1；平台层 OnIMECompositionCommit 回调转发）
		/// @details 转发焦点 TextBox：组合区间转正式文本 + 进 Undo（C3/C7 契约）。
		void NotifyIMECompositionCommit(const std::string& resultText);

		/// @brief 更新文本输入插入点位置（5.6 v1.0.3：系统 caret + IMM 双通道；7.1.3 参数升级 CaretGeometry）
		/// @details TextBox 光标变动/IME 组合时调用——薄转发 m_platformWindow
		/// （平台实现：SetCaretPos + ImmSetCompositionWindow，客户区坐标语义封装在平台层；
		/// visible=逻辑可见性——false 平台层 HideCaret）。
		/// @param geometry 插入点几何（客户区坐标，TextBox 零平台依赖）
		void UpdateTextInputCaret(const CaretGeometry& geometry);

		/// @brief 销毁文本输入插入点（TextBox 失焦时调用——薄转发 m_platformWindow）
		void DestroyTextInputCaret();

		// ── Hover 状态机（9.5 R4）────────────────────────

		/// @brief 更新 Hover 状态机（Application::OnMouseMove 调用——唯一入口）
		/// @param newTarget HitTest 命中的新目标（nullable）
		/// @pre newTarget == nullptr 或 IsWidgetInTree(newTarget) == true（调用方保证——HitTest 结果必然属于当前 Window Tree）
		/// @details 委托 m_hoverTracker（纯逻辑单元——方案 A 提取，Window 零平台依赖）
		void UpdateHoverState(Widget* newTarget);

	private:

		// ── ★ 审计 #59 / H6：非拥有 Widget 指针的失效清理（统一注销入口）──────
		// 背景（`framework-implementation-audit.md` §7.1 / H6）：框架有三处非拥有 Widget 指针
		// （`m_focusedWidget` / `m_captureWidget` / `m_hoverTracker` 的 `m_hoverWidget`），
		// 而 `Widget::RemoveChild` 只清 `m_parent`、`~Widget` 是 default ⇒ 三处都可能悬垂。
		// 三条 UAF 路径（审计原文）：① 丢弃 RemoveChild 返回值 ⇒ 下次按键打在死对象上；
		// ② 同上且是捕获目标 ⇒ `OnMouseMove` 打在死对象上；③ 同上且是 hover 目标
		// ⇒ `HoverTracker::IsInTree` 打在其上。
		// ★ **定线结论（#59，2026-10-12）**：取「**摘树时统一注销**（B）+ 建立时校验（C）」，
		//   而非「`~Widget` 通知所属 Window」。理由与被否决方案见 `roadmap-deferred.md` #59 行。
		// ★ **为什么这两个方法是 private + `friend class Widget`**：唯一外部调用者是
		//   `Widget::RemoveChild`（与 `Widget::SetWindow` 的 private + `friend class Window`
		//   互为镜像的既有先例）⇒ **公共 API 零新增**（最小 API 面）。

		/// @brief 注销落在某子树内的焦点/捕获/hover 登记（★ 摘树方在清除父指针**之前**调用）
		/// @param subtreeRoot 即将脱树的子树根（`nullptr` = no-op）
		/// @details 三个登记各自的清理语义**不同**——这正是必须集中的原因（散落三处必漂移）：
		///   - `m_focusedWidget`：置空，**不补发** `OnFocusLost`；
		///   - `m_captureWidget`：置空，**不补发** Up；
		///   - hover：委托 `HoverTracker::ForgetSubtree`（同样**不补发** Leave——契约 C）。
		///   ★ **为什么一律不补发**：脱树是「**异常失效**」而非「正常离开/失焦」——对象已不在
		///     树上，却收到"你失焦了 / 鼠标离开了"只会制造语义歧义；且补发意味着在**析构路径**
		///     上回调用户代码（可重入树操作 ⇒ 迭代中断）。与 hover 契约 C 的既有先例一致
		///     （`HoverTracker.cpp:18` 同款判据），故三者统一。
		///   ⚠️ **判据是「落在子树内」而非「等于子树根」**：焦点/捕获常常是深层后代
		///     （如 ScrollView 里的 TextBox），只比根指针会漏。
		friend class Widget;   ///< 授权 `Widget::RemoveChild` 调 ForgetSubtree（镜像 SetWindow 的先例）

		void ForgetSubtree(const Widget* subtreeRoot) noexcept;

		/// @brief 某 Widget 是否仍在当前窗口的 Widget 树内（★ 登记建立时的校验判据）
		/// @param widget 待判定指针（`nullptr` ⇒ false）
		/// @details ★ 用途 = 补 Release 下 `SetFocusedWidget` / `SetCaptureWidget` 的**断言洞**
		///          （§7.3 同族：Debug 有 `FRAMEWORK_ASSERT`、Release 无兜底）。
		///          ⚠️ **边界（必须写明）**：本方法靠**父链上溯**判定 ⇒ 对**已 free 的悬垂指针
		///          **无效**（上溯即 UAF）。它防的是「已脱树但**仍存活**」的对象，**不防**悬垂
		///          ——后者由 `ForgetSubtree` 在摘树时消除（治因）；本判据治果。
		[[nodiscard]] bool IsWidgetInTree(const Widget* widget) const noexcept;

		// ── 构造权限（B1：所有权契约的编译期基础）────────────────────────────
		/// @param app      所属 Application（B2：**引用**——「无主窗口」在语法上不存在）
		/// @param title    窗口标题
		/// @param width    窗口总宽度（含边框和标题栏）
		/// @param height   窗口总高度（含边框和标题栏）
		/// @param services 渲染服务（默认 GDIBackend+GDITextMeasurer；测试/未来可注入其他后端）
		/// @pre **框架外部不可直接构造**——构造权限授予 Application（`friend class Application`）；
		///      `Application::Create()` 是**当前唯一实际构造入口**（构造即登记，两者不可分离）。
		/// @details 构造权限的粒度说明：`friend class Application` 授予的是**整个 Application 类**，
		///          不是单个成员函数——因此准确表述是「框架外无法构造 + Application 拥有构造权限」，
		///          而非「只有 Create() 能构造」。
		Window(Application& app,const std::string&title,int width,int height,
		       RenderServices services = CreateDefaultRenderServices());

		friend class Application;   ///< 构造权限（B1）

		// ── PlatformWindowHost 实现（7.1.1：平台事件 → 框架响应）──

		/// @brief 绘制请求（WM_PAINT）→ 帧编排
		void OnPaint() override;

		/// @brief 客户区尺寸变化（WM_SIZE）→ RootWidget 尺寸同步
		void OnResized(int width, int height) override;

		/// @brief 窗口移动/缩放结束（WM_EXITSIZEMOVE）→ 销毁+重建文本插入点（IME 归位）
		void OnExitSizeMove() override;

		/// @brief 事件来源窗口（翻译器构造 Event 需 Window*）
		Window* GetWindow() const noexcept override;

		/// @brief 事件转发（7.1.2 Dispatch 一级：翻译器 → 框架契约 → 本方法）
		/// @details Transitional adapter——当前转发 m_application.OnEvent；
		/// 最终派发目标可能随 7.1.5 Application 解耦变化（可能直接 EventRouter）
		void OnEvent(const Event& event) override;

		/// @brief 客户区可交互命中查询（Phase 13 R2——PlatformWindowHost 契约实现）
		/// @details 转 RootWidget::HitTest → Widget::ConsumesMouseInput（平台层不认识 Widget）
		bool IsClientInteractiveAt(int x, int y) const noexcept override;

		/// @brief 系统鼠标捕获已被夺走（★ 审计 #60 / C3：PlatformWindowHost 契约实现）
		/// @details 平台层收到 `WM_CAPTURECHANGED` / `WM_CANCELMODE` / `WM_KILLFOCUS` 时上报。
		///          本实现**只清 `m_captureWidget`**：不回调平台（捕获已不在本窗口）、
		///          **不补发 Up**（异常失效 ≠ 正常抬起——与 #59 摘树注销同族语义）。
		///          修复前无此通路 ⇒ 丢 Up 后框架卡在按下态，只能等用户下一次任意点击自愈。
		void OnCaptureLost() override;

		/// @brief 光标形态查询（★ #72-②：PlatformWindowHost 契约实现）
		/// @details 转 RootWidget::HitTest → Widget::GetCursor（命中控件自述）；
		///          无命中 / RootWidget 未就绪 = Arrow（与 IsClientInteractiveAt 同款守卫）。
		CursorShape OnQueryCursor(int x, int y) const noexcept override;

		/// @brief 鼠标已离开窗口客户区（★ #72-③：PlatformWindowHost 契约实现）
		/// @details = `UpdateHoverState(nullptr)`——正常离开语义（区别于 #59 的脱树
		///          异常失效不补发）：对最后悬停控件派发 `OnMouseLeave` 并清 hover，
		///          契约 D 的 Leave → 后续 Enter 顺序由 HoverTracker 保证。
		void OnMouseLeftWindow() override;

		/// @brief IME 组合发生（7.1.2 方案 B：平台层状态同步区上报，非事件系统成员）
		/// @details 转发既有框架逻辑 NotifyIMEComposition（候选窗定位）
		void OnIMEComposition() override;

		/// @brief IME 组合串更新（8.5.1：Host 契约——平台层 GCS_COMPSTR 上报）
		/// @details 转发 NotifyIMECompositionUpdate（焦点 TextBox 更新组合状态）
		void OnIMECompositionUpdate(const std::string& compositionText) override;

		/// @brief IME 组合提交（8.5.1：Host 契约——平台层 GCS_RESULTSTR 上报）
		/// @details 转发 NotifyIMECompositionCommit（焦点 TextBox 组合转正式文本）
		void OnIMECompositionCommit(const std::string& resultText) override;

		/// @brief 帧编排（决策 41 改名，原 OnPaint）：clear→Paint→BeginFrame→Execute→EndFrame
		void PaintFrame();

		/// @brief 焦点导航（5.4.4）：树前序收集 CanFocus 控件，当前焦点按 direction 移动（循环）
		/// @param direction +1 正向（5.4 仅正向）；5.5 Shift+Tab 传 -1 反向
		void FocusNext(int direction = 1);

		Application& m_application;	///< 所属 Application（B2：引用——构造器初始化列表注入；「无主窗口」在语法上不存在）

		// ★★ Phase 20（崩溃修复）：**构造期回调可访问的成员，必须先于「回调源成员」构造**。
		// 背景：`m_platformWindow` 在**初始化列表**里构造，而 `CreateWindowExW` 期间系统就
		//   同步派发 `WM_SIZE` ⇒ 回调直达 `Window::OnResized`。此时若被回调访问的成员
		//   「声明在 m_platformWindow 之后」，它的**生命周期尚未开始** ⇒ 读它就是 **UB**。
		//   实测：主屏 125% DPI 下进程直接崩溃，错误码 **0xC000041D**
		//   = `STATUS_FATAL_USER_CALLBACK_EXCEPTION`（「用户回调内发生未处理异常」）。
		// ⇒ 把 `m_rootWidget` 提前声明：回调里读到的是**已构造的 nullptr**（判空合法且为假 ⇒ 安全跳过）。
		// ⚠️ 今后新增「构造期回调可能访问的成员」时，一律声明在此行之前。
		std::unique_ptr<Widget> m_rootWidget;	///< Widget 树的根节点（拥有所有权；★ **必须先于 m_platformWindow 构造**——构造期 `WM_SIZE` 回调会读它）
		std::unique_ptr<Widget> m_overlayRoot;	///< 浮层根节点（★ 必须早于 m_platformWindow 构造以防 WM_SIZE 崩溃 · Phase 42）

		std::unique_ptr<PlatformWindow> m_platformWindow;	///< 平台窗口（组合，非拥有创建；7.1.1）

		// 9.6：per-Window 动画管理器（能力接缝——构造注入 *m_platformWindow；
		// ⚠️ 声明在 m_platformWindow 后：初始化列表引用 *m_platformWindow 需其先构造）
		AnimationManager m_animationManager;	///< 动画管理器（9.6，表现层基础设施）

		std::chrono::steady_clock::time_point m_lastAnimationTick{};	///< 动画 elapsed 锚点（timer 启动钩子重置）

		Widget* m_focusedWidget = nullptr;	///< 当前拥有键盘焦点的 Widget（非拥有指针）

		Widget* m_captureWidget = nullptr;	///< 当前鼠标捕获控件（5.4.2，非拥有指针）

		HoverTracker m_hoverTracker;			///< Hover 状态机（9.5 R4 方案 A：纯逻辑单元——构造后 SetTreeRoot(m_rootWidget.get())）

		// 7.1.4：能力接口分离（用户决策）——绘制/测量各自独立对象（unique_ptr）；
		// ⚠️ m_renderBackend 必须声明在 m_renderer 前（Renderer 持 RenderingBackend&，初始化列表绑定）
		std::unique_ptr<RenderingBackend> m_renderBackend;	///< 绘制能力（GDIBackend——声明在 m_renderer 前！）

		std::unique_ptr<TextMeasurer> m_textMeasurer;	///< 测量能力（GDITextMeasurer）

		Renderer m_renderer;	///< 渲染执行器（引用 *m_renderBackend，决策 34）

		CommandBuffer m_commands;	///< 命令缓冲（决策 4：Window 持有跨帧复用）

		/// 窗口客户区底色（Phase 18）——**唯一默认值来源**：清屏色只在这里给出，
		/// 每帧经 `m_renderer.BeginFrame(m_backgroundColor)` 传给后端（后端不持有默认值）。
		Color m_backgroundColor = Color::White();

		// ── Phase 32：窗口衬底（决策层状态——应用事实在 PlatformWindow）──────

		BackdropMode m_backdropRequested = BackdropMode::None;   ///< 请求态（持久意图——D32-C）
		Color m_backdropTint{ 0.0f, 0.0f, 0.0f, 0.0f };          ///< 雾面色调（None 模式下无语义）
		bool m_shown = false;   ///< Show() 调用事实（配置期闸门判据——同平台 m_shown 语义：「API 调用事实」非「系统当前可见」）

		// ── Phase 32：衬底实际态 → 后端 的下发缓存（变化才下发——SyncBackdropSurface）──
		bool m_backdropSurfaceSynced = false;   ///< 尚未向 renderer 下达过（首帧必下发）
		BackdropMode m_backdropModePushed = BackdropMode::None;   ///< 最近一次下发的模式
		std::uint32_t m_backdropClearPushed = 0;   ///< 最近一次下发的清屏色（AABBGGRR）

		/// @brief 衬底实际态 → renderer（Phase 32 D32-H——PaintFrame 帧首调用；变化才下发）
		void SyncBackdropSurface();

		// ── Phase 42：浮层根与 Light Dismiss 内部成员 ──────────────────────
		struct OverlayEntry {
			Widget* widget = nullptr;                       ///< 浮层节点
			OverlayOptions options;                         ///< 配置选项
			Widget* ownerOverlay = nullptr;                 ///< 逻辑父浮层
			Widget* previousFocus = nullptr;                ///< 打开前持焦控件
			bool stale = false;                             ///< ★ 所引控件已失效，待帧末更新时关闭
			bool closing = false;                           ///< 正在播关闭动画（逻辑已关闭，不参与命中/焦点）
			float opacity = 1.0f;                           ///< 当前渲染透明度 [0, 1]
			float slideOffsetX = 0.0f;                      ///< 当前滑入/滑出偏移 X
			float slideOffsetY = 0.0f;                      ///< 当前滑入/滑出偏移 Y
			AnimationToken animToken;                       ///< 显隐过渡动画令牌
		};

		/// @brief 查找浮层记录项（按 widget 指针；找不到返回 nullptr）
		OverlayEntry* FindOverlayEntry(const Widget* widget) noexcept;
		const OverlayEntry* FindOverlayEntry(const Widget* widget) const noexcept;

		/// @brief 判断浮层节点是否处于关闭动画中
		bool IsOverlayClosing(const Widget* widget) const noexcept;

		/// @brief 绘制浮层树（按条目应用透明度乘数与滑入/滑出位移）
		void PaintOverlayTree(PaintContext& ctx);

		/// @brief 完成浮层关闭：从层容器摘除、入延迟销毁队列并触发 onClosed
		void FinalizeOverlayClose(Widget* target);

		/// @brief 窗口级统一命中测试（同源服务于 FindTargetWidget / IsClientInteractiveAt / OnQueryCursor）
		Widget* HitTestWindow(int x, int y) const noexcept;

		/// @brief 检查节点是否属于某个子树
		bool IsWithinSubtree(const Widget* node, const Widget* subtreeRoot) const noexcept;

		/// @brief 重新计算跟随锚点的浮层位置（带同值守卫）
		void UpdateOverlayPositions();

		/// @brief 是否有可见的浮层子节点
		bool HasVisibleOverlays() const noexcept;

		/// @brief 获取最高非空层级中最后加入的顶层活动浮层
		OverlayEntry* GetTopActiveOverlay() noexcept;

		Panel* m_normalLayer = nullptr;    ///< 普通浮层容器（Panel 语义）
		Panel* m_modalLayer = nullptr;     ///< 模态浮层容器（Panel 语义）
		Panel* m_tooltipLayer = nullptr;   ///< Tooltip浮层容器（Panel 语义）
		std::vector<OverlayEntry> m_overlayEntries; ///< 浮层记录项
		std::vector<std::unique_ptr<Widget>> m_pendingDestroyOverlays; ///< 延迟销毁队列（防 UAF）
		bool m_isClosingOverlay = false;   ///< 重入守卫标志

};

}
