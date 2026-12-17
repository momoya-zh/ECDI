# Phase 53 · 动画系统表达力升级与平台 Shell 能力（REQ-26 & REQ-19-B）

> 状态：**✅ 已实施并验证（2026-12-16）**。
> 规模锚点：用例 **688 → 702（+14）** · 公共头 **105（不变）** · 文档 **236 → 237（+1）**。

---

## 1. 背景与目标

围绕 `ECDI_fake_harness` 账本中的两项开放需求推进框架能力升级：

1. **REQ-19-B**：补齐平台层「在文件管理器中定位 / 使用默认程序打开外部目标」能力（`RevealInFileManager` / `OpenExternal`），消除消费侧裸调 `ShellExecuteW` 的绕行。
2. **REQ-26（`26-A/B/C/D`）**：升级既有动画系统与 `CollapsiblePanel`，解决展开/收起过渡生硬、缺乏全局无动效开关、缺少逐帧布局联动回调与多行裁剪揭示、以及通用 Widget 级 `opacity`/`translation` 缺失的问题。

---

## 2. 公共 API 与架构变更

### 2.1 REQ-19-B：平台 Shell 定位与外部打开

- `PlatformWindow.h`：新增非纯虚方法 `RevealInFileManager(const std::string& path)` 与 `OpenExternal(const std::string& target)`（默认返回 `false`，保持既有测试替身零改动）。
- `Window.h` / `Window.cpp`：新增公共转发入口 `Window::RevealInFileManager` 与 `Window::OpenExternal`。
- `Win32PlatformWindow.h` / `Win32PlatformWindow.cpp`：
  - `BuildRevealExplorerArgs`：校验非空与非法字符（`'\0'`、`'"'`、ASCII 控制字符），将 `/` 规范化为 `\` 并构造 `/select,"..."`。
  - `IsValidOpenExternalTarget`：拒绝空串、NUL 与 ASCII 控制字符。
  - 通过 `ShellExecuteFn` 测试缝封装 `::ShellExecuteW`（`<shellapi.h>` 仅留在 `.cpp`，公共头零 Win32）。

### 2.2 REQ-26-A：全局时长倍率与无动效模式

- `AnimationManager.h` / `AnimationManager.cpp`：
  - 新增 `SetDurationScale(float)` / `GetDurationScale()` 与 `SetReducedMotion(bool)` / `IsReducedMotion()`。
  - 当 `reducedMotion == true` 或 `durationScale <= 0.0f` 时，`Start` / `StartSpring` 同步执行 `CompleteImmediately()` → `Invalidate()` → 存活检查后触发 `onFinished()`，**不启动 tick timer，`HasActive() == false`**。

### 2.3 REQ-26-B：现代缓动曲线、延时与可中断弹簧

- `Easing.h` / `Easing.cpp`：新增 `CubicBezier`（牛顿-二分求根）与值类型 `EasingCurve`（隐式兼容 `Easing` 枚举，内置 Fluent 2 预设 `Decelerate` / `FluentDecelerate` / `Accelerate` / `Standard`）。
- `Animation.h`：
  - `FloatAnimation` / `ColorAnimation` 支持 `EasingCurve` 与可选 `delay`（延时期间不触发 `onValue` 与 `Invalidate`）。
  - 新增 `SpringSpec`（`Snappy` / `Smooth` / `Gentle`）与解析解 `SpringAnimation`（欠阻尼/临界阻尼/过阻尼全步长无条件稳定）。
- `AnimationManager::StartSpring`：同 token 替换重启时自动继承当前速度，实现连点折返速度连续。

### 2.4 REQ-26-C & 26-D：逐帧联动、多行裁剪揭示与 Widget 视觉通道

- `PaintContext.h` / `PaintContext.cpp`：新增 `PushOpacity` / `PopOpacity` / `GetCurrentOpacity`，在命令写入时按累计透明度调制 `color.a`；`Window::PaintOverlayTree` 统一改用 `PushOpacity` / `PopOpacity`（同步覆盖 `StrokePath` / `FillPath`）。
- `Widget.h` / `Widget.cpp`：新增 `SetOpacity` / `GetOpacity` 与 `SetTranslation` / `GetTranslationX` / `GetTranslationY`（纯视觉通道，不置布局脏）。
- `CollapsiblePanel.h` / `CollapsiblePanel.cpp`：
  - 覆写 `ClipsChildren() const noexcept override { return true; }`，动画期间裁剪区外不可命中。
  - 开放 `SetAnimationDuration`、`SetExpandEasing` / `SetCollapseEasing` / `SetEasing`、`SetSpringSpec`、`SetOnFrame`、`SetOnAnimationFinished`、`SetClipRevealContent`、`SetFadeContent` 与 `SyncExpandedSizeFromContent`。

---

## 3. 验收测试（`688 → 702`，+14 用例）

| 文件 | 新增用例 |
|---|---|
| `AnimationTests.cpp`（+6） | `DurationScaleZeroInstantNoTimer`、`ReducedMotionInstantAndReentrantSafety`、`DurationScaleSlowAndFast`、`CubicBezierAndPresets`、`DelayWaitsBeforeApplying`、`SpringConvergesAndInheritsVelocity` |
| `CollapsiblePanelTests.cpp`（+4） | `ConfigurableDurationCurveAndSpring`、`OnFrameAndFinishedCallbacks`、`ClipRevealMultiRowAndHitTestClip`、`FadeContentAndReducedMotion` |
| `ShellAndVisualTests.cpp`（+4） | `PlatformShell.BuildRevealExplorerArgs`、`PlatformShell.RevealAndOpenExternalViaStub`、`WidgetVisual.OpacityStackNestedAndAllCommands`、`WidgetVisual.TranslationVisualOnlyNoLayoutDirty` |

---

## 4. 修订记录

- **v1.0（2026-12-16）**：完成 Phase 53（REQ-19-B + REQ-26 `26-A/B/C/D`）实施与验证。
