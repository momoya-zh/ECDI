# Phase 51 · API 易用性与移植前减债

> 状态：**✅ 已实施并验证（2026-12-11）**。
> 规模锚点：用例 **670 → 678（+8）** · 公共头 **102 → 104（+2）** · 文档 **234 → 235（+1）**。

---

## 1. 背景与目标

在进入下一阶段能力扩展及后续跨平台移植之前，集中消除三类高频使用摩擦与架构耦合债：

1. **控件树与布局样板过重**：`make_unique` + 裸指针缓存 + `AddChild(std::move(...))` 三步写法、`Show()` 前需手动 `Arrange()`、缺少聚合公共头。
2. **用户侧 Win32 入口样板**：示例与外部消费者需手写 `<Windows.h>`、`wWinMain`、`#ifdef DrawText / #undef DrawText`。
3. **核心生命周期与输入耦合债**：`Application::m_running` 初值为 `true` 导致 `Run()` 前调用 `Exit()` 语义未定义且可能残留 `WM_QUIT`；`Window` 通过 `dynamic_cast<TextBox*>` 与 `friend class Window` 直接耦合具体控件。

---

## 2. 公共 API 与构建变更

### 2.1 控件树、布局与聚合头（Part A）

- `ECDI/include/ECDI/Widget/Widget.h`：
  - 新增 `EmplaceChild<T>(Args&&...)`，原地构造子控件并移交所有权，直接返回 `T&`。
  - 新增 `SetLayout<L>(Args&&...)`，原地构造布局器并设置，直接返回 `L&`。
- `ECDI/src/Window/Window.cpp`：
  - `Window::Show()` 在调用平台 `Show()` 前自动对 `m_rootWidget` 与 `m_overlayRoot` 执行 `SettleLayoutIfDirty()`，用户不再需要在 `Show()` 前手调 `Arrange()`。
- 新增 `ECDI/include/ECDI/ECDI.h`：
  - 聚合常用公共头（Core / Application / Window / Layout / Widget / Theme / Decode / Render），零 `<Windows.h>` 依赖。

### 2.2 跨平台 `int main()` GUI 入口辅助（Part B）

- 新增 `cmake/ECDIGuiApp.cmake`：提供 `ecdi_configure_gui_app(<target>)`，在 Windows 下设置 `WIN32_EXECUTABLE TRUE` 并为 MSVC / Clang / ClangCL 注入 `LINKER:/ENTRY:mainCRTStartup`、为 MinGW 注入 `-static`；非 Windows 平台为平滑 no-op。
- `CMakeLists.txt` 与 `cmake/ECDIConfig.cmake.in`：主树与 `cmake --install` 导出包均自动加载 `ECDIGuiApp.cmake`。
- `examples/MinimalApp/main.cpp` 与 `CMakeLists.txt`：迁移至 `#include <ECDI/ECDI.h>` + 标准 `int main()`，零 `<Windows.h>`、零 `wWinMain`、零 `#undef DrawText`、零手调 `Arrange()`。

### 2.3 核心生命周期与 IME 输入解耦（Part C）

- `ECDI/include/ECDI/Application/Application.h` 与 `Application.cpp`：
  - 将 `bool m_running = true` 替换为显式原子状态机 `RunState { Idle, Running, Exiting, Exited }` + `m_exitRequested` + `m_ownerThreadId`，并新增只读查询 `IsRunning()`。
  - `Run()` 先执行 owner-thread 守卫（保住 `T23-11`），再检查 `Run()` 前 `Exit()` 与防重入；`Exit()` 仅在 `Running` 态向平台投递退出请求，杜绝 `Run()` 前调用在线程队列留下游离 `WM_QUIT`。
- 新增 `ECDI/include/ECDI/Widget/TextInputTarget.h`：
  - 定义 `GetCaretClientGeometry()`、`OnIMECompositionUpdate()`、`OnIMECompositionCommit()` 纯虚接口。
  - `Widget` 新增 `AsTextInputTarget()`（默认 `nullptr`）；`TextBox` 继承实现 `TextInputTarget` 并移除 `friend class Window`；`Window.cpp` 移除 `TextBox.h` 依赖与全部 3 处 `dynamic_cast<TextBox*>`。

### 2.4 明确保留项

- `RenderingBackend::DrawText` / `PaintContext::DrawText` 命名及头内 `#ifdef DrawText / #undef DrawText` 防护保持不变，避免破坏既有外部消费者签名。
- `TextBox` 既有编辑原语可见性保持不变。

---

## 3. 验收测试（`670 → 678`，+8 用例）

新增测试文件 `ECDI/src/Tests/ApiErgonomicsTests.cpp`：

| 用例名 | 覆盖范围 |
|---|---|
| `ApiErgonomics.EmplaceChildReturnsLiveRefAndTransfersOwnership`（`T51-1`） | `EmplaceChild<T>` 返回活引用与所有权转移 |
| `ApiErgonomics.SetLayoutTemplateConstructsAndReturnsRef`（`T51-2`） | `SetLayout<L>` 模板构造与返回值 |
| `ApiErgonomics.WindowShowAutoSettlesDirtyLayout`（`T51-3`） | `Window::Show()` 自动结算脏布局，免手调 `Arrange()` |
| `ApiErgonomics.UmbrellaHeaderBuildsWidgetTree`（`T51-4`） | `<ECDI/ECDI.h>` 聚合头独立构建控件树 |
| `ApiErgonomics.ApplicationExitBeforeRunIsCleanAndNonBlocking`（`T51-5`） | `Run()` 前调用 `Exit()` 无游离 `WM_QUIT`、不阻塞、`PostToUi` 拒绝 |
| `ApiErgonomics.ApplicationSecondRunReturnsImmediately`（`T51-6`） | `IsRunning()` 运行期为真、结束后为假、二次 `Run()` 安全返回 `0` |
| `ApiErgonomics.CustomTextInputTargetReceivesIME`（`T51-7`） | 自定义 `TextInputTarget`（非 `TextBox`）接收 IME 光标查询、组合更新与提交 |
| `ApiErgonomics.NonTextInputTargetIMEIsFailSafe`（`T51-8`） | 非文本控件聚焦时 `AsTextInputTarget() == nullptr` 且 IME 回调安全跳过 |

---

## 4. 修订记录

- **v1.0（2026-12-11）**：初版落盘并完成 Phase 51 实施与验证。
