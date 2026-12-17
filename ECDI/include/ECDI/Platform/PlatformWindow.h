#pragma once

#include "ECDI/Core/Size.h"
#include "ECDI/Core/Rect.h"   // Phase 31：SetBounds/GetBounds 的几何类型
#include "ECDI/Core/Color.h"  // Phase 32：SetWindowBackdrop 的 tint 形参
#include "ECDI/Widget/CaretGeometry.h"
#include "ECDI/Window/ChromeMode.h"
#include "ECDI/Window/WindowBackdrop.h"   // Phase 32：BackdropMode / WindowBackdropState
#include "ECDI/Window/WindowLayer.h"
#include "ECDI/Window/WindowState.h"

#include <string>

namespace ECDI{

class PlatformWindowHost;   // 前置声明（构造注入 Host&）
class PlatformRenderContext;   // 前置声明（GetRenderContext 返回 const&——零 include 依赖，7.1.4）

/// @brief 平台窗口抽象（7.1）：平台负责"窗口存在"，框架负责"窗口里面发生什么"
/// @details Window 组合此接口——Window 不接触 HWND/创建细节；
/// 生命周期 + 平台能力（重绘请求/客户区查询/文本输入插入点）下沉。
/// 唯一实现：Win32PlatformWindow（X11/Wayland 只留接口，YAGNI）。
/// 零 Win32 类型——接口全部用框架层类型（Size/CaretGeometry），平台细节封装在实现内。
///
/// ★ 平台能力扩展惯例（Phase 12 R9 定稿——后续阶段加能力的模板，D-SEAM-1）：
///   ① PlatformWindow 加一个能力 virtual（本文件——接口即契约，零消息号）；
///   ② Window 加公共方法透传（Window.h——应用层唯一入口）；
///   ③ 平台消息在具体实现的消息循环内消化（如 Win32PlatformWindow::HandleMessage
///      状态同步区——不进 WindowMessageHandler 翻译器，除非它产生 Framework Event）。
/// 三步都不新建接缝类/消息注册机制——「惯例而非抽象」（R9 裁决）。
/// 先例：Phase 12 的 SetChromeMode/SetWindowLayer/Minimize/Maximize/Restore。
class PlatformWindow{
public:
	virtual ~PlatformWindow() = default;

	/// @brief 显示窗口
	virtual void Show() = 0;

	/// @brief 销毁底层窗口句柄（幂等——重复调用返回 true 不报错）
	virtual bool Release() noexcept = 0;

	/// @brief 请求重绘整个客户区（异步可合并——契约语义，非平台细节）
	virtual void Invalidate() = 0;

	/// @brief 客户区尺寸（框架层 Size，非 Win32 RECT——类型封装在实现内）
	virtual Size GetClientSize() const = 0;

	/// @brief 窗口当前 DPI 缩放比（Phase 20 R7 / G4；1.0 = 100%）
	/// @return 窗口所在显示器的 DPI ÷ 96（1.0 / 1.25 / 1.5 / 2.0 …）；
	///         **查询失败 ⇒ 1.0**（与 G5「dpi == 96 ⇒ DIP == 像素」的恒等退化一致）
	/// @details 事实来源在平台层（Win32 实现取 `GetDpiForWindow`）——沿 **D-SEAM-1
	///          平台能力扩展惯例**：本接口加能力 virtual（接口即契约，零消息号），
	///          `Window` 薄转发为应用层唯一入口，平台消息在实现内消化。
	/// @note **单位语义**：公共 API 恒为 DIP（Phase 20 Q1）——本方法返回的是
	///       「DIP 与物理像素之间的**缩放比**」，不是像素值本身。
	virtual float GetDpiScale() const noexcept = 0;

	/// @brief 平台渲染上下文（7.1.4：后端经此拿平台句柄——"参数识别"→"平台返回"，
	/// Window 层零识别；识别发生在平台实现内部 static_cast）
	virtual const PlatformRenderContext& GetRenderContext() const = 0;

