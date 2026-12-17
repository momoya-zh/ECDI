#pragma once

#include "ECDI/Platform/PlatformWindow.h"
#include "ECDI/Platform/PlatformWindowHost.h"
#include "ECDI/Window/ChromeMode.h"
#include "ECDI/Window/WindowBackdrop.h"   // Phase 32：BackdropMode / WindowBackdropState
#include "ECDI/Window/WindowLayer.h"
#include "ECDI/Window/WindowState.h"
#include "Platform/Win32/Win32RenderContext.h"
#include "Platform/Win32/WindowMessageHandler.h"

#include <Windows.h>
#ifdef DrawText
#undef DrawText   // Win32 宏防护：DrawText → DrawTextW 会污染公共头的方法名（与 GDIBackend.h 同款）
#endif

#include <string>

namespace ECDI{

/// @brief Win32 平台窗口实现（7.1.1 唯一实现）
/// @details 承载全部 Win32：窗口生命周期 / WindowProc / 消息处理 / 翻译器 / IME 平台调用。
/// 平台代码不再出现在框架类（Window）中——Window.h 零 Win32（V2 验收）。
/// 持 Host& 回调框架层（Platform 不认识框架具体类，只认识契约）。
/// 7.1.5：窗口类注册下沉（WindowClass::Instance()——窗口系统资源归窗口类自身）。
class Win32PlatformWindow final : public PlatformWindow{
public:

	/// @param host     Host 回调（框架契约）
	/// @param title    窗口标题（UTF-8，内部转 UTF-16）
	/// @param width    窗口总宽度（含边框和标题栏）
	/// @param height   窗口总高度
	/// @throws std::system_error CreateWindowExW 失败
	Win32PlatformWindow(PlatformWindowHost& host,
	                    const std::string& title, int width, int height);

	~Win32PlatformWindow() override;   ///< Release（幂等）

	void Show() override;
	bool Release() noexcept override;
	void Invalidate() override;
	Size GetClientSize() const override;
	const PlatformRenderContext& GetRenderContext() const override;   ///< 7.1.4：后端经此拿平台句柄
	void UpdateTextInputCaret(const CaretGeometry& geometry) override;
	void DestroyTextInputCaret() override;
	std::string GetClipboardText() const override;   ///< 8.5.1：剪贴板 capability（CF_UNICODETEXT + 转换封装）
	void SetClipboardText(const std::string& text) override;
	void StartTimer(int timerId, unsigned int intervalMs) override;   ///< 8.5.1：通用定时器（SetTimer）
	void StopTimer(int timerId) override;   ///< 8.5.1：StopTimer（KillTimer，幂等）

	/// @brief 建立/释放**系统级鼠标捕获**（★ 审计 #60 / C3：`::SetCapture` / `::ReleaseCapture`）
	/// @details 修复前全库从未调用这两个 Win32 API（审计全仓 grep 0 命中）⇒「隐式捕获」只是
	///          框架记账，拖拽越出客户区即失效。本 override 是**唯一**的真实捕获落点。
	///          ⚠️ 只在句柄有效时调用；`false` 时若本窗口并未持有捕获，`::ReleaseCapture`
	///          是安全的 no-op（系统语义）。
	void SetMouseCapture(bool capture) override;

	// ── Phase 12：WindowChrome / 窗口层级（配置期——Window 构造后 / Show() 前）──
	void SetChromeMode(ChromeMode mode) override;
	void SetCaptionHeight(int height) override;
	void SetResizeInset(int inset) override;
	void SetWindowLayer(WindowLayer layer) override;

	/// @brief 设置窗口最小尺寸（客户区 DIP；<= 0 = 该轴不设下限）——★ REQ-13
	/// @details 只登记（存 DIP，不冻结成像素——DPI 变化后同一份配置仍成立）；落点在
	///          `WM_GETMINMAXINFO`（ptMinTrackSize）与 `WM_WINDOWPOSCHANGING`（cx/cy 夹）。
	void SetMinimumSize(int width, int height) override;

