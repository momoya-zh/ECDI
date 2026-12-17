#include "ECDI/Animation/AnimationManager.h"

#include "ECDI/Platform/PlatformWindow.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace ECDI{

AnimationManager::AnimationManager(PlatformWindow& platformWindow) noexcept
	: m_platformWindow(platformWindow){}

AnimationManager::~AnimationManager(){

	// token 析构标脏语义不依赖本对象存活（生命周期不变量）——无需遍历通知；
	// 条目销毁后，遗留 token 的析构仅置 alive=false（no-op 安全）

	if (m_timerRunning){

		m_platformWindow.StopTimer(kAnimationTickTimer);   // 幂等，防御性停止

	}

}

// ── 启动（d6 值回调式 + d7 token 替换键）────────────────────────────

void AnimationManager::Start(AnimationToken& token, float from, float to,
                             std::chrono::milliseconds duration, EasingCurve easing,
                             std::function<void(float)> onValue,
                             std::function<void()> onFinished,
                             std::chrono::milliseconds delay){

	StartInternal(
		token,
		std::make_unique<FloatAnimation>(
			from, to, ScaleDuration(duration), easing, std::move(onValue), ScaleDuration(delay)),
		std::move(onFinished));

}

void AnimationManager::Start(AnimationToken& token, const Color& from, const Color& to,
                             std::chrono::milliseconds duration, EasingCurve easing,
                             std::function<void(const Color&)> onValue,
                             std::function<void()> onFinished,
                             std::chrono::milliseconds delay){

	StartInternal(
		token,
		std::make_unique<ColorAnimation>(
			from, to, ScaleDuration(duration), easing, std::move(onValue), ScaleDuration(delay)),
		std::move(onFinished));

}

void AnimationManager::StartSpring(AnimationToken& token, float from, float to,
                                   const SpringSpec& spec,
                                   std::function<void(float)> onValue,
                                   std::function<void()> onFinished,
                                   std::optional<float> initialVelocity,
                                   std::chrono::milliseconds delay){

	float velocity = 0.0f;
	if (initialVelocity.has_value()){
		velocity = *initialVelocity;
	}
	else if (token.m_state != nullptr && token.m_state->animationId != 0){
		for (const auto& entry : m_active){
			if (!entry->cancelled && entry->id == token.m_state->animationId){
				velocity = entry->animation->CurrentVelocity();
				break;
			}
		}
	}

	StartInternal(
		token,
		std::make_unique<SpringAnimation>(
			from, to, spec, std::move(onValue), velocity, ScaleDuration(delay),
			IsInstantMode() ? 1.0f : m_durationScale),
		std::move(onFinished));

}

void AnimationManager::SetDurationScale(float scale) noexcept{
	if (!std::isfinite(scale) || scale < 0.0f){
		m_durationScale = 0.0f;
	}
	else{
		m_durationScale = scale;
	}
}

void AnimationManager::SetReducedMotion(bool reduced) noexcept{
	m_reducedMotion = reduced;
}

std::chrono::milliseconds AnimationManager::ScaleDuration(std::chrono::milliseconds d) const noexcept{
	if (d <= std::chrono::milliseconds::zero() || IsInstantMode()){
		return std::chrono::milliseconds::zero();
	}
	const long long scaled = static_cast<long long>(
		std::llround(static_cast<double>(d.count()) * static_cast<double>(m_durationScale)));
	return std::chrono::milliseconds((std::max)(1LL, scaled));
}

void AnimationManager::StartInternal(AnimationToken& token, std::unique_ptr<Animation> animation,
                                     std::function<void()> onFinished){

	// token 状态块按需创建（移动后源 token 复用场景防御）
	if (token.m_state == nullptr){

		token.m_state = std::make_shared<AnimationTokenState>();

	}

	// 替换式重启：同 token 旧动画静默移除（不调 onFinished——onFinished 触发契约）
	DetachAnimation(*token.m_state);

	if (IsInstantMode()){
		std::shared_ptr<AnimationTokenState> state = token.m_state;
		const std::uint64_t id = m_nextId++;
		state->animationId = id;

		animation->CompleteImmediately();
		m_platformWindow.Invalidate();

		if (state->alive && state->animationId == id){
			state->animationId = 0;
			if (onFinished){
				onFinished();
			}
		}
		return;
	}

	const bool wasEmpty = m_active.empty();

	const std::uint64_t id = m_nextId++;

	token.m_state->animationId = id;

	auto entry = std::make_unique<Entry>();

	entry->id = id;
	entry->state = token.m_state;
	entry->animation = std::move(animation);
	entry->onFinished = std::move(onFinished);

	m_active.push_back(std::move(entry));

	// 空闲 → 活跃：启动统一 tick timer（0 → 1 才启动，避免重复调用重置周期）
	if (wasEmpty){

		m_platformWindow.StartTimer(kAnimationTickTimer, kAnimationTickIntervalMs);

		m_timerRunning = true;

		if (m_onTimerStarted){

			m_onTimerStarted();   // Window 重置 elapsed 锚点（首次 tick 的 elapsed 从此刻起算）

		}

	}

}

