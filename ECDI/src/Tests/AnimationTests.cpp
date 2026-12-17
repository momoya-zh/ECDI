#include "RunAllTests.h"
#include "TestFramework.h"

#include "ECDI/Animation/AnimationManager.h"
#include "ECDI/Animation/Easing.h"
#include "ECDI/Core/Color.h"
#include "ECDI/Platform/PlatformWindow.h"
#include "ECDI/Window/WindowState.h"
#include "ECDI/Platform/PlatformRenderContext.h"
#include "ECDI/Core/Size.h"

#include <chrono>
#include <string>
#include <vector>

namespace ECDI{

namespace{

using namespace std::chrono_literals;

// ── 测试替身：PlatformWindow（7.1 抽象红利——timer 启停/Invalidate 调用序列可观测）──

class TestPlatformWindow final: public PlatformWindow{
public:

	void Show() override{}

	bool Release() noexcept override{ return true; }

	void Invalidate() override{ ++invalidateCount; }

	Size GetClientSize() const override{ return Size{ 800.0f, 600.0f }; }

	float GetDpiScale() const noexcept override{ return 1.0f; }   // Phase 20：替身无 DPI 缩放（恒等退化）

	const PlatformRenderContext& GetRenderContext() const override{ return m_context; }

	void UpdateTextInputCaret(const CaretGeometry&) override{}

	void DestroyTextInputCaret() override{}

	std::string GetClipboardText() const override{ return {}; }

	void SetClipboardText(const std::string&) override{}

	void StartTimer(int timerId, unsigned int intervalMs) override{

		++startCount;

		lastTimerId = timerId;

		lastIntervalMs = intervalMs;

		timerRunning = true;

	}

	void StopTimer(int timerId) override{

		++stopCount;

		timerRunning = false;

	}

	// ── Phase 12：新增 7 个纯虚（本替身不关心 chrome/层级/状态——空实现）──

	void SetChromeMode(ChromeMode) override{}

	void SetCaptionHeight(int) override{}

	void SetResizeInset(int) override{}

	void SetWindowLayer(WindowLayer) override{}

	// ── ★ REQ-13（harness 账本）：新增 1 个纯虚（本替身不关心窗口下限——空实现）──

	void SetMinimumSize(int, int) override{}

	void Minimize() override{}

	void Maximize() override{}

	void Restore() override{}

	WindowState GetWindowState() const noexcept override{ return WindowState::restored; }	// Phase 13：stub

	// ── Phase 14：新增 2 个纯虚（本替身不关心显示/拖入——空实现）──

	void Hide() override{}

	void SetFileDropEnabled(bool) override{}

	// ── Phase 22：新增 1 个纯虚（本替身不关心启动尺寸——空实现）──

	void ApplyStartupSize() override{}

	// ── Phase 31：新增 2 个纯虚（★ **记录式**——供 Window 级转发断言，非空实现）──

	void SetBounds(const Rect& bounds) override{ lastBounds = bounds; ++setBoundsCount; }

	[[nodiscard]] Rect GetBounds() const override{ return lastBounds; }

	Rect lastBounds{};          ///< 最近一次 SetBounds 的入参（记录式替身——Phase 31）
	int setBoundsCount = 0;     ///< SetBounds 调用计数（Phase 31）

	PlatformRenderContext m_context;	///< 空基类可实例化（无纯虚）——测试替身直接持有

	int startCount = 0;
	int stopCount = 0;
	int invalidateCount = 0;