	// ── Phase 32：窗口衬底（带默认实现的基类虚函数——配置存此处，应用在 Show/重应用）──
	void SetWindowBackdrop(BackdropMode mode, const Color& tint) override;
	[[nodiscard]] WindowBackdropState GetWindowBackdropState() const noexcept override;

	// ── Phase 12：窗口状态（运行期——Show() 之后才有效）──────────
	void Minimize() override;
	void Maximize() override;
	void Restore() override;

	// ── Phase 13：窗口状态查询（R3——返回 WM_SIZE 缓存的事实）──────────

	WindowState GetWindowState() const noexcept override;

	// ── Phase 20：DPI 感知（R7 / G4——查询族，与 GetClientSize 同族）──────────

	/// @brief 窗口当前 DPI 缩放比（1.0 = 100%）
	/// @return `GetDpiForWindow(m_hwnd) / 96.0f`；**查询失败 / 返回 0 ⇒ 1.0f**（恒等退化）
	/// @details 事实来源在**本层**（平台边界）——`Window::GetDpiScale` 薄转发到此处。
	float GetDpiScale() const noexcept override;

	// ── Phase 14：窗口显示控制 / 文件拖入 ──────────────────────────

	void Hide() override;
	void SetFileDropEnabled(bool enabled) override;

	// ── Phase 22：启动尺寸落实（`Create` 末尾 + `Show()` 两处调用）──────────

	/// @brief 按当前窗口 DPI 落实启动尺寸 —— ★ 含翻译器 DPI 同步（契约 C9；详见基类契约）
	/// @details 幂等；★ **未设置启动尺寸（`0`）⇒ 直接返回，连 `SetDpi` 也不执行**（契约 C10）。
	void ApplyStartupSize() override;

	// ── Phase 31：窗口几何读写（运行期——`Create` 返回后即可用）──────────

	/// @brief 设置窗口边界（★ 请求语义；契约见基类）——`SetWindowPos` 一次提交位置 + 尺寸
	/// @details ★ `SWP_NOZORDER`（z 序归 `WindowLayer` 维护）+ `SWP_NOACTIVATE`（不抢焦点）；
	///          **非法输入拒绝**（非有限 / 尺寸非正 / 超范围）⇒ Warning + 忽略；
	///          **float 精度保留至最后一次取整**（走 `DpiConversion` 的 float 重载）。
	/// @note ★ **不要求 `Show()`**（与 `Minimize` 组不同）——`Create` 返回后即可用
	void SetBounds(const Rect& bounds) override;

	/// @brief 读取窗口边界（屏幕坐标、DIP、含边框总尺寸——如实反映系统当前值）
	[[nodiscard]] Rect GetBounds() const override;

	// ── ★ REQ-19-B：系统文件管理器定位 / 外部默认程序打开 ──────────────

	/// @brief ShellExecuteW 测试缝类型（声明须在首个使用点之前——GCC 规则）
	using ShellExecuteFn = INT_PTR (*)(HWND hwnd, const wchar_t* verb, const wchar_t* file,
	                                   const wchar_t* params, int showCmd);

	[[nodiscard]] bool RevealInFileManager(const std::string& path) override;
	[[nodiscard]] bool OpenExternal(const std::string& target) override;

	void SetShellExecuteForTests(ShellExecuteFn fn){ m_shellExecute = fn ? fn : &ShellExecuteAdapter; }

	/// @brief 构造 `explorer.exe /select,"..."` 参数串（纯函数；非法字符返回空串）
	[[nodiscard]] static std::wstring BuildRevealExplorerArgs(const std::string& utf8Path);

	/// @brief 校验外部打开目标（拒绝空串、NUL 与 ASCII 控制字符）
	[[nodiscard]] static bool IsValidOpenExternalTarget(const std::string& target) noexcept;

	/// @brief DragFinish 测试缝类型（v1.1 拍板：函数指针——不出实现层、保 final）
	/// @details 声明必须位于首个使用点之前——GCC 对成员函数形参不做延迟名字查找
	/// （放在 private 区会令 MinGW 报 "'DragFinishFn' has not been declared"）
	using DragFinishFn = void (*)(HDROP hDrop);

