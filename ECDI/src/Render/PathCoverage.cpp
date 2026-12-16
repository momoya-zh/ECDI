#include "Render/PathCoverage.h"

#include "ECDI/Core/Logger.h"
#include "Render/BackendContract.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ECDI {
namespace {

constexpr int kMaxSubdivDepth = 10;

bool IsValidCoord(float v) noexcept {
	return std::isfinite(v) && std::fabs(v) <= BackendContract::kMaxArcCoord;
}

bool IsValidPoint(const Point& p) noexcept {
	return IsValidCoord(p.x) && IsValidCoord(p.y);
}

float DistSqToSegment(float px, float py, const Point& a, const Point& b) noexcept {
	const float vx = b.x - a.x;
	const float vy = b.y - a.y;
	const float wx = px - a.x;
	const float wy = py - a.y;
	const float lenSq = vx * vx + vy * vy;
	if (lenSq <= 1e-12f) {
		return wx * wx + wy * wy;
	}
	float t = (wx * vx + wy * vy) / lenSq;
	t = std::clamp(t, 0.0f, 1.0f);
	const float dx = px - (a.x + t * vx);
	const float dy = py - (a.y + t * vy);
	return dx * dx + dy * dy;
}

void SubdivideQuad(const Point& p0, const Point& p1, const Point& p2,
                   float tolSq, int depth, std::vector<Point>& out) {
	const float mx = 0.5f * (p0.x + p2.x);
	const float my = 0.5f * (p0.y + p2.y);
	const float dx = p1.x - mx;
	const float dy = p1.y - my;
	if (depth >= kMaxSubdivDepth || 0.25f * (dx * dx + dy * dy) <= tolSq) {
		out.push_back(p2);
		return;
	}
	const Point q0{ 0.5f * (p0.x + p1.x), 0.5f * (p0.y + p1.y) };
	const Point q1{ 0.5f * (p1.x + p2.x), 0.5f * (p1.y + p2.y) };
	const Point m{ 0.5f * (q0.x + q1.x), 0.5f * (q0.y + q1.y) };
	SubdivideQuad(p0, q0, m, tolSq, depth + 1, out);
	SubdivideQuad(m, q1, p2, tolSq, depth + 1, out);
}

float PointToChordDistSq(const Point& p, const Point& a, const Point& b) noexcept {
	const float vx = b.x - a.x;
	const float vy = b.y - a.y;
	const float lenSq = vx * vx + vy * vy;
	const float wx = p.x - a.x;
	const float wy = p.y - a.y;
	if (lenSq <= 1e-12f) {
		return wx * wx + wy * wy;
	}
	const float cross = wx * vy - wy * vx;
	return (cross * cross) / lenSq;
}

void SubdivideCubic(const Point& p0, const Point& p1, const Point& p2, const Point& p3,
                    float tolSq, int depth, std::vector<Point>& out) {
	const float d1 = PointToChordDistSq(p1, p0, p3);
	const float d2 = PointToChordDistSq(p2, p0, p3);
	if (depth >= kMaxSubdivDepth || (std::max)(d1, d2) <= tolSq) {
		out.push_back(p3);
		return;
	}
	const Point p01{ 0.5f * (p0.x + p1.x), 0.5f * (p0.y + p1.y) };
	const Point p12{ 0.5f * (p1.x + p2.x), 0.5f * (p1.y + p2.y) };
	const Point p23{ 0.5f * (p2.x + p3.x), 0.5f * (p2.y + p3.y) };
	const Point p012{ 0.5f * (p01.x + p12.x), 0.5f * (p01.y + p12.y) };
	const Point p123{ 0.5f * (p12.x + p23.x), 0.5f * (p12.y + p23.y) };
	const Point p0123{ 0.5f * (p012.x + p123.x), 0.5f * (p012.y + p123.y) };
	SubdivideCubic(p0, p01, p012, p0123, tolSq, depth + 1, out);
	SubdivideCubic(p0123, p123, p23, p3, tolSq, depth + 1, out);
}

struct Segment2D {
	Point a;
	Point b;
};

struct EdgeIntersection {
	float x;
	int dir;
};

} // namespace