	int lastTimerId = 0;
	unsigned int lastIntervalMs = 0;
	bool timerRunning = false;

};

// ── 1. Easing：端点 + 曲线抽样 ─────────────────────────────

void TestEasingEndpoints(){
	EXPECT_NEAR(ApplyEasing(Easing::Linear, 0.0f), 0.0f, 1e-6);
	EXPECT_NEAR(ApplyEasing(Easing::Linear, 1.0f), 1.0f, 1e-6);
	EXPECT_NEAR(ApplyEasing(Easing::EaseIn, 0.0f), 0.0f, 1e-6);
	EXPECT_NEAR(ApplyEasing(Easing::EaseIn, 1.0f), 1.0f, 1e-6);
	EXPECT_NEAR(ApplyEasing(Easing::EaseOut, 0.0f), 0.0f, 1e-6);
	EXPECT_NEAR(ApplyEasing(Easing::EaseOut, 1.0f), 1.0f, 1e-6);
	EXPECT_NEAR(ApplyEasing(Easing::EaseInOut, 0.0f), 0.0f, 1e-6);
	EXPECT_NEAR(ApplyEasing(Easing::EaseInOut, 1.0f), 1.0f, 1e-6);
}

void TestEasingCurves(){
	EXPECT_NEAR(ApplyEasing(Easing::Linear, 0.5f), 0.5f, 1e-6);
	EXPECT_NEAR(ApplyEasing(Easing::EaseIn, 0.5f), 0.25f, 1e-6);      // 慢→快
	EXPECT_NEAR(ApplyEasing(Easing::EaseOut, 0.5f), 0.75f, 1e-6);     // 快→慢
	EXPECT_NEAR(ApplyEasing(Easing::EaseInOut, 0.25f), 0.125f, 1e-6); // 前半段 = 2t²
	EXPECT_NEAR(ApplyEasing(Easing::EaseInOut, 0.5f), 0.5f, 1e-6);    // 中点连续
	EXPECT_NEAR(ApplyEasing(Easing::EaseInOut, 0.75f), 0.875f, 1e-6); // 后半段 = 1-2(1-t)²
}

// ── 2/3. 插值 + Tick 推进（d9 参数化——确定性推进）──────────────

void TestFloatAnimationTickSequence(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;

	std::vector<float> values;
	bool finished = false;

	manager.Start(token, 0.0f, 100.0f, 100ms, Easing::Linear,
		[&](float v){ values.push_back(v); },
		[&]{ finished = true; });

	// 中间值序列：Linear 下 40ms → 40、80ms → 80、120ms → clamp 到 100（终值）
	manager.Tick(40ms);
	manager.Tick(40ms);
	manager.Tick(40ms);

	EXPECT_EQ(values.size(), size_t{ 3 });
	EXPECT_NEAR(values[0], 40.0f, 1e-4);
	EXPECT_NEAR(values[1], 80.0f, 1e-4);
	EXPECT_NEAR(values[2], 100.0f, 1e-4);   // 终值必须经过 onValue（GPT 评审 ③）

	EXPECT_TRUE(finished);                  // onFinished 恰调一次（在 onValue(100) 之后）
	EXPECT_FALSE(manager.HasActive());      // 完成即移除
}

// ── 4. 替换式重启（d7 token——旧动画不调 onFinished）─────────────

void TestReplaceRestart(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;

	std::vector<float> valuesA;
	std::vector<float> valuesB;
	bool aFinished = false;
	bool bFinished = false;

	manager.Start(token, 0.0f, 100.0f, 100ms, Easing::Linear,
		[&](float v){ valuesA.push_back(v); },
		[&]{ aFinished = true; });

	manager.Tick(30ms);   // A 推进到 30

	// 替换：from = 当前呈现值 30（调用方兑现点）——旧 A 静默移除
	manager.Start(token, 30.0f, 0.0f, 100ms, Easing::Linear,
		[&](float v){ valuesB.push_back(v); },
		[&]{ bFinished = true; });

	manager.Tick(100ms);   // B 直接到达终点

	EXPECT_FALSE(aFinished);          // 被替换的 A 不得执行完成逻辑（onFinished 触发契约）
	EXPECT_TRUE(bFinished);
	EXPECT_EQ(valuesA.size(), size_t{ 1 });   // A 只在被替换前推进过一次
	EXPECT_FALSE(valuesB.empty());
	EXPECT_NEAR(valuesB.back(), 0.0f, 1e-4);  // B 终值 = 新 to
	EXPECT_FALSE(manager.HasActive());
}

// ── 5. token 析构（d5 弱引用保护——失效不调 onFinished）──────────

void TestTokenDestruction(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	std::vector<float> values;
	bool finished = false;

	{
		AnimationToken token;

		manager.Start(token, 0.0f, 100.0f, 100ms, Easing::Linear,
			[&](float v){ values.push_back(v); },
			[&]{ finished = true; });

		manager.Tick(30ms);
	}

	// token 析构（标脏 alive=false）——下次 Tick 清理，不调 onFinished、不再 onValue
	manager.Tick(30ms);

	EXPECT_FALSE(finished);
	EXPECT_EQ(values.size(), size_t{ 1 });   // 析构前的推进保留，之后不再推进
	EXPECT_FALSE(manager.HasActive());
}

// ── 6. Cancel（不调 onFinished；幂等）────────────────────────

void TestCancel(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;
	bool finished = false;

	manager.Start(token, 0.0f, 100.0f, 100ms, Easing::Linear,
		[&](float){},
		[&]{ finished = true; });

	manager.Cancel(token);

	EXPECT_FALSE(manager.HasActive());   // 立即移除（非 Tick 期）

	manager.Cancel(token);               // 幂等 no-op

	manager.Tick(50ms);

	EXPECT_FALSE(finished);              // 被取消的动画不得执行完成逻辑
}

// ── 7. timer 启停（0→1 启动、归零停止、重复 Start 不重置）───────

void TestTimerStartStop(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken tokenA;
	AnimationToken tokenB;

	// 首个 Start → 启动 timer（kAnimationTickTimer=2、16ms）
	manager.Start(tokenA, 0.0f, 1.0f, 1000ms, Easing::Linear, [&](float){});
	EXPECT_EQ(platform.startCount, 1);
	EXPECT_EQ(platform.lastTimerId, AnimationManager::kAnimationTickTimer);
	EXPECT_EQ(platform.lastIntervalMs, AnimationManager::kAnimationTickIntervalMs);
	EXPECT_TRUE(platform.timerRunning);

	// 第二个 Start → 不重复启动（防 StartTimer 重置周期）
	manager.Start(tokenB, 0.0f, 1.0f, 1000ms, Easing::Linear, [&](float){});
	EXPECT_EQ(platform.startCount, 1);

	// 全部完成 → 停 timer（空闲零开销）
	manager.Tick(1000ms);
	EXPECT_EQ(platform.stopCount, 1);
	EXPECT_FALSE(platform.timerRunning);
	EXPECT_FALSE(manager.HasActive());

	// 空闲后再 Start → 重新启动
	manager.Start(tokenA, 0.0f, 1.0f, 1000ms, Easing::Linear, [&](float){});
	EXPECT_EQ(platform.startCount, 2);
}

// ── 7b. ★ 审计 L1（机制订正版）：tick 之外取消最后一个动画 ⇒ 必须停 timer ──────────
// 失效机制（原实现）：`DetachAnimation` 的非 tick 分支只 `erase` 不 `StopTimer`；而唯一的
//   StopTimer 在 `Tick` 的 ⑥ 段，`Tick` 开头却有 `if (m_active.empty()) return;` ⇒
//   **⑥ 永不执行** ⇒ `WM_TIMER` 以 tick 间隔**空转不止**（`HasActive()` 已假、timer 仍 armed），
//   且下次 `Start` 会看到 `wasEmpty == true` 而**再次 StartTimer**（重启已在跑的定时器 + 重置锚点）。
// 本用例把上面那条链的三个观测点全钉住。
void TestCancelLastStopsTimer()
{
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;

	manager.Start(token, 0.0f, 1.0f, 1000ms, Easing::Linear, [&](float){});
	EXPECT_EQ(platform.startCount, 1);
	EXPECT_TRUE(platform.timerRunning);

	// ★ tick **之外**取消唯一动画（走 DetachAnimation 的 else 分支）
	manager.Cancel(token);
	EXPECT_FALSE(manager.HasActive());

	// ① 必须停 timer（修复前 stopCount == 0 ⇒ timer 空转不止）
	EXPECT_EQ(platform.stopCount, 1);
	EXPECT_FALSE(platform.timerRunning);

	// ② 空闲后再 Start ⇒ 重新启动（startCount 从 1 → 2，而不是「重启已在跑的」）
	manager.Start(token, 0.0f, 1.0f, 1000ms, Easing::Linear, [&](float){});
	EXPECT_EQ(platform.startCount, 2);
	EXPECT_TRUE(platform.timerRunning);

	// ③ 再次取消 ⇒ 再停一次（幂等链不残留）
	manager.Cancel(token);
	EXPECT_EQ(platform.stopCount, 2);
	EXPECT_FALSE(platform.timerRunning);
}

// ── 8. 回调重入（d 契约——onFinished 内 Start 下轮才推进；onValue 内 Cancel 不调 onFinished）──

void TestReentrantStartInOnFinished(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;
	bool secondAdvanced = false;
	bool firstDone = false;

	// onFinished 内同 token 启动第二段（解绑已完成——Start 正常注册）
	manager.Start(token, 0.0f, 1.0f, 50ms, Easing::Linear,
		[&](float){},
		[&]{
			firstDone = true;

			manager.Start(token, 0.0f, 1.0f, 50ms, Easing::Linear,
				[&](float){ secondAdvanced = true; });
		});

	manager.Tick(50ms);   // 第一段完成 → onFinished 注册第二段——本轮不得推进它

	EXPECT_TRUE(firstDone);
	EXPECT_FALSE(secondAdvanced);   // 重入契约：本轮 Start 的新动画下轮才推进
	EXPECT_TRUE(manager.HasActive());

	manager.Tick(50ms);   // 第二段推进

	EXPECT_TRUE(secondAdvanced);
}

void TestCancelSelfInOnValue(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;
	std::vector<float> values;
	bool finished = false;

	// onValue 内 Cancel 自己——移除且不调 onFinished（防「已取消却执行收尾」）
	manager.Start(token, 0.0f, 10.0f, 100ms, Easing::Linear,
		[&](float v){
			values.push_back(v);

			manager.Cancel(token);
		},
		[&]{ finished = true; });

	manager.Tick(25ms);

	EXPECT_EQ(values.size(), size_t{ 1 });   // 仅第一次 onValue
	EXPECT_FALSE(finished);
	EXPECT_FALSE(manager.HasActive());
}

// ── 9. Color 插值 + 终值顺序 ────────────────────────────────

void TestColorAnimationEndpoints(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;

	std::vector<Color> values;
	Color finalValue;

	manager.Start(token, Color::Black(), Color::White(), 100ms, Easing::Linear,
		[&](const Color& c){ values.push_back(c); finalValue = c; });

	manager.Tick(50ms);   // 中点 = 0.5 各通道
	EXPECT_NEAR(values.back().r, 0.5f, 1e-4);
	EXPECT_NEAR(values.back().g, 0.5f, 1e-4);
	EXPECT_NEAR(values.back().b, 0.5f, 1e-4);

	manager.Tick(50ms);   // 终点
	EXPECT_NEAR(finalValue.r, 1.0f, 1e-4);
	EXPECT_NEAR(finalValue.a, 1.0f, 1e-4);
}

// ── 10. 生命周期不变量（manager 先亡、token 后析构 = 安全 no-op）──

void TestManagerDiesBeforeToken(){
	AnimationToken* token = new AnimationToken();   // token 比 manager 长寿

	{
		TestPlatformWindow platform;
		AnimationManager manager(platform);

		manager.Start(*token, 0.0f, 1.0f, 100ms, Easing::Linear, [&](float){});
	}

	// manager 已析构——token 析构标脏不依赖 manager 存活（不崩溃即通过）
	delete token;
}

void TestZeroDuration(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;
	std::vector<float> values;
	bool finished = false;

	// 零时长 = 首次 Tick 直达终值（NormalizeProgress 防除零）
	manager.Start(token, 5.0f, 9.0f, 0ms, Easing::Linear,
		[&](float v){ values.push_back(v); },
		[&]{ finished = true; });

	manager.Tick(16ms);

	EXPECT_EQ(values.size(), size_t{ 1 });
	EXPECT_NEAR(values[0], 9.0f, 1e-4);
	EXPECT_TRUE(finished);
}

} // anonymous namespace

// ── Phase 32/#61（审计 C2）：onValue 内析构 token 宿主 + 该帧恰为完成帧 ──────
// 修复判据：③ 处 alive 检查与 ① 同源 ⇒ token 已死即移除、**不调 onFinished**
//（修复前落到 ④ 打在死对象上——TestCancelSelfInOnValue 只覆盖 Cancel 路径）。
void TestDestroyTokenOnCompletionFrame(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	auto token = std::make_unique<AnimationToken>();
	bool finished = false;
	bool callbackRan = false;

	manager.Start(*token, 0.0f, 10.0f, 100ms, Easing::Linear,
		[&](float){
			callbackRan = true;
			token.reset();   // ★ onValue 内销毁 token 宿主（本帧 = 完成帧——Advance 含最终帧）
		},
		[&]{ finished = true; });

	manager.Tick(100ms);   // 单帧直达完成（onValue 与完成同帧——C2 的精确触发态）

	EXPECT_TRUE(callbackRan);        // onValue（含最终帧）确实执行
	EXPECT_FALSE(finished);          // ★ token 已死 ⇒ 不得调 onFinished
	EXPECT_FALSE(manager.HasActive());
}

// ── Phase 53（REQ-26-A/B）：时长倍率 / 无动效 / 贝塞尔 / 延时 / 弹簧 ────────

void TestDurationScaleZeroInstantNoTimer(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);
	manager.SetDurationScale(0.0f);