	/// @brief 更新文本输入插入点（5.6 双通道：系统 caret + ImmSetCompositionWindow；
	/// 7.1.3 参数升级 CaretGeometry——插入点矩形 + 逻辑可见性）
	/// @param geometry 插入点几何（框架层 CaretGeometry，非 Win32 类型；坐标系语义封装在实现内）
	virtual void UpdateTextInputCaret(const CaretGeometry& geometry) = 0;

	/// @brief 销毁文本输入插入点（幂等）
	virtual void DestroyTextInputCaret() = 0;

	/// @brief 从系统剪贴板读取文本（8.5.1；平台能力——UTF-8，转换封装在实现内）
	/// @return 空字符串 = 剪贴板无文本数据（或非文本格式）
	virtual std::string GetClipboardText() const = 0;

	/// @brief 写入文本到系统剪贴板（8.5.1；UTF-8）
	/// @param text 待写入文本（空串 = 清空剪贴板——调用方负责避免误清）
	virtual void SetClipboardText(const std::string& text) = 0;

	/// @brief 启动周期定时器（8.5.1；通用平台能力——ID 语义由调用方定义，平台不知道业务）
	/// @param timerId    定时器标识（调用方自定义；重复 Start 同 id = 重置周期）
	/// @param intervalMs 触发间隔（毫秒）
	virtual void StartTimer(int timerId, unsigned int intervalMs) = 0;

	/// @brief 停止定时器（幂等——未启动/已停止返回无动作）
	virtual void StopTimer(int timerId) = 0;

	// ── ★ 审计 #60 / C3：真实鼠标捕获（Win32 `::SetCapture` / `::ReleaseCapture`）────

	/// @brief 建立 / 释放**系统级鼠标捕获**（★ Critical 缺陷 C3 的修复落点）
	/// @param capture `true` = `::SetCapture`（后续鼠标消息全部路由到本窗口，**含客户区外**）；
	///                `false` = `::ReleaseCapture`
	/// @details ★★ **为什么需要它（缺陷本体）**：修复前框架的「隐式捕获」是**纯框架记账**
	///   （`Window::SetCaptureWidget` 只赋值一个指针），**OS 层从未被告知** ⇒ 两个后果：
	///   ① **拖拽/滚条越出客户区即失效**（收不到 `WM_MOUSEMOVE`）——**无自愈路径**，是本条核心；
	///   ② 丢 Up（Alt+Tab / 右键菜单抢捕获等）后框架卡在按下态，直到**下一次任意点击**才自愈
	///      （`OnMouseButtonDown` 无条件重设捕获）。
	/// ★ **默认实现 = no-op**（**非纯虚**——沿 Phase 32 `SetWindowBackdrop` 的 S7 先例）：
	///   既有实现者**零改动**（`Win32PlatformWindow` override；`AnimationTests` /
	///   `ProgressBarTests` 两个测试替身不感知鼠标捕获，保持 no-op 即语义正确
	///   ——它们不产生真实鼠标消息）。
	/// ★ **职责边界**：本方法只「告诉 OS」。**框架侧登记**（`Window::m_captureWidget`）
	///   仍由 `Window::SetCaptureWidget` 维护——两者是**同一次调用的两半**（见其实现）。
	virtual void SetMouseCapture(bool capture)
	{
		(void)capture;
	}

	// ── Phase 12：WindowChrome / 窗口层级（配置期——Window 构造后 / Show() 前）──

	/// @brief 设置窗口 chrome 形态（R1）
	/// @param mode 目标形态
	/// @details **仅配置期生效**（初设决策 D1，见 §9.1）——
	/// Show() 之后调用记 Warning 日志并忽略（不抛异常）。
	/// ⚠️ **一次确定**（详设 D-CHROME-1）：配置期内重复调用（无论同值异值）一律
	/// Warning + 忽略——避免「Borderless → Normal」这类会与 frame 状态失同步的切换。
	virtual void SetChromeMode(ChromeMode mode) = 0;

	/// @brief 设置自定义标题栏高度（R3；逻辑坐标 DIP）
	/// @param height 标题栏高度（逻辑坐标；<= 0 视为 0——允许应用完全放弃 HTCAPTION 拖动区）
	virtual void SetCaptionHeight(int height) = 0;

