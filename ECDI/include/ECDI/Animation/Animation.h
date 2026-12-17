#pragma once

#include "ECDI/Animation/Easing.h"
#include "ECDI/Core/Color.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>

namespace ECDI{

/// @brief 动画基类（9.6；d6 值回调式——Animation 是纯「时间→值」计算器，不认识目标）
/// @details 契约：
/// - Advance 每次调用必触发 onValue（含到达终点的最后一帧——终值必须经过 onValue 应用到目标）
/// - 返回 true = 到达终点（onValue(final) 已执行）；Manager 负责随后调 onFinished 并移除
class Animation{
public:

	virtual ~Animation() = default;

	/// @brief 推进 elapsed 毫秒并应用当前插值
	/// @param elapsed 距上次推进的真实时长（Tick(elapsed) 参数化——manager 不持时钟）
	/// @return true = 到达终点（终值已经 onValue 应用）
	virtual bool Advance(std::chrono::milliseconds elapsed) = 0;

	/// @brief 立即完成并应用终值（无动效模式 / reduced-motion 同步直达路径）
	virtual void CompleteImmediately() = 0;

	/// @brief 最近一次 Advance 是否实际调用了 onValue（delay 期间未触发时不虚增 Invalidate）
	[[nodiscard]] virtual bool DidApplyOnLastAdvance() const noexcept{ return true; }

	/// @brief 当前瞬时速度（供 SpringAnimation 替换式重启时速度连续继承）
	[[nodiscard]] virtual float CurrentVelocity() const noexcept{ return 0.0f; }

};

namespace Detail{

/// @brief 归一化进度计算（Float/Color 共用；elapsed 累加 → t = clamp(elapsed/duration)）
inline float NormalizeProgress(
	std::chrono::milliseconds& elapsedAccumulated,
	std::chrono::milliseconds elapsed,
	std::chrono::milliseconds duration) noexcept
{
	using namespace std::chrono;

	elapsedAccumulated += elapsed;

	if (duration <= milliseconds::zero()){

		return 1.0f;   // 零时长 = 立即完成（终值直达）

	}

	const double t = static_cast<double>(elapsedAccumulated.count())
		/ static_cast<double>(duration.count());

	return static_cast<float>(std::clamp(t, 0.0, 1.0));

}

}

/// @brief float 值动画（S2 展开高度等）
class FloatAnimation final: public Animation{
public:

	using ValueCallback = std::function<void(float)>;

	FloatAnimation(float from, float to,
	               std::chrono::milliseconds duration, EasingCurve easing,
	               ValueCallback onValue,
	               std::chrono::milliseconds delay = std::chrono::milliseconds{0})
		: m_from(from), m_to(to)
		, m_duration(duration), m_delay(delay > std::chrono::milliseconds::zero() ? delay : std::chrono::milliseconds::zero())
		, m_easing(easing)
		, m_onValue(std::move(onValue)){}

	bool Advance(std::chrono::milliseconds elapsed) override{

		const auto clampedElapsed = (elapsed > std::chrono::milliseconds::zero())
			? elapsed
			: std::chrono::milliseconds::zero();

		if (m_delay > std::chrono::milliseconds::zero() && m_elapsed < m_delay){
			m_elapsed += clampedElapsed;
			if (m_elapsed < m_delay){
				m_appliedLast = false;
				return false;
			}
			const auto overflow = m_elapsed - m_delay;
			std::chrono::milliseconds activeElapsed{0};
			const float t = Detail::NormalizeProgress(activeElapsed, overflow, m_duration);
			const float eased = m_easing.Evaluate(t);
			m_onValue(m_from + (m_to - m_from) * eased);
			m_appliedLast = true;
			return t >= 1.0f;
		}

		std::chrono::milliseconds activeElapsed = (m_elapsed > m_delay)
			? (m_elapsed - m_delay)
			: std::chrono::milliseconds::zero();
		m_elapsed += clampedElapsed;

		const float t = Detail::NormalizeProgress(activeElapsed, clampedElapsed, m_duration);

		const float eased = m_easing.Evaluate(t);

		m_onValue(m_from + (m_to - m_from) * eased);

		m_appliedLast = true;

		return t >= 1.0f;

	}

	void CompleteImmediately() override{
		m_appliedLast = true;
		m_onValue(m_to);
	}

	[[nodiscard]] bool DidApplyOnLastAdvance() const noexcept override{
		return m_appliedLast;
	}

private:

	float m_from;						///< 起始值（替换式重启下 = 调用方传的当前呈现值）
	float m_to;							///< 目标值

	std::chrono::milliseconds m_duration;	///< 总时长（真实 elapsed 累加对比，非 tick 计数）
	std::chrono::milliseconds m_delay{0};	///< 可选延时（期间不调 onValue）
	EasingCurve m_easing;				///< 缓动曲线