std::vector<FlattenedSubpath> FlattenPath(const Path& path, float flatnessTol) {
	const auto& segs = path.Segments();
	if (segs.empty()) {
		return {};
	}

	const float tol = (std::max)(0.05f, std::isfinite(flatnessTol) ? flatnessTol : 0.25f);
	const float tolSq = tol * tol;

	std::vector<FlattenedSubpath> subpaths;
	FlattenedSubpath current;
	bool hasCurrent = false;

	auto ensureSubpath = [&]() {
		if (!hasCurrent) {
			current = FlattenedSubpath{};
			current.points.push_back(Point{ 0.0f, 0.0f });
			hasCurrent = true;
		}
	};

	for (const auto& seg : segs) {
		switch (seg.verb) {
			case PathVerb::MoveTo: {
				if (!IsValidPoint(seg.p1)) {
					return {};
				}
				if (hasCurrent && !current.points.empty()) {
					subpaths.push_back(std::move(current));
				}
				current = FlattenedSubpath{};
				current.points.push_back(seg.p1);
				hasCurrent = true;
				break;
			}
			case PathVerb::LineTo: {
				if (!IsValidPoint(seg.p1)) {
					return {};
				}
				ensureSubpath();
				current.points.push_back(seg.p1);
				break;
			}
			case PathVerb::QuadTo: {
				if (!IsValidPoint(seg.p1) || !IsValidPoint(seg.p2)) {
					return {};
				}
				ensureSubpath();
				const Point p0 = current.points.back();
				SubdivideQuad(p0, seg.p1, seg.p2, tolSq, 0, current.points);
				break;
			}
			case PathVerb::CubicTo: {
				if (!IsValidPoint(seg.p1) || !IsValidPoint(seg.p2) || !IsValidPoint(seg.p3)) {
					return {};
				}
				ensureSubpath();
				const Point p0 = current.points.back();
				SubdivideCubic(p0, seg.p1, seg.p2, seg.p3, tolSq, 0, current.points);
				break;
			}
			case PathVerb::Close: {
				if (hasCurrent && !current.points.empty()) {
					current.closed = true;
					subpaths.push_back(std::move(current));
					current = FlattenedSubpath{};
					hasCurrent = false;
				}
				break;
			}
		}
	}

	if (hasCurrent && !current.points.empty()) {
		subpaths.push_back(std::move(current));
	}

	return subpaths;
}