	/// @brief 设置缩放热区宽度（R3；逻辑坐标 DIP）
	/// @param inset 四边/四角的命中测试宽度（逻辑坐标；<= 0 视为 0——完全禁用边缘缩放）
	virtual void SetResizeInset(int inset) = 0;

	/// @brief 设置窗口层级档位（R10）
	/// @param layer 目标档位
	/// @details **Bottom** 档持续维护普通窗口层底部位置；**Desktop** 档持续维护
	/// 「紧贴桌面窗口正上方」（Win+D 后仍可见）——两者均由 Win32 实现经
	/// `WM_WINDOWPOSCHANGING` 维护。切回 Normal 时停止维护（不主动改变当前 z 序——
	/// 交系统自然演化）。
	virtual void SetWindowLayer(WindowLayer layer) = 0;

	// ── ★ REQ-13：窗口最小尺寸（几何下限——系统改尺寸**之前**的一道闸）────

	/// @brief 设置窗口最小尺寸（客户区**逻辑坐标 DIP**；<= 0 = 该轴不设下限）
	/// @param width  客户区最小宽度（DIP）
	/// @param height 客户区最小高度（DIP）
	/// @details ★★ **为什么需要它**：本框架此前对窗口缩放下限**没有任何约束力**——
	///   系统只认 `WM_GETMINMAXINFO` 的 `ptMinTrackSize`，而框架既不处理该消息、也没有
	///   任何最小尺寸 API（全仓 `MinSize|MinimumSize|MinTrack` 零命中）。应用层唯一能做的
	///   就是「先让它变小、再在 resize 回调里推回下限」——表现为拖拽边框时的**一次回弹**，
	///   且拖拽过程中窗口确实到过下限以下（消费者 ECDI_fake_harness 为此立了 REQ-13，
	///   其 `ClampToMinimum` 就是这个绕行）。下限必须在**尺寸被应用之前**生效。
	/// @note **单位与口径**：客户区（与 `GetClientSize` 同口径）+ DIP（Phase 20 Q1）。
	///   ★ 与 `Create(width, height)` / `SetBounds` 的**整窗**口径**不同**，理由有二：
	///   ① 应用推理的是「内容至少多宽多高」，不是「含边框的窗口多大」；
	///   ② 客户区↔整窗的换算是**框架规则**（`WM_NCCALCSIZE` 是框架行为），留在框架内
	///      才不会被应用层复制成第二份真相（与 REQ-12 的收敛原则同族）。
	/// @note **运行期有效**（Show() 前后均可）——与 chrome 四件套（配置期**一次确定**）
	///   不同：下限只是被**读取**的配置，不参与布局/外观的一次性决策，没有需要一次确定的状态。
	/// @note **只登记，不主动改变当前尺寸**：当前已低于下限时，下一次几何变更（用户拖拽 /
	///   程序化 `SetWindowPos`）才被夹住；本方法不替应用偷偷放大窗口。
	/// @note 落实点是**两条互补路径**（均有实测，见 `.cpp` 的 WM_GETMINMAXINFO 注释）：
	///   ① `WM_GETMINMAXINFO` 的 `ptMinTrackSize`——系统在**应用之前**夹住，原生拖拽与
	///      程序化 `SetWindowPos` 都吃，拖拽过程零回弹；
	///   ② `WM_WINDOWPOSCHANGING` 的 cx/cy 夹——**与窗口样式无关**的那一半（无 sizing
	///      frame 的窗口上，系统根本不查 WM_GETMINMAXINFO）。
	///   ⚠️ 已知缺口：调用方带 `SWP_NOSENDCHANGING` 调 `SetWindowPos` 时两条路径都被跳过
	///   （系统不问、我们也不被通知——该标志的语义就是「别问我」）。
	virtual void SetMinimumSize(int width, int height) = 0;

		// ── Phase 32：窗口衬底（带默认实现——S7 硬契约：既有实现者零改动）──────