	// ── 测试注入/观测（仅内部头——不进 Public API；条 51：seam 不出实现层）──

	HWND GetHwndForTests() const noexcept{ return m_hwnd; }

	void SetDragFinishForTests(DragFinishFn fn){ m_dragFinish = fn; }

	// ── Phase 16：桌面驻留层（D9 观测缝 + O3 纯函数）──────────────────────

	/// @brief 桌面钩子安装/卸除的观测缝（Phase 16 D9——**函数指针**形态，复刻 `DragFinishFn` 先例）
	/// @details `SetWinEventHook` 依赖**真实桌面环境**，自动化只能断言「装 / 卸被调用了」，
	/// 故以观测缝计数，不去 mock 系统 API（条 51：seam 不出实现层、保 `final`）。
	/// ⚠️ 声明必须位于其首个使用点（`SetDesktopHookObserverForTests` 的**形参类型**）之前——
	/// 与 `DragFinishFn` 同一教训：GCC 对成员函数形参不做延迟名字查找
	/// （若放在 private 区，MinGW 会报 has not been declared）。
	using HookObserverFn = void (*)(bool installed);

	/// @param fn 观测回调（`true` = 已装 / `false` = 已卸）；`nullptr` = 取消观测
	void SetDesktopHookObserverForTests(HookObserverFn fn){ m_hookObserver = fn; }

	/// @brief 把「档位 + 桌面句柄」映射为目标 z 序位置（**纯函数**——O3 定为 C 的落点）
	/// @param layer   当前档位
	/// @param desktop 桌面窗口句柄（仅 `Desktop` 档需要；其余档位忽略）
	/// @return `HWND_BOTTOM` = Bottom 档 ·「桌面窗口的上一位」= Desktop 档 ·
	///         **`nullptr` = 本次不修改**（Normal 档 / 桌面句柄无效 / 桌面已处 z 序最顶）
	/// @details ⚠️ **`nullptr` 是「跳过」哨兵，不是「插到最底」**——调用方必须显式判空，
	/// 绝不可把它直接交给 `SetWindowPos`（那会落到 `HWND_BOTTOM`，把 `Desktop` 档
	/// **意外降级**成 `Bottom`——K8 / 契约 C2 的核心）。
	/// @note **public static 的唯一目的是可被自动化测试直接覆盖**（C2 是本阶段最危险的路径）。
	/// 测试已 include 本内部头（`DropFilesTests.cpp:13` 先例）⇒ 零新文件、零测试缝；
	/// 且它不读实例状态 ⇒ 无副作用、可纯逻辑断言（T16-7）。
	static HWND ResolveTarget(WindowLayer layer, HWND desktop);

	/// @brief 静态窗口过程（应用层注册 WindowClass 用；GWLP_USERDATA 绑定本实例）
	static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

private:

	/// @brief 实例级消息处理（WindowProc 路由到这里）
	LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

	/// @brief 应用衬底（Phase 32 详设 D32-H——Show()/WM_DPICHANGED/WM_DWMCOMPOSITIONCHANGED 调用）
	/// @details 尝试 Acrylic ⇒ 成功 actual=Acrylic；解析失败/调用失败/系统不支持 ⇒
	///          **立即降级语义 actual=Degraded（绝不裸透）**；None ⇒ 已在位则 state=0 移除。
	///          动态解析 lazy + 缓存（失败也缓存——避免每次重试）；注入缝见 D32-N。
	void ApplyBackdrop();

	/// @brief WM_DROPFILES 处理（Phase 14——解析 HDROP → DragFinish → 抛事件，R9/R10/R11）
	void HandleDropFiles(HDROP hDrop);

	/// @brief DragFinish 测试缝实现（类型定义见上方 public 区——此处只留适配器与成员）
	static void DragFinishAdapter(HDROP hDrop);
	DragFinishFn m_dragFinish = &DragFinishAdapter;