LineCoverageGrid GeneratePathStrokeCoverage(const Path& path, float width, int samples) {
	if (!std::isfinite(width) || width <= 0.0f || width > BackendContract::kMaxArcExtent || samples <= 0) {
		return {};
	}

	const auto subpaths = FlattenPath(path);
	if (subpaths.empty()) {
		return {};
	}

	std::vector<Segment2D> segments;
	for (const auto& sp : subpaths) {
		if (sp.points.size() < 2) {
			continue;
		}
		for (std::size_t i = 0; i + 1 < sp.points.size(); ++i) {
			segments.push_back(Segment2D{ sp.points[i], sp.points[i + 1] });
		}
		if (sp.closed) {
			segments.push_back(Segment2D{ sp.points.back(), sp.points.front() });
		}
	}

	if (segments.empty()) {
		return {};
	}

	const long effW = (std::max)(1L, std::lround(width));
	const float hw = static_cast<float>(effW) * 0.5f;
	const float hwSq = hw * hw;
	const float pad = hw + 1.0f;

	float fMinX = segments[0].a.x;
	float fMinY = segments[0].a.y;
	float fMaxX = segments[0].a.x;
	float fMaxY = segments[0].a.y;
	for (const auto& s : segments) {
		fMinX = (std::min)(fMinX, (std::min)(s.a.x, s.b.x));
		fMinY = (std::min)(fMinY, (std::min)(s.a.y, s.b.y));
		fMaxX = (std::max)(fMaxX, (std::max)(s.a.x, s.b.x));
		fMaxY = (std::max)(fMaxY, (std::max)(s.a.y, s.b.y));
	}

	const int minX = static_cast<int>(std::floor(fMinX - pad));
	const int minY = static_cast<int>(std::floor(fMinY - pad));
	const int maxX = static_cast<int>(std::ceil(fMaxX + pad));
	const int maxY = static_cast<int>(std::ceil(fMaxY + pad));
	const int bw = maxX - minX;
	const int bh = maxY - minY;
	if (bw <= 0 || bh <= 0) {
		return {};
	}

	const long long totalPixels = static_cast<long long>(bw) * static_cast<long long>(bh);
	if (totalPixels > BackendContract::kMaxArcPixels) {
		Logger::Log(LogLevel::Warning, L"PathCoverage: oversized stroke path skipped");
		return {};
	}

	LineCoverageGrid grid;
	grid.originX = minX;
	grid.originY = minY;
	grid.width = bw;
	grid.height = bh;
	grid.coverage.assign(static_cast<std::size_t>(totalPixels), 0);

	if (samples == 8) {
		std::vector<std::uint64_t> masks(static_cast<std::size_t>(totalPixels), 0);
		const float outerCull = hw + 0.75f;
		const float outerCullSq = outerCull * outerCull;
		const float innerFill = (hw > 0.75f) ? (hw - 0.75f) : -1.0f;
		const float innerFillSq = (innerFill > 0.0f) ? (innerFill * innerFill) : -1.0f;

		for (const auto& s : segments) {
			const int sx0 = (std::max)(minX, static_cast<int>(std::floor((std::min)(s.a.x, s.b.x) - pad)));
			const int sy0 = (std::max)(minY, static_cast<int>(std::floor((std::min)(s.a.y, s.b.y) - pad)));
			const int sx1 = (std::min)(maxX, static_cast<int>(std::ceil((std::max)(s.a.x, s.b.x) + pad)));
			const int sy1 = (std::min)(maxY, static_cast<int>(std::ceil((std::max)(s.a.y, s.b.y) + pad)));

			for (int py = sy0; py < sy1; ++py) {
				const std::size_t rowBase = static_cast<std::size_t>(py - minY) * static_cast<std::size_t>(bw);
				for (int px = sx0; px < sx1; ++px) {
					std::uint64_t& mask = masks[rowBase + static_cast<std::size_t>(px - minX)];
					if (mask == ~0ULL) {
						continue;
					}
					const float cdSq = DistSqToSegment(static_cast<float>(px) + 0.5f,
					                                   static_cast<float>(py) + 0.5f, s.a, s.b);
					if (cdSq > outerCullSq) {
						continue;
					}
					if (innerFillSq > 0.0f && cdSq <= innerFillSq) {
						mask = ~0ULL;
						continue;
					}
					for (int sy = 0; sy < 8; ++sy) {
						const float subY = static_cast<float>(py) + (static_cast<float>(sy) + 0.5f) / 8.0f;
						for (int sx = 0; sx < 8; ++sx) {
							const std::uint64_t bit = 1ULL << (sy * 8 + sx);
							if ((mask & bit) != 0) {
								continue;
							}
							const float subX = static_cast<float>(px) + (static_cast<float>(sx) + 0.5f) / 8.0f;
							if (DistSqToSegment(subX, subY, s.a, s.b) <= hwSq) {
								mask |= bit;
							}
						}
					}
				}
			}
		}

		for (std::size_t i = 0; i < masks.size(); ++i) {
			const unsigned cnt = static_cast<unsigned>(std::popcount(masks[i]));
			grid.coverage[i] = static_cast<std::uint8_t>((cnt * 255u + 32u) / 64u);
		}
		return grid;
	}

	const int totalSamples = samples * samples;
	const float invSamples = 1.0f / static_cast<float>(samples);
	for (int py = minY; py < maxY; ++py) {
		const std::size_t rowBase = static_cast<std::size_t>(py - minY) * static_cast<std::size_t>(bw);
		for (int px = minX; px < maxX; ++px) {
			int hits = 0;
			for (int sy = 0; sy < samples; ++sy) {
				const float subY = static_cast<float>(py) + (static_cast<float>(sy) + 0.5f) * invSamples;
				for (int sx = 0; sx < samples; ++sx) {
					const float subX = static_cast<float>(px) + (static_cast<float>(sx) + 0.5f) * invSamples;
					for (const auto& s : segments) {
						if (DistSqToSegment(subX, subY, s.a, s.b) <= hwSq) {
							++hits;
							break;
						}
					}
				}
			}
			grid.coverage[rowBase + static_cast<std::size_t>(px - minX)] =
				static_cast<std::uint8_t>((hits * 255 + totalSamples / 2) / totalSamples);
		}
	}
	return grid;
}