// ── 取消（d5——不调 onFinished；Tick 重入期间延迟删除）────────────────

void AnimationManager::Cancel(AnimationToken& token){

	if (token.m_state == nullptr || token.m_state->animationId == 0){

		return;   // 无关联动画——幂等 no-op

	}

	DetachAnimation(*token.m_state);

}

void AnimationManager::DetachAnimation(AnimationTokenState& state){

	if (state.animationId == 0){

		return;

	}

	for (size_t i = 0; i < m_active.size(); ++i){

		if (m_active[i]->id == state.animationId){

			if (m_ticking){

				m_active[i]->cancelled = true;   // 延迟删除——遍历安全（重入契约）

			}
			else{

				m_active.erase(m_active.begin() + static_cast<std::ptrdiff_t>(i));

				// ★ 审计 L1（机制订正版）：**非 tick 路径排空后必须停定时器**。
				// 原实现只在 `Tick` 的 ⑥ 段停 timer（:237-243），但 `Tick` 开头有
				// `if (m_active.empty()) return;`（:148-152）⇒ **永远不会执行到 ⑥**
				// ⇒ 在 tick 之外取消最后一个动画后，`WM_TIMER` 以 tick 间隔**空转不止**
				// （`HasActive()` 已假、但 timer 仍 armed），且下一次 `Start` 会看到
				// `wasEmpty == true` 而**再次 StartTimer**（重启已在跑的定时器 + 重置 elapsed 锚点）。
				// ⇒ 这是审计 L1 所述现象的真正机制；`m_timerRunning` 本意正是防这个，
				//   却从未在这条路径上被用来停 timer。
				if (m_active.empty() && m_timerRunning){

					m_platformWindow.StopTimer(kAnimationTickTimer);

					m_timerRunning = false;

				}

			}

			break;

		}

	}

	state.animationId = 0;

}

// ── 推进（d3+d9：elapsed 参数化；硬契约见类注释）────────────────────

void AnimationManager::Tick(std::chrono::milliseconds elapsed){

	if (m_active.empty()){

		return;

	}

	m_ticking = true;

	// 重入契约：本轮只推进 Tick 开始时已存在的动画——tickEnd 之后追加的（回调内 Start 的）不在本轮
	size_t tickEnd = m_active.size();

	size_t i = 0;

	bool anyApplied = false;

	while (i < tickEnd){

		Entry& entry = *m_active[i];

		// ① 失效/取消（token 析构标脏 / 重入期间 Cancel）→ 移除，不调 onFinished
		if (entry.cancelled || !entry.state->alive){

			EraseAt(i);

			--tickEnd;

			continue;   // 稳定删除：下一元素左移到 i，i 不增

		}

		// ② 推进（Advance 每次必触发 onValue——含最终帧；delay 期间未触发时 DidApplyOnLastAdvance() 为 false）
		bool finished = false;
		if (IsInstantMode()){
			entry.animation->CompleteImmediately();
			finished = true;
		}
		else{
			finished = entry.animation->Advance(elapsed);
		}
		if (entry.animation->DidApplyOnLastAdvance()){
			anyApplied = true;
		}

		// ③ 推进期间被 Cancel（含自身 onValue 内）或 **token 失效**——移除，不调 onFinished
		//（推进后立即检查：非完成路径的自身取消也要当帧出清，HasActive 即时反映。
		// ★ Phase 32/#61（审计 C2）：alive 检查与 ① 同源——onValue 内析构 token 宿主
		// 且该帧恰为完成帧时，原代码落到 ④ 把 onFinished 打在死对象上（违
		// AnimationToken.h:30「回调永不打在死对象上」契约）。TestCancelSelfInOnValue
		// 只覆盖 Cancel 路径故未抓到——补 TestDestroyTokenOnCompletionFrame）
		if (entry.cancelled || !entry.state->alive){

			EraseAt(i);

			--tickEnd;

			continue;

		}

		if (!finished){

			++i;

			continue;

		}

		// ④ 完成：解绑 token → 移除 → onFinished（重入安全——entry 已不在列表，
		// onFinished 内 Start/Cancel 对 m_active 的修改不影响本循环）
		entry.state->animationId = 0;

		std::function<void()> onFinished = std::move(entry.onFinished);

		entry.cancelled = true;

		EraseAt(i);

		--tickEnd;

		if (onFinished){

			onFinished();

		}

	}

	m_ticking = false;

	// ⑤ 失效聚合：本轮有任何 onValue 实际执行 → 一次重绘请求
	if (anyApplied){

		m_platformWindow.Invalidate();

	}

	// ⑥ 活跃归零 → 停 timer（空闲零开销）
	if (m_active.empty() && m_timerRunning){

		m_platformWindow.StopTimer(kAnimationTickTimer);

		m_timerRunning = false;

	}

}

bool AnimationManager::HasActive() const noexcept{

	return !m_active.empty();

}

void AnimationManager::SetOnTimerStarted(std::function<void()> callback){

	m_onTimerStarted = std::move(callback);

}

void AnimationManager::EraseAt(size_t index){

	m_active.erase(m_active.begin() + static_cast<std::ptrdiff_t>(index));

}

}