	/// @brief ShellExecuteW 测试缝实现（类型定义见上方 public 区）
	static INT_PTR ShellExecuteAdapter(HWND hwnd, const wchar_t* verb, const wchar_t* file,
	                                     const wchar_t* params, int showCmd);
	ShellExecuteFn m_shellExecute = &ShellExecuteAdapter;

	/// @brief 最大化客户区校正（R4——rcWork 唯一基准，D-COMP-1：不引入补偿）
	void AdjustMaximizedClientRect(HWND hwnd, RECT& rcClient);

	/// @brief DWM 增强（R6——系统阴影 + Win11 圆角；失败容忍，仅日志不中断）
	void ApplyDwmEnhancements(HWND hwnd);

	// ── Phase 16：桌面驻留层（R1–R4）────────────────────────────────────

	/// @brief 目标 z 序位置（D8——按档位分流的**唯一**入口）
	/// @details 只做两件事：**判断是否要查桌面句柄**（仅 Desktop 档）+ 交给 `ResolveTarget`。
	/// 语义与返回值同 `ResolveTarget`（`nullptr` = 本次不修改）。
	HWND TargetInsertAfter() const;

	/// @brief 定位桌面窗口（D6 / D7——**不缓存**，每次即时重查）
	/// @return 桌面窗口句柄；`nullptr` = 不可用（explorer 重建窗口期 / 非交互式会话）
	static HWND FindDesktopWindow();

	/// @brief 本窗口是否已「紧贴桌面窗口正上方」（D8 判据——需求稿 §8.1② 的前置检查）
	/// @details ⚠️ **三态**（契约 C11）：`true` = 已在位 / `false` = 未在位 /
	/// **`true` = 不可判定**——不可判时返回 `true` 的语义是「**禁止无依据的 z-order 操作**」，
	/// **不是**「z 序已满足 C1」。名称保留（改成 `…OrCannotDetermine` 只会让调用点更难读）。
	bool IsDirectlyAboveDesktop() const;

	/// @brief 把窗口重新插到桌面窗口正上方（内部**先判在位**，已在位则什么都不做）
	/// @details Phase 16 A5：本判据在**外壳抬桌面之前**也为真（实测）⇒ 「已在位」可能是
	/// **过期判断**，故**不得**把它当作「已跟随完成」的依据（详见 `FollowDesktopStep`）。
	void ReinsertAboveDesktop();

	/// @brief Phase 16 A5：桌面跟随的**一步**（重插；并再排下一拍，直到用满 kDesktopFollowMaxSteps）
	/// @details 由 `kDesktopFollowMsg`（延后一拍）与 `kDesktopFollowTimerId`（短延时）共用。
	/// **每一拍都无条件重插、无条件再排下一拍**——不能用「插上就停」：重插成功只证明
	/// 「插了」，**不证明「插在外壳抬桌面之后」**（A5 实测：第一拍常在外壳动作前成功，
	/// 随后被盖住）。也不能用 `IsDirectlyAboveDesktop()` 当停止条件：外壳抬桌面**之前**
	/// 它同样为真。
	void FollowDesktopStep(HWND hwnd);

	/// @brief 应用 / 撤销 Desktop 档所需的样式位（D1 A′ / D3）
	/// @param desktop `true` = 移除 `WS_MINIMIZEBOX`；`false` = 补回
	/// @details **幂等**（目标值与现值相同则不动手——避免多余的 `WM_STYLECHANGING/CHANGED`
	/// 往返）且**可逆**（配置期内允许 `Desktop → Normal` 转移）。
	/// ⚠️ **不需要 `SWP_FRAMECHANGED`**（O1 已实测关闭，初设 §6.1）：`WS_MINIMIZEBOX`
	/// 不参与非客户区几何计算 ⇒ 改这一位没有需要系统重算的对象。
	void ApplyDesktopStyle(bool desktop);

	/// @brief 同步钩子与当前档位（D11 四态表的**唯一**执行点）
	/// @details 幂等：Desktop 档且未装 ⇒ 装；非 Desktop 档且已装 ⇒ 卸；其余不动。
	void SyncDesktopHook();

