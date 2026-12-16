# Phase 52 · 自由曲线与贝塞尔矢量路径（`StrokePath` / `FillPath`）

> 状态：**✅ 已实施并验证（2026-12-11）**。
> 规模锚点：用例 **678 → 688（+10）** · 公共头 **104 → 105（+1）** · 文档 **235 → 236（+1）**。

---

## 1. 背景与目标

为框架补齐平台无关的自由曲线、折线与二次/三次贝塞尔矢量路径能力（`Path` + `PaintContext::StrokePath` / `FillPath`），同时复用既有 CPU 覆盖度光栅化管线（`LineCoverageGrid`），实现 GDI 与 OpenGL 双后端像素级一致，并顺带关闭 `#48`（`DrawPolyline` 折线接缝残差）。

---

## 2. 公共 API 与渲染管线变更

### 2.1 `ECDI/include/ECDI/Core/Path.h`（新增公共头，同步收入 `ECDI/ECDI.h`）

- `PathVerb`：`MoveTo` / `LineTo` / `QuadTo` / `CubicTo` / `Close`。
- `FillRule`：`NonZero` / `EvenOdd`。
- `Path`：值语义链式构建器（`MoveTo` / `LineTo` / `QuadTo` / `CubicTo` / `Close` / `Clear` / `Empty` / `Segments`）。

### 2.2 命令流与后端接口

- `ECDI/include/ECDI/Render/RenderCommand.h`：新增 `StrokePathCommand`、`FillPathCommand` 并入 `RenderCommand` variant。
- `ECDI/include/ECDI/Render/PaintContext.h` / `PaintContext.cpp`：新增 `StrokePath(const Path&, float width, const Color&)` 与 `FillPath(const Path&, const Color&, FillRule = FillRule::NonZero)`。
- `ECDI/include/ECDI/Render/RenderingBackend.h`：新增纯虚接口 `StrokePath` 与 `FillPath`。
- `ECDI/include/ECDI/Render/Renderer.h` / `Renderer.cpp`：实现 `ScalePath`（DPI 缩放全部路径控制点与 `width`，`Close` 保持不变）。
- `ECDI/src/Render/RecordingBackend.h` / `RecordingBackend.cpp`：记录 `strokePathDraws` 与 `fillPathDraws`。

### 2.3 纯 CPU 覆盖度光栅化与双后端消费

- `ECDI/src/Render/PathCoverage.h` / `PathCoverage.cpp`：
  - `FlattenPath`：自适应 De Casteljau 细分（`kMaxSubdivDepth = 10`），先验校验坐标有限性与 `BackendContract::kMaxArcCoord` 上界。
  - `GeneratePathStrokeCoverage`：基于 `uint64_t` 子像素位掩码（`samples = 8`）求所有路径分段的**精确并集**，彻底消除多段折线交汇处的半透明叠加接缝残差（关闭 `#48`）。
  - `GeneratePathFillCoverage`：超采样扫描线填充，支持 `NonZero` 与 `EvenOdd`（含凹多边形与同向/反向嵌套孔洞），共享 `BackendContract::kMaxArcPixels` 像素上限。
- `GDIBackend` 与 `GLRenderer`：各自实现 `StrokePath` / `FillPath`，统一消费 `PathCoverage` 生成的 `LineCoverageGrid`。

---

## 3. 验收测试（`678 → 688`，+10 用例）

新增测试文件 `ECDI/src/Tests/PathTests.cpp`：

| 用例名 | 覆盖范围 |
|---|---|
| `Path.BuilderAndFlatteningQuadAndCubicBezier`（`T52-1`） | `Path` 链式构建与二次/三次贝塞尔细分 |
| `Path.StrokeCoverageCurveAndBounds`（`T52-2`） | 三次贝塞尔描边覆盖度、中心满覆盖与边缘 AA |
| `Path.StrokePolylineUnionNoSeamDoubleAlpha`（`T52-3`） | 多段折线交汇处精确并集，关闭 `#48` 接缝残差 |
| `Path.FillCoverageSquareAndConcaveShape`（`T52-4`） | 凹 L 形多边形填充与凹区零覆盖 |
| `Path.FillRuleNonZeroVsEvenOddHole`（`T52-5`） | `NonZero` vs `EvenOdd` 同向嵌套孔洞行为 |
| `Path.FillClosedBezierCircle`（`T52-6`） | 闭合三次贝塞尔近似圆填充 |
| `Path.NumericalSafetyNaNInfOversized`（`T52-7`） | `NaN` / `±Inf` / 超大坐标 / 零线宽 / 空路径安全退回 |
| `Path.CommandPipelineRecordingAndDpiScaling`（`T52-8`） | `PaintContext` → `Renderer` DPI 缩放 → `RecordingBackend` |
| `Path.GDIBackendRendersStrokeAndFillPixels`（`T52-9`） | GDI 离屏 DIB 真实像素读回 |
| `Path.DualBackendGdiAndGlPixelParity`（`T52-10`） | GDI 与 GL 双后端像素级一致性 |

---

## 4. 修订记录

- **v1.0（2026-12-11）**：初版落盘并完成 Phase 52 实施与验证。