LineCoverageGrid GeneratePathFillCoverage(const Path& path, FillRule fillRule, int samples) {
	if (samples <= 0) {
		return {};
	}

	const auto subpaths = FlattenPath(path);
	if (subpaths.empty()) {
		return {};
	}

	std::vector<Segment2D> edges;
	for (const auto& sp : subpaths) {
		if (sp.points.size() < 2) {
			continue;
		}
		for (std::size_t i = 0; i + 1 < sp.points.size(); ++i) {
			if (sp.points[i].y != sp.points[i + 1].y) {
				edges.push_back(Segment2D{ sp.points[i], sp.points[i + 1] });
			}
		}
		if (sp.points.back().y != sp.points.front().y) {
			edges.push_back(Segment2D{ sp.points.back(), sp.points.front() });
		}
	}

	if (edges.empty()) {
		return {};
	}

	float fMinX = edges[0].a.x;
	float fMinY = edges[0].a.y;
	float fMaxX = edges[0].a.x;
	float fMaxY = edges[0].a.y;
	for (const auto& e : edges) {
		fMinX = (std::min)(fMinX, (std::min)(e.a.x, e.b.x));
		fMinY = (std::min)(fMinY, (std::min)(e.a.y, e.b.y));
		fMaxX = (std::max)(fMaxX, (std::max)(e.a.x, e.b.x));
		fMaxY = (std::max)(fMaxY, (std::max)(e.a.y, e.b.y));
	}

	const int minX = static_cast<int>(std::floor(fMinX));
	const int minY = static_cast<int>(std::floor(fMinY));
	const int maxX = static_cast<int>(std::ceil(fMaxX));
	const int maxY = static_cast<int>(std::ceil(fMaxY));
	const int bw = maxX - minX;
	const int bh = maxY - minY;
	if (bw <= 0 || bh <= 0) {
		return {};
	}

	const long long totalPixels = static_cast<long long>(bw) * static_cast<long long>(bh);
	if (totalPixels > BackendContract::kMaxArcPixels) {
		Logger::Log(LogLevel::Warning, L"PathCoverage: oversized fill path skipped");
		return {};
	}

	std::vector<float> accum(static_cast<std::size_t>(totalPixels), 0.0f);
	std::vector<EdgeIntersection> intersections;
	const float invSamples = 1.0f / static_cast<float>(samples);

	for (int py = minY; py < maxY; ++py) {
		const std::size_t rowBase = static_cast<std::size_t>(py - minY) * static_cast<std::size_t>(bw);
		for (int sy = 0; sy < samples; ++sy) {
			const float y = static_cast<float>(py) + (static_cast<float>(sy) + 0.5f) * invSamples;
			intersections.clear();

			for (const auto& e : edges) {
				const bool upward = e.a.y < e.b.y;
				const float yMin = upward ? e.a.y : e.b.y;
				const float yMax = upward ? e.b.y : e.a.y;
				if (yMin <= y && y < yMax) {
					const float t = (y - e.a.y) / (e.b.y - e.a.y);
					const float x = e.a.x + t * (e.b.x - e.a.x);
					intersections.push_back(EdgeIntersection{ x, upward ? 1 : -1 });
				}
			}

			if (intersections.size() < 2) {
				continue;
			}

			std::sort(intersections.begin(), intersections.end(),
			          [](const EdgeIntersection& lhs, const EdgeIntersection& rhs) {
				          return lhs.x < rhs.x;
			          });

			int winding = 0;
			for (std::size_t i = 0; i + 1 < intersections.size(); ++i) {
				winding += intersections[i].dir;
				const bool inside = (fillRule == FillRule::NonZero)
					? (winding != 0)
					: ((winding & 1) != 0);
				if (!inside) {
					continue;
				}

				const float x0 = std::clamp(intersections[i].x, static_cast<float>(minX), static_cast<float>(maxX));
				const float x1 = std::clamp(intersections[i + 1].x, static_cast<float>(minX), static_cast<float>(maxX));
				if (x1 <= x0) {
					continue;
				}

				const int pxStart = (std::max)(minX, static_cast<int>(std::floor(x0)));
				const int pxEnd = (std::min)(maxX - 1, static_cast<int>(std::floor(x1)));
				for (int px = pxStart; px <= pxEnd; ++px) {
					const float segL = (std::max)(x0, static_cast<float>(px));
					const float segR = (std::min)(x1, static_cast<float>(px + 1));
					if (segR > segL) {
						accum[rowBase + static_cast<std::size_t>(px - minX)] += (segR - segL);
					}
				}
			}
		}
	}

	LineCoverageGrid grid;
	grid.originX = minX;
	grid.originY = minY;
	grid.width = bw;
	grid.height = bh;
	grid.coverage.resize(static_cast<std::size_t>(totalPixels));
	for (std::size_t i = 0; i < accum.size(); ++i) {
		const long val = std::lround((accum[i] * invSamples) * 255.0f);
		grid.coverage[i] = static_cast<std::uint8_t>(std::clamp(val, 0L, 255L));
	}
	return grid;
}

} // namespace ECDI