		/// @brief 设置衬底配置（Phase 32——详设 D32-A/R）
		/// @param mode 请求的衬底模式（Degraded 已在 Window 层拦截，不会到达此处）
		/// @param tint 雾面色调（平台在 Show()/重应用时消费——D32-Q）
		/// @details ★ **默认实现 = no-op，语义是「该平台未实现此能力」**（外部评审 P2-6），
		/// 而非「已成功应用 None」——查询经 GetWindowBackdropState 的 applied 区分。
		virtual void SetWindowBackdrop(BackdropMode mode, const Color& tint)
		{
			(void)mode;
			(void)tint;
		}

		/// @brief 查询衬底应用状态（Phase 32——实际态 = 最近一次应用结果，D32-C/M）
		/// @details 默认实现返回 `{None, None, false}` = 平台未实现此能力（applied 恒 false）。
		[[nodiscard]] virtual WindowBackdropState GetWindowBackdropState() const noexcept
		{
			return WindowBackdropState{ BackdropMode::None, BackdropMode::None, false };
		}

		// ── Phase 12：窗口状态（运行期——**Show() 之后**才有效）──────────
	// @pre 运行期契约（初设 v1.3）：Show() 之前调用记 Warning 并忽略；
	//      与配置期四件套**对称**（配置期 = Show 前有效 / 运行期 = Show 后有效）。

	/// @brief 最小化窗口（R7）——薄封装 ShowWindow(SW_MINIMIZE)
	/// @pre Show() 之前调用记 Warning 并忽略（运行期 API——见初设 §9.2）
	virtual void Minimize() = 0;

	/// @brief 最大化窗口（R7）——薄封装 ShowWindow(SW_MAXIMIZE)
	/// @pre 同 Minimize
	virtual void Maximize() = 0;

	/// @brief 还原窗口（R7）——薄封装 ShowWindow(SW_RESTORE)
	/// @details 最小化态 → 还原到原尺寸；最大化态 → 还原到最大化前尺寸（系统语义）。
	/// @pre 同 Minimize
	virtual void Restore() = 0;

	// ── Phase 13：窗口状态查询（R3——**事实来源在本层**）────────────────

	/// @brief 查询当前窗口状态（Phase 13 R3）
	/// @details 与 `WindowStateChangedEvent` 互补：事件回答「变成了什么」，本查询回答「现在是什么」。
	/// 事实的唯一来源在平台层（`WM_SIZE` 时由 `IsIconic` / `IsZoomed` 判定并缓存）——**纯虚**。
	virtual WindowState GetWindowState() const noexcept = 0;

	// ── Phase 14：窗口显示控制 / 文件拖入（运行期——Show() 之后有效）────

	/// @brief 隐藏窗口（R12——Show 的对称；**不销毁 HWND**）
	/// @details 与 Release() 的语义边界：Hide = 资源存活仅不可见（可再 Show）；
	/// Release = 销毁 HWND（不可逆）。**不改 m_shown**（运行期标记不因隐藏回退）。
	/// @pre Show() 之前调用记 Warning 并忽略（与 Minimize 同组）
	virtual void Hide() = 0;

	/// @brief 启用 / 停用本窗口的文件拖入（R8；默认关闭）
	/// @details 平台实现为 DragAcceptFiles 薄封装；幂等、可重复调用。
	/// @pre Show() 之前调用记 Warning 并忽略（O-3 拍板：运行期分组——架构一致性选择）
	virtual void SetFileDropEnabled(bool enabled) = 0;

	// ── Phase 22：启动尺寸的落实（`Create` 末尾 + `Show()` 两处调用）────────

