#pragma once

#include "ECDI/Core/Path.h"
#include "Render/LineCoverage.h"

#include <vector>

namespace ECDI {

struct FlattenedSubpath {
	std::vector<Point> points;
	bool closed = false;
};

/// @brief 将 Path 中的二次/三次贝塞尔曲线按像素平坦度阈值自适应细分为折线子路径
/// @details 任何非有限或超界（|coord| > BackendContract::kMaxArcCoord）坐标均安全拒绝并返回空。
std::vector<FlattenedSubpath> FlattenPath(const Path& path, float flatnessTol = 0.25f);

/// @brief 生成矢量路径描边覆盖度网格（所有分段精确并集——无折线接缝残差，关闭 #48）
LineCoverageGrid GeneratePathStrokeCoverage(const Path& path, float width, int samples = 8);

/// @brief 生成矢量路径填充覆盖度网格（支持 NonZero / EvenOdd 填充规则与带孔/凹多边形）
LineCoverageGrid GeneratePathFillCoverage(const Path& path,
                                          FillRule fillRule = FillRule::NonZero,
                                          int samples = 8);

} // namespace ECDI
