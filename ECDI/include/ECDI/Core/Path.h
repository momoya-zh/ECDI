#pragma once

#include "ECDI/Core/Point.h"

#include <cstdint>
#include <vector>

namespace ECDI {

/// @brief 矢量路径段命令（Phase 52：自由曲线与贝塞尔路径）
enum class PathVerb : std::uint8_t {
	MoveTo,
	LineTo,
	QuadTo,
	CubicTo,
	Close
};

/// @brief 矢量路径填充规则（Phase 52）
enum class FillRule : std::uint8_t {
	NonZero,
	EvenOdd
};

/// @brief 矢量路径单段数据
struct PathSegment {
	PathVerb verb = PathVerb::MoveTo;
	Point p1{};
	Point p2{};
	Point p3{};
};

/// @brief 平台无关的矢量路径值类型（Phase 52）
/// @details 支持 MoveTo / LineTo / QuadTo（二次贝塞尔）/ CubicTo（三次贝塞尔）/ Close，
///          提供链式构建接口，由 PaintContext::StrokePath / FillPath 消费。
class Path {
public:
	Path& MoveTo(const Point& p) {
		m_segments.push_back(PathSegment{ PathVerb::MoveTo, p, {}, {} });
		return *this;
	}

	Path& MoveTo(float x, float y) {
		return MoveTo(Point{ x, y });
	}

	Path& LineTo(const Point& p) {
		m_segments.push_back(PathSegment{ PathVerb::LineTo, p, {}, {} });
		return *this;
	}

	Path& LineTo(float x, float y) {
		return LineTo(Point{ x, y });
	}

	Path& QuadTo(const Point& control, const Point& end) {
		m_segments.push_back(PathSegment{ PathVerb::QuadTo, control, end, {} });
		return *this;
	}

	Path& QuadTo(float cx, float cy, float ex, float ey) {
		return QuadTo(Point{ cx, cy }, Point{ ex, ey });
	}

	Path& CubicTo(const Point& c1, const Point& c2, const Point& end) {
		m_segments.push_back(PathSegment{ PathVerb::CubicTo, c1, c2, end });
		return *this;
	}

	Path& CubicTo(float c1x, float c1y, float c2x, float c2y, float ex, float ey) {
		return CubicTo(Point{ c1x, c1y }, Point{ c2x, c2y }, Point{ ex, ey });
	}

	Path& Close() {
		m_segments.push_back(PathSegment{ PathVerb::Close, {}, {}, {} });
		return *this;
	}

	void Clear() noexcept {
		m_segments.clear();
	}

	[[nodiscard]] bool Empty() const noexcept {
		return m_segments.empty();
	}

	[[nodiscard]] const std::vector<PathSegment>& Segments() const noexcept {
		return m_segments;
	}

private:
	std::vector<PathSegment> m_segments;
};

} // namespace ECDI
