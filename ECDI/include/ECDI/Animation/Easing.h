#pragma once

namespace ECDI{

/// @brief 缓动曲线枚举（9.6 动画系统——四种一步到位，纯数学成本恒定）
/// @details enum + switch 而非函数指针：动画对象内存布局稳定、可比较、测试可枚举。
enum class Easing{

	Linear,		///< 线性：t
	EaseIn,		///< 慢→快：t²
	EaseOut,	///< 快→慢：1-(1-t)²
	EaseInOut	///< 慢→快→慢：对称组合

};

/// @brief 应用缓动曲线（纯函数）
/// @param easing 缓动类型
/// @param t 归一化进度
/// @return eased 值，**恒 ∈ [0,1]**（本函数自行 clamp —— 审计 L4 修复）
/// @details ★★ **契约变更（审计 L4，2026-10-13）**：修复前本函数**不 clamp**，
///          而头注释又承诺 `t ∈ [0,1] → eased ∈ [0,1]` ⇒ `EaseIn(2) == 4` 这类
///          越界**静默破坏承诺**（调用方若依赖该承诺做几何插值，会得到 >100% 的值）。
///          ⇒ 现由**函数自身强制值域**（`std::clamp(t, 0, 1)`）。
///          ★ **零行为变化**：生产路径的 t 恒在 [0,1]
///          （`Detail::NormalizeProgress` 已 clamp，见 `Animation.h:49`）⇒ 既有调用逐位无影响。
///          ★ 新增的 `default` 分支对未知枚举 `FRAMEWORK_ASSERT(false)`（不再静默回落 Linear
///          ——那会掩盖未来枚举，同 `EventRouter` M21 的穷尽性纪律）。
float ApplyEasing(Easing easing, float t) noexcept;

/// @brief 三次贝塞尔缓动曲线（P0=(0,0), P1=(x1,y1), P2=(x2,y2), P3=(1,1)）
struct CubicBezier{

	float x1 = 0.0f;
	float y1 = 0.0f;
	float x2 = 1.0f;
	float y2 = 1.0f;

	constexpr CubicBezier() noexcept = default;
	constexpr CubicBezier(float x1_, float y1_, float x2_, float y2_) noexcept
		: x1(x1_), y1(y1_), x2(x2_), y2(y2_){}

	constexpr bool operator==(const CubicBezier& other) const noexcept = default;

	/// @brief 计算归一化进度 t ∈ [0,1] 对应的曲线输出 y
	[[nodiscard]] float Evaluate(float t) const noexcept;

};

/// @brief 统一缓动曲线值类型（兼容既有 Easing 枚举与 CubicBezier，含 Fluent 2 预设）
class EasingCurve{
public:

	constexpr EasingCurve(Easing easing = Easing::Linear) noexcept
		: m_isBezier(false), m_easing(easing){}

	constexpr EasingCurve(CubicBezier bezier) noexcept
		: m_isBezier(true), m_bezier(bezier){}

	[[nodiscard]] float Evaluate(float t) const noexcept{
		return m_isBezier ? m_bezier.Evaluate(t) : ApplyEasing(m_easing, t);
	}

	[[nodiscard]] constexpr bool IsCubicBezier() const noexcept{ return m_isBezier; }

	/// @brief Fluent 2 标准减速曲线（快出慢停）
	[[nodiscard]] static constexpr CubicBezier Decelerate() noexcept{
		return CubicBezier{ 0.0f, 0.0f, 0.0f, 1.0f };
	}

	/// @brief Fluent 2 柔和减速曲线
	[[nodiscard]] static constexpr CubicBezier FluentDecelerate() noexcept{
		return CubicBezier{ 0.1f, 0.9f, 0.2f, 1.0f };
	}

	/// @brief Fluent 2 加速曲线（慢出快收）
	[[nodiscard]] static constexpr CubicBezier Accelerate() noexcept{
		return CubicBezier{ 0.7f, 0.0f, 1.0f, 0.5f };
	}

	/// @brief 标准对称贝塞尔曲线
	[[nodiscard]] static constexpr CubicBezier Standard() noexcept{
		return CubicBezier{ 0.2f, 0.0f, 0.0f, 1.0f };
	}

private:

	bool m_isBezier = false;
	Easing m_easing = Easing::Linear;
	CubicBezier m_bezier{};

};

}