	/// @brief 强制卸除钩子（`Release()` / 析构路径专用——**只减不增**，不读档位）
	void SyncDesktopHookOff();

	/// @brief 前台事件回调的转发落点（在**注册线程**上执行——契约 C8）
	/// @param foreground 成为前台的窗口（可能不是本窗口）
	void OnForegroundChanged(HWND foreground);

	/// @brief 静态窗口过程式回调（`SetWinEventHook` **无 user-data 参数** ⇒ 经 hook 反查实例）
	/// @details 签名与 `WINEVENTPROC` 一致。**既有先例**：`&Win32PlatformWindow::WindowProc`
	/// 以同款「`static … CALLBACK` 成员 → Win32 回调指针」形态传进 `WNDCLASSW.lpfnWndProc`
	/// （`Win32WindowClass.cpp:28`）——但 `WINEVENTPROC` 是**另一个**函数指针类型，
	/// 四工具链仍须实际编译确认（O5）。
	static void CALLBACK DesktopForegroundProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
		LONG idObject, LONG idChild, DWORD thread, DWORD time);

	/// @brief 当前是否处于 Desktop 档（判据集中——避免各处重复比较枚举）
	bool IsDesktopLayer() const noexcept{ return m_windowLayer == WindowLayer::Desktop; }

	/// @brief 下限换算：**客户区 DIP** → **整窗物理像素**（REQ-13；0 = 该轴未设下限）
	/// @param outWidth  整窗最小宽（物理像素；0 = 不约束）
	/// @param outHeight 整窗最小高（物理像素；0 = 不约束）
	/// @details 为什么必须换算：`ptMinTrackSize.x/y` 与 `WINDOWPOS.cx/cy` 都是**整窗物理
	///   像素**，而公共契约是**客户区 DIP**——两种口径的差值由本函数承担，应用层不得复制。
	///   ★ 边框差值**按 chrome 形态分流**，而不是一律按样式位算：Borderless 的
	///   「客户区 == 整窗」是 `WM_NCCALCSIZE` 造成的（**样式位仍保留边框**），
	///   按 `AdjustWindowRectExForDpi` 算会凭空加一圈并不存在的边框。
	///   ★ 也不实测 `GetWindowRect - GetClientRect`：最小化那一刻客户区是 0×0，
	///   差值会变成整个图标尺寸（幽灵下限）；无状态换算在任何时刻给同样的答案。
	void MinimumTotalSizePx(int& outWidth, int& outHeight) const;

	PlatformWindowHost& m_host;	///< Host 回调（非拥有——Window 实现）
	WindowMessageHandler m_messageHandler;	///< 翻译器（7.1.2：构造传 m_host——不再认识应用层）
	HWND m_hwnd = nullptr;	///< 窗口句柄（原 Window::m_handle）
	bool m_caretCreated = false;	///< 系统 caret 是否已创建（5.6 v1.0.3 懒创建标记）
	Win32RenderContext m_renderContext;	///< 渲染上下文（7.1.4：构造体 CreateWindowExW 成功后 SetHandle）

	// ── Phase 12：chrome / 层级 / 生命周期状态 ─────────────────────

	ChromeMode m_chromeMode = ChromeMode::Normal;	///< chrome 形态（R1——配置期生效，Show 后拒绝切换）
	int m_captionHeight = 32;	///< 标题栏命中高度（R3；逻辑坐标 DIP——默认 32）
	int m_resizeInset = 8;	///< 缩放热区宽度（R3；逻辑坐标 DIP——默认 8）
	WindowLayer m_windowLayer = WindowLayer::Normal;	///< 层级档位（R10——语义状态，不随实现路径降级）

	// ★★ REQ-13：窗口最小尺寸——**客户区**逻辑坐标 DIP（0 = 该轴不设下限）。
	// 为什么存 DIP 而不是像素：`WM_GETMINMAXINFO` / `WINDOWPOS` 要的是**整窗物理像素**，
	//   而换算必须发生在**读取的那一刻**（`MinimumTotalSizePx`）——若在登记的瞬间就
	//   冻结成像素，跨 DPI 拖动窗口后同一份配置会悄悄失真（100% → 150% 时下限缩水 1/3）。
	int m_minClientWidthDip = 0;	///< 客户区最小宽（DIP；<= 0 = 该轴无下限）
	int m_minClientHeightDip = 0;	///< 客户区最小高（DIP；<= 0 = 该轴无下限）