	/// @brief 按当前窗口 DPI，把 `Create` 阶段记录的「启动 DIP 总尺寸」落实到物理尺寸
	/// @details 语义：「**`Window` 已完成构造，现按当前平台 DPI 应用 `Create` 阶段记录的
	///          DIP 总尺寸**」。★ 本方法**同时**刷新翻译器 DPI —— **两者必须同源**
	///          （契约 C9）：尺寸换算用 `DipToPixels(w, dpi)`，翻译器用**同一个** `dpi`
	///          把消息坐标折成 DIP；二者取自不同时刻则「几何」与「命中判定」会按
	///          不同 DPI 换算（Phase 22 初设 §2.4）。
	/// @pre 调用时机 = `Window` **完全构造之后**（`Application::Create` 内）——
	///      ★ 构造期调用会同步派发 `WM_SIZE` 撞上未构造成员 = UB（见实现的构造处注释）。
	///      窗口句柄有效性由实现内自行守卫。
	/// @pre ★ **未设置启动尺寸（`0`）⇒ 直接返回**——★ **刻意**：「无启动尺寸 ⇒
	///      **连 DPI 也不刷**」是**沿用既有行为**、**零语义变化**（契约 **C10**）。
	///      理由 = 本阶段的对象是「`Create` 的启动几何」，**不是泛化的 DPI 同步**。
	/// @note **幂等**：尺寸已正确 ⇒ 底层 `SetWindowPos` 为 no-op —— ★ **实测连
	///       `WM_SIZE` 都不派发**（需求稿 §1.7），故 `Show()` 里的复核调用**零运行期成本**。
	/// @note 本方法只落实**构造期启动尺寸**（契约 C4 尺寸来源），不是通用的运行期改尺寸
	///       入口——运行期改边界走 Phase 31 `SetBounds`（见下）。（原注「不提供运行期
	///       改窗口尺寸」写于 Phase 22，Phase 31 落地后已过时——#74 注释级勘误。）
	virtual void ApplyStartupSize() = 0;

	// ── Phase 31：窗口几何读写（运行期——**`Create` 返回后**即可用）──────────

	/// @brief 设置窗口边界（★ **请求语义**——系统可调整，读回见 `GetBounds`）
	/// @param bounds **屏幕坐标**（DIP）：左上角 + **总尺寸（含边框与标题栏）**——
	///        与 `Application::Create(width, height)` **同口径**。
	///        ★ `x/y` **可为负**（多屏布局）；`width/height` **必须为正**。
	/// @details ★ **一次平台调用同时提交位置与尺寸**——消除框架**主动制造**的中间状态。
	///          ★ **不承诺**系统不派发中间消息（`SetWindowPos` 可**同步派发 `WM_SIZE`**）。
	///          ★ **非法输入拒绝**（非有限值 / 尺寸非正 / 超范围）⇒ Warning + 忽略。
	///          ★ **float 精度保留至最后一次取整**（不先截断到整数 DIP——那会额外丢一次精度）。
	/// @pre 无（★ 与 Minimize 组不同——`Create` 返回后即可用，**不要求 `Show()`**；
	///      依据 Phase 22 `ApplyStartupSize` 先例：完全构造后调 `SetWindowPos` 是安全的）
	virtual void SetBounds(const Rect& bounds) = 0;

	/// @brief 读取窗口边界（屏幕坐标、DIP、含边框总尺寸）
	/// @details **如实反映系统当前值**（非「上次 `SetBounds` 的入参」）——
	///          二者不同属正常（系统调整 / DPI 变更 / 最大化）。量化为**整数 DIP**。
	/// @return 边界；**平台窗口未就绪 ⇒ 空 `Rect`**
	[[nodiscard]] virtual Rect GetBounds() const = 0;

	// ── ★ REQ-19-B：系统文件管理器定位 / 外部默认程序打开（S7 默认实现——既有替身零改动）──

	/// @brief 在系统文件管理器中显示并选中指定路径（UTF-8）
	/// @return true = 已成功拉起文件管理器；false = 路径非法或平台调用失败
	[[nodiscard]] virtual bool RevealInFileManager(const std::string& path)
	{
		(void)path;
		return false;
	}

	/// @brief 使用系统默认程序打开外部目标（URL 或文件/目录路径，UTF-8）
	/// @return true = 已成功拉起；false = 目标非法或平台调用失败
	[[nodiscard]] virtual bool OpenExternal(const std::string& target)
	{
		(void)target;
		return false;
	}
};

}