	std::chrono::milliseconds m_elapsed{0};	///< 已累计推进时长

	bool m_appliedLast = true;

	ValueCallback m_onValue;			///< 值回调（每 tick 调用；持有者自写属性）

};

/// @brief Color 值动画（S1 Button 状态色过渡；RGBA 四通道各自 lerp）
class ColorAnimation final: public Animation{
public:

	using ValueCallback = std::function<void(const Color&)>;

	ColorAnimation(Color from, Color to,
	               std::chrono::milliseconds duration, EasingCurve easing,
	               ValueCallback onValue,
	               std::chrono::milliseconds delay = std::chrono::milliseconds{0})
		: m_from(from), m_to(to)
		, m_duration(duration), m_delay(delay > std::chrono::milliseconds::zero() ? delay : std::chrono::milliseconds::zero())
		, m_easing(easing)
		, m_onValue(std::move(onValue)){}

	bool Advance(std::chrono::milliseconds elapsed) override{

		const auto clampedElapsed = (elapsed > std::chrono::milliseconds::zero())
			? elapsed
			: std::chrono::milliseconds::zero();

		float t = 0.0f;
		if (m_delay > std::chrono::milliseconds::zero() && m_elapsed < m_delay){
			m_elapsed += clampedElapsed;
			if (m_elapsed < m_delay){
				m_appliedLast = false;
				return false;
			}
			const auto overflow = m_elapsed - m_delay;
			std::chrono::milliseconds activeElapsed{0};
			t = Detail::NormalizeProgress(activeElapsed, overflow, m_duration);
		}
		else{
			std::chrono::milliseconds activeElapsed = (m_elapsed > m_delay)
				? (m_elapsed - m_delay)
				: std::chrono::milliseconds::zero();
			m_elapsed += clampedElapsed;
			t = Detail::NormalizeProgress(activeElapsed, clampedElapsed, m_duration);
		}

		const float eased = m_easing.Evaluate(t);

		Color value;

		value.r = m_from.r + (m_to.r - m_from.r) * eased;
		value.g = m_from.g + (m_to.g - m_from.g) * eased;
		value.b = m_from.b + (m_to.b - m_from.b) * eased;
		value.a = m_from.a + (m_to.a - m_from.a) * eased;

		m_onValue(value);

		m_appliedLast = true;

		return t >= 1.0f;

	}

	void CompleteImmediately() override{
		m_appliedLast = true;
		m_onValue(m_to);
	}

	[[nodiscard]] bool DidApplyOnLastAdvance() const noexcept override{
		return m_appliedLast;
	}

private:

	Color m_from;						///< 起始色（调用方传的当前呈现色）
	Color m_to;							///< 目标色

	std::chrono::milliseconds m_duration;	///< 总时长
	std::chrono::milliseconds m_delay{0};	///< 可选延时
	EasingCurve m_easing;				///< 缓动曲线

	std::chrono::milliseconds m_elapsed{0};	///< 已累计推进时长

	bool m_appliedLast = true;

	ValueCallback m_onValue;			///< 值回调

};

/// @brief 弹簧物理参数（闭式阻尼谐振子）
struct SpringSpec{

	float stiffness = 320.0f;	///< 刚度 k
	float damping = 32.0f;		///< 阻尼 c
	float mass = 1.0f;			///< 质量 m
	float restDelta = 0.25f;	///< 静止位置阈值
	float restSpeed = 0.5f;		///< 静止速度阈值

	[[nodiscard]] static constexpr SpringSpec Snappy() noexcept{
		return SpringSpec{ 420.0f, 38.0f, 1.0f, 0.25f, 0.5f };
	}

	[[nodiscard]] static constexpr SpringSpec Smooth() noexcept{
		return SpringSpec{ 260.0f, 30.0f, 1.0f, 0.25f, 0.5f };
	}

	[[nodiscard]] static constexpr SpringSpec Gentle() noexcept{
		return SpringSpec{ 180.0f, 24.0f, 1.0f, 0.25f, 0.5f };
	}

};

/// @brief 阻尼谐振子弹簧动画（解析解——任意步长无条件稳定，支持初速度继承）
class SpringAnimation final: public Animation{
public:

	using ValueCallback = std::function<void(float)>;

	SpringAnimation(float from, float to,
	                const SpringSpec& spec,
	                ValueCallback onValue,
	                float initialVelocity = 0.0f,
	                std::chrono::milliseconds delay = std::chrono::milliseconds{0},
	                float durationScale = 1.0f)
		: m_to(to)
		, m_value(from)
		, m_velocity(std::isfinite(initialVelocity) ? initialVelocity : 0.0f)
		, m_spec(spec)
		, m_delay(delay > std::chrono::milliseconds::zero() ? delay : std::chrono::milliseconds::zero())
		, m_durationScale(std::isfinite(durationScale) && durationScale > 0.0f ? durationScale : 1.0f)
		, m_onValue(std::move(onValue)){}