	AnimationToken token;
	float lastValue = -1.0f;
	bool finished = false;
	manager.Start(token, 10.0f, 90.0f, 200ms, Easing::EaseOut,
		[&](float v){ lastValue = v; },
		[&]{ finished = true; });

	EXPECT_NEAR(lastValue, 90.0f, 1e-4);
	EXPECT_TRUE(finished);
	EXPECT_FALSE(manager.HasActive());
	EXPECT_EQ(platform.startCount, 0);
	EXPECT_FALSE(platform.timerRunning);
	EXPECT_EQ(platform.invalidateCount, 1);
}

void TestReducedMotionInstantAndReentrantSafety(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);
	manager.SetReducedMotion(true);

	auto token = std::make_unique<AnimationToken>();
	bool callbackRan = false;
	bool finished = false;
	manager.Start(*token, 0.0f, 50.0f, 200ms, Easing::Linear,
		[&](float){
			callbackRan = true;
			token.reset();
		},
		[&]{ finished = true; });

	EXPECT_TRUE(callbackRan);
	EXPECT_FALSE(finished);
	EXPECT_FALSE(manager.HasActive());
	EXPECT_EQ(platform.startCount, 0);
}

void TestDurationScaleSlowAndFast(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);
	manager.SetDurationScale(0.5f);

	AnimationToken token;
	float val = 0.0f;
	bool finished = false;
	manager.Start(token, 0.0f, 100.0f, 200ms, Easing::Linear,
		[&](float v){ val = v; },
		[&]{ finished = true; });

	manager.Tick(50ms);
	EXPECT_NEAR(val, 50.0f, 1e-3);
	EXPECT_FALSE(finished);

	manager.Tick(50ms);
	EXPECT_NEAR(val, 100.0f, 1e-3);
	EXPECT_TRUE(finished);
}