	// ★★ Phase 20（崩溃修复）：构造传入的 **DIP** 目标尺寸——**延迟到 `Show()` 再换算成物理**。
	// 原因：构造期调 `SetWindowPos` 会**同步派发 `WM_SIZE`**，而那一刻 `Window` 尚在成员
	//   初始化列表中（回调读到未构造成员 = UB；实测 125% DPI 下崩溃，0xC000041D）⇒ 见 .cpp 构造处注释。
	int m_startupWidthDip = 0;	///< 启动目标宽（DIP；0 = 未设置 ⇒ `Show()` 跳过尺寸调整）
	int m_startupHeightDip = 0;	///< 启动目标高（DIP）

	bool m_shown = false;	///< 是否已调用过 Show()（配置期/运行期判据——「API 调用事实」，非「系统当前可见」）
	bool m_chromeConfigured = false;	///< ChromeMode 是否已配置（D-CHROME-1：一次确定——重复调用一律 Warning + 忽略）
	WindowState m_lastWindowState = WindowState::restored;	///< 状态事件去重锚（零值 = 窗口初始态）

	// ── Phase 32：窗口衬底状态（详设 D32-C/H）──────────────────────────
	BackdropMode m_backdropRequested = BackdropMode::None;	///< 应用请求（Window 闸门后的合法请求——Degraded 不可达）
	Color m_backdropTint{ 0.0f, 0.0f, 0.0f, 0.0f };	///< 雾面色调（C32-12：alpha → DWM nColor 浓淡；RGB → 缓冲清屏色由 Window 下达）
	BackdropMode m_backdropActual = BackdropMode::None;	///< 最近一次应用结果（D32-C：非未来保证）
	bool m_backdropApplied = false;	///< Show()/重应用后置位（「尚未应用 ≠ 应用失败」——D32-M）
	bool m_backdropPolicyActive = false;	///< accent policy 当前是否在位（None 回退时决定是否发 state=0——SW1 实证可编程移除）

	int m_imeResultPendingChars = 0;	///< 待吞掉的 IME 结果字符数（8.5.1：GCS_RESULTSTR 已提交框架——
	///< 系统随后仍发结果字符（DefWindowProc 通道），吞掉防双写；UTF-16 码元计数 =
	///< 消息条数。★ #86：载体可能是 `WM_CHAR` **或** `WM_IME_CHAR`（Unicode 窗口下两者语义
	///< 相同）⇒ 两类都在 `HandleMessage` 前置拦截里递减，缺一类即漏吞）

	/// @brief 正在执行**我方主动**释放捕获（★ 审计 #60：抑制自触发上报）
	/// @details `::ReleaseCapture` 同样会让系统投递 `WM_CAPTURECHANGED` ⇒ 若不设防，
	///          「主动释放」会被当成「捕获被夺走」上报一次，令 `OnCaptureLost` 的计数失去
	///          诊断价值（一次释放、两次清理）。置位期间跳过上报（详见 `.cpp` 的释放分支）。
	bool m_releasingCapture = false;

	// ── Phase 16：桌面驻留层状态 ────────────────────────────────────────

	HWINEVENTHOOK m_desktopHook = nullptr;	///< 桌面驻留维护钩子（D11——**仅 Desktop 档持有**，其余档恒 `nullptr`）
	HookObserverFn m_hookObserver = nullptr;	///< 钩子观测缝（测试用——生产恒 `nullptr`，见 public 区的 setter）
	int m_desktopFollowRetries = 0;	///< Phase 16 A5：桌面跟随**步数计数**（每轮 Win+D 由 OnForegroundChanged 清零；上限 kDesktopFollowMaxSteps）

};

}