	bool Advance(std::chrono::milliseconds elapsed) override{
		const auto clampedElapsed = (elapsed > std::chrono::milliseconds::zero())
			? elapsed
			: std::chrono::milliseconds::zero();

		std::chrono::milliseconds activeStep = clampedElapsed;
		if (m_delay > std::chrono::milliseconds::zero() && m_elapsed < m_delay){
			m_elapsed += clampedElapsed;
			if (m_elapsed < m_delay){
				m_appliedLast = false;
				return false;
			}
			activeStep = m_elapsed - m_delay;
		}
		else{
			m_elapsed += clampedElapsed;
		}

		if (!std::isfinite(m_spec.stiffness) || m_spec.stiffness <= 0.0f ||
		    !std::isfinite(m_spec.mass) || m_spec.mass <= 0.0f ||
		    !std::isfinite(m_spec.damping) || m_spec.damping < 0.0f ||
		    !std::isfinite(m_value) || !std::isfinite(m_to)){
			CompleteImmediately();
			return true;
		}

		const double dt = (static_cast<double>(activeStep.count()) / 1000.0) / static_cast<double>(m_durationScale);
		m_activeSeconds += dt;

		if (dt > 0.0){
			const double m = static_cast<double>(m_spec.mass);
			const double k = static_cast<double>(m_spec.stiffness);
			const double c = static_cast<double>(m_spec.damping);
			const double omega0 = std::sqrt(k / m);
			const double zeta = c / (2.0 * std::sqrt(k * m));

			const double x0 = static_cast<double>(m_value) - static_cast<double>(m_to);
			const double v0 = static_cast<double>(m_velocity);

			double x = 0.0;
			double v = 0.0;

			if (zeta < 1.0 - 1e-6){
				// 欠阻尼
				const double omegaD = omega0 * std::sqrt(1.0 - zeta * zeta);
				const double decay = std::exp(-zeta * omega0 * dt);
				const double A = x0;
				const double B = (v0 + zeta * omega0 * x0) / omegaD;
				const double cosTerm = std::cos(omegaD * dt);
				const double sinTerm = std::sin(omegaD * dt);
				x = decay * (A * cosTerm + B * sinTerm);
				v = decay * ((-zeta * omega0 * A + omegaD * B) * cosTerm
				             + (-zeta * omega0 * B - omegaD * A) * sinTerm);
			}
			else if (zeta <= 1.0 + 1e-6){
				// 临界阻尼
				const double decay = std::exp(-omega0 * dt);
				const double A = x0;
				const double B = v0 + omega0 * x0;
				x = decay * (A + B * dt);
				v = decay * (B - omega0 * (A + B * dt));
			}
			else{
				// 过阻尼
				const double s = omega0 * std::sqrt(zeta * zeta - 1.0);
				const double r1 = -omega0 * zeta + s;
				const double r2 = -omega0 * zeta - s;
				const double c1 = (v0 - r2 * x0) / (r1 - r2);
				const double c2 = x0 - c1;
				const double e1 = std::exp(r1 * dt);
				const double e2 = std::exp(r2 * dt);
				x = c1 * e1 + c2 * e2;
				v = c1 * r1 * e1 + c2 * r2 * e2;
			}

			m_value = static_cast<float>(static_cast<double>(m_to) + x);
			m_velocity = static_cast<float>(v);
		}

		const float restDelta = (m_spec.restDelta > 0.0f) ? m_spec.restDelta : 0.01f;
		const float restSpeed = (m_spec.restSpeed > 0.0f) ? m_spec.restSpeed : 0.1f;
		const bool settled = (std::fabs(m_value - m_to) <= restDelta && std::fabs(m_velocity) <= restSpeed)
			|| (m_activeSeconds >= 10.0);

		if (settled){
			m_value = m_to;
			m_velocity = 0.0f;
		}

		m_appliedLast = true;
		m_onValue(m_value);
		return settled;
	}

	void CompleteImmediately() override{
		m_value = m_to;
		m_velocity = 0.0f;
		m_appliedLast = true;
		m_onValue(m_to);
	}

	[[nodiscard]] bool DidApplyOnLastAdvance() const noexcept override{
		return m_appliedLast;
	}

	[[nodiscard]] float CurrentVelocity() const noexcept override{
		return m_velocity;
	}

private:

	float m_to;
	float m_value;
	float m_velocity = 0.0f;
	SpringSpec m_spec{};
	std::chrono::milliseconds m_delay{0};
	float m_durationScale = 1.0f;
	std::chrono::milliseconds m_elapsed{0};
	double m_activeSeconds = 0.0;
	bool m_appliedLast = true;
	ValueCallback m_onValue;

};

}