void TestCubicBezierAndPresets(){
	const CubicBezier decel = EasingCurve::Decelerate();
	EXPECT_NEAR(decel.Evaluate(0.0f), 0.0f, 1e-6);
	EXPECT_NEAR(decel.Evaluate(1.0f), 1.0f, 1e-6);
	EXPECT_TRUE(decel.Evaluate(0.25f) > 0.5f);

	const EasingCurve fluent = EasingCurve::FluentDecelerate();
	EXPECT_TRUE(fluent.IsCubicBezier());
	EXPECT_NEAR(fluent.Evaluate(0.0f), 0.0f, 1e-6);
	EXPECT_NEAR(fluent.Evaluate(1.0f), 1.0f, 1e-6);
	EXPECT_TRUE(fluent.Evaluate(0.3f) > 0.6f);
}

void TestDelayWaitsBeforeApplying(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;
	std::vector<float> values;
	bool finished = false;
	manager.Start(token, 0.0f, 100.0f, 100ms, Easing::Linear,
		[&](float v){ values.push_back(v); },
		[&]{ finished = true; },
		50ms);

	manager.Tick(30ms);
	EXPECT_TRUE(values.empty());
	EXPECT_FALSE(finished);

	manager.Tick(20ms);
	EXPECT_EQ(values.size(), size_t{ 1 });
	EXPECT_NEAR(values[0], 0.0f, 1e-4);
	EXPECT_FALSE(finished);

	manager.Tick(100ms);
	EXPECT_TRUE(finished);
	EXPECT_NEAR(values.back(), 100.0f, 1e-4);
}

void TestSpringConvergesAndInheritsVelocity(){
	TestPlatformWindow platform;
	AnimationManager manager(platform);

	AnimationToken token;
	float current = 0.0f;
	bool reversedFinished = false;

	manager.StartSpring(token, 0.0f, 200.0f, SpringSpec::Snappy(),
		[&](float v){ current = v; });

	manager.Tick(16ms);
	manager.Tick(16ms);
	const float midPos = current;
	EXPECT_TRUE(midPos > 0.0f && midPos < 200.0f);

	// 中途反向替换：自动继承正速度，第一帧不会瞬间跳变
	manager.StartSpring(token, midPos, 0.0f, SpringSpec::Snappy(),
		[&](float v){ current = v; },
		[&]{ reversedFinished = true; });

	manager.Tick(16ms);
	EXPECT_TRUE(std::fabs(current - midPos) < 80.0f);

	for (int i = 0; i < 120 && manager.HasActive(); ++i){
		manager.Tick(16ms);
	}
	EXPECT_TRUE(reversedFinished);
	EXPECT_NEAR(current, 0.0f, 1e-3);
	EXPECT_FALSE(manager.HasActive());
}


void ECDI::Test::RegisterAnimationTests()
{
    GetTestRegistry().Add("Animation.EasingEndpoints", &TestEasingEndpoints);
    GetTestRegistry().Add("Animation.EasingCurves", &TestEasingCurves);
    GetTestRegistry().Add("Animation.FloatTickSequence", &TestFloatAnimationTickSequence);
    GetTestRegistry().Add("Animation.ReplaceRestart", &TestReplaceRestart);
    GetTestRegistry().Add("Animation.TokenDestruction", &TestTokenDestruction);
    GetTestRegistry().Add("Animation.Cancel", &TestCancel);
    GetTestRegistry().Add("Animation.TimerStartStop", &TestTimerStartStop);
    GetTestRegistry().Add("Animation.CancelLastStopsTimer", &TestCancelLastStopsTimer);   // ★ 审计 L1（机制订正版）
    GetTestRegistry().Add("Animation.ReentrantStartInOnFinished", &TestReentrantStartInOnFinished);
    GetTestRegistry().Add("Animation.CancelSelfInOnValue", &TestCancelSelfInOnValue);
    GetTestRegistry().Add("Animation.ColorEndpoints", &TestColorAnimationEndpoints);
    GetTestRegistry().Add("Animation.ManagerDiesBeforeToken", &TestManagerDiesBeforeToken);
    GetTestRegistry().Add("Animation.DestroyTokenOnCompletionFrame", &TestDestroyTokenOnCompletionFrame);   // Phase 32/#61（审计 C2）
    GetTestRegistry().Add("Animation.ZeroDuration", &TestZeroDuration);
    GetTestRegistry().Add("Animation.DurationScaleZeroInstantNoTimer", &TestDurationScaleZeroInstantNoTimer);
    GetTestRegistry().Add("Animation.ReducedMotionInstantAndReentrantSafety", &TestReducedMotionInstantAndReentrantSafety);
    GetTestRegistry().Add("Animation.DurationScaleSlowAndFast", &TestDurationScaleSlowAndFast);
    GetTestRegistry().Add("Animation.CubicBezierAndPresets", &TestCubicBezierAndPresets);
    GetTestRegistry().Add("Animation.DelayWaitsBeforeApplying", &TestDelayWaitsBeforeApplying);
    GetTestRegistry().Add("Animation.SpringConvergesAndInheritsVelocity", &TestSpringConvergesAndInheritsVelocity);
}

} // namespace ECDI
