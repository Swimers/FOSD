# GPU 变形重构与着色渲染加速架构（方案 A）

本文档说明 FOSD 在 `Swimers/gpu-deformation-shader` 分支中实现的 **VTK OpenGL2 Shader 融合变形加速管线（方案 A，里程碑 M1–M4）**，涵盖数学基础、分层架构、四阶段改动清单、分级冗余降级机制、运行时配置、盲审修复记录与实测验证数据。

---

## 1. 背景与数学基础

原有 `CalculationWorker::publishResult` 每帧在 CPU 上串行遍历 `QMap<vtkIdType, QVector<double>>` 的全部网格顶点，逐点调用 `IFrameIFE::calculateDisplacement(pos, dofs)` 并构造两个 `QMap`（`displacementMap` 与 `deformedModel`），随后 `DeformationRenderer` 再在 GUI 线程把点集拷贝回 `vtkPoints` 并上传至 GPU。随着数字孪生网格规模增至十万级以上，该链路存在三重瓶颈：

1. **逐点虚拟调用与 `QMap` 内存分配**：每帧反复构造与哈希/红黑树插入；
2. **CPU → GPU 全量顶点回传**：每帧重新上传整张网格的 VBO；
3. **着色与拾取耦合全量点阵**：标量云图每帧遍历全点写 `vtkDoubleArray`，大倍率形变下依赖 CPU 变形后的几何。

对 FOSD 全部 7 种变形重构算法进行数学剖析后发现，它们对每个静态网格顶点 $p_i=(x_i,y_i,z_i)$ 均满足**统一仿射线性结构**：

$$\mathbf{u}_i(\mathbf{d}) = \mathbf{c}_i + \sum_{k=\text{offset}_i}^{\text{offset}_i+\text{count}_i-1} \mathbf{w}_k \cdot d_{\text{idx}_k}$$

- $\mathbf{d} \in \mathbb{R}^{M}$ 为每帧极小的自由度向量（$M \in [12, 54]$）；
- $\mathbf{c}_i \in \mathbb{R}^3$ 为与网格几何绑定的静态常数偏置（例如 `ImuBSplineSurface` 的参考高度基准）；
- $(\text{idx}_k, \mathbf{w}_k)$ 为仅与**静态网格坐标和算法参数**有关的稀疏 CSR 权重表（每顶点非零项通常 $\le 24$）。

因此，**静态权重只在模型加载或算法/标定变更时离线编译一次**；实时帧只需把 $\le 54$ 个自由度 `uFosdDofs[64]` 传入 OpenGL Vertex Shader，由 GPU 零拷贝完成全顶点形变、片元法线重算、标量 LUT 着色与 Compute Shader 自动色阶归约。

---

## 2. 总体架构与数据流

```text
[模型加载 / 算法切换]
    │
    ▼
CalculationWorker::compileWeights()
    └── WeightCompiler::compile()  (一次预编译，全 7 种算法统一 CSR)
            └── CompiledDeformationModel (const shared_ptr，跨线程只读共享)
                    ├── double 原始权重 (CPU 扁平并行求值 / 精确单点拾取反算)
                    └── float32 打包权重 (packForGpu -> GL_RGBA32F TBO / GL 4.3 SSBO)

[每帧解算]
    │  仅求解 M <= 54 个 nodeDofs
    ├── GPU 活跃 (gpuDeferredPoints = true):
    │       跳过全点循环与 QMap 构造，直接发布 (compiledModel, nodeDofs, geometrySource)
    │           ├── DeformationPolyDataMapper (Vertex Shader TBO 实时变形 + 片元 dFdx/dFdy 法线 + LUT)
    │           ├── GpuScalarReducer          (GL 4.3 Compute Shader 256 线程组归约 min/max；GL 3.3 轻回退)
    │           ├── PointPicker               (vtkHardwareSelector 细胞 ID 拾取 + 3 顶点 CPU double 反算)
    │           └── KeyPointManager           (仅对已选/显示关键点做单点 double 精确反算)
    │
    └── CPU 路径 / 降级 (gpuDeferredPoints = false):
            evaluateAllMm() 扁平并行求值 -> DeformationRenderer 原地写入 vtkPoints (零 QMap 分配)
```

---

## 3. 分阶段实现与改动清单（M1–M4 + 盲审加固）

工作树分支 `Swimers/gpu-deformation-shader` 基于 `FOSD_Modern`（`a7d9fb3`），包含 5 个原子提交（共修改/新增 48 个文件，`+3332 / -72` 行）：

| 阶段 | Commit | 核心内容 |
| --- | --- | --- |
| **M1** | `2139f93` | 统一仿射 CSR 权重预编译、7 算法权重导出、扁平 CPU 并行求值与延迟结果协议 |
| **M2** | `49f75f5` | OpenGL 能力三级探测、`DeformationPolyDataMapper`（TBO + Vertex/Fragment Shader）与故障降级 |
| **M3** | `6fe49f2` | GPU LUT 标量云图着色、`GpuScalarReducer`（OpenGL 4.3 Compute Shader + SSBO）与 GL 3.3 回退 |
| **M4** | `92b027a` | GPU 延迟单点双精度反算、动态包围盒防裁剪、加速模式配置持久化与工作台联动 |
| **盲审加固** | `9efa392` | 修复独立盲审发现的 VBO ShiftScale、VTK Shader 锚点、Compute 生命周期、硬件拾取与 Qt GL 上下文协商等 9 项缺陷 |

### 3.1 M1：统一权重预编译与扁平 CPU 加速

- **新增核心数据结构**：[`src/core/models/DeformationWeights.h`](../../src/core/models/DeformationWeights.h)、[`src/core/models/DeformationWeights.cpp`](../../src/core/models/DeformationWeights.cpp)
  - 定义 `PointWeightEntry`、`CompiledDeformationModel`、`GpuPackedWeights`；
  - 提供 `evaluatePointMm()`（单点 `double` 精度）、`evaluateAllMm()`（多线程扁平连续数组求值）、`packForGpu()`（打包为 `GL_RGBA32F` 友好的 `(dofIndex, wx, wy, wz)` 连续向量）以及 `estimateMaxDisplacementBoundMm()`（基于预计算的 `maxRowWeightL1` 与 `maxConstOffset` 做 $O(M)$ 上界估计，供视锥防裁剪使用）。
- **权重编译器**：[`src/calculation/WeightCompiler.h`](../../src/calculation/WeightCompiler.h)
  - 遍历网格点调用算法 `compilePointWeights()`，自动归并同 `dofIndex` 权重、剔除极小零项并预计算行 $L_1$ 范数上界。
- **全部 7 算法权重导出**：
  - 接口扩展：[`src/calculation/interfaces/IFrameIFE.h`](../../src/calculation/interfaces/IFrameIFE.h)
  - FBG 3 算法：[`HYYIFE`](../../src/calculation/fbg/HYYIFE.cpp)、[`Wing3FbgIFE`](../../src/calculation/fbg/Wing3FbgIFE.cpp)、[`YzxFiveIFE`](../../src/calculation/fbg/YzxFiveIFE.cpp)
  - IMU 4 算法：[`ImuBSplineIFE`](../../src/calculation/imu/ImuBSplineIFE.cpp)、[`ImuBSplineSurface`](../../src/calculation/imu/ImuBSplineSurface.cpp)、[`ImuMembraneIFE`](../../src/calculation/imu/ImuMembraneIFE.cpp)（同时覆盖 `ImuLagrange1m` 与 `ImuQ81m`）
- **结果模型与控制层**：[`src/core/models/ModelData.h`](../../src/core/models/ModelData.h)、[`src/calculation/CalculationControl.h`](../../src/calculation/CalculationControl.h)、[`src/calculation/CalculationControl.cpp`](../../src/calculation/CalculationControl.cpp)
  - `CalculationResult` 新增 `compiledModel`、`gpuDeferredPoints`、`flatDisplacementsMm`；
  - `CalculationControl::setGpuDeformationEnabled(bool)` 切换全量扁平求值与 GPU 延迟求值，并在静态模型或算法变更时增量重编权重。
- **渲染端原地更新**：[`src/visualization/render/DeformationRenderer.cpp`](../../src/visualization/render/DeformationRenderer.cpp)
  - CPU 扁平路径直接原地写入 `vtkPoints` 双精度缓冲，不构造 `QMap`。

### 3.2 M2：OpenGL 能力探测与 Shader 变形管线

- **能力探测与三级冗余**：[`src/visualization/render/GpuCapabilityProbe.h`](../../src/visualization/render/GpuCapabilityProbe.h)、[`src/visualization/render/GpuCapabilityProbe.cpp`](../../src/visualization/render/GpuCapabilityProbe.cpp)
  - 探测 OpenGL 主/次版本、`GL_VENDOR`/`GL_RENDERER`、`GL_MAX_TEXTURE_BUFFER_SIZE`、`GL_MAX_VERTEX_UNIFORM_COMPONENTS`；
  - 黑名单拦截软件光栅器（`Microsoft Basic Render Driver`、`GDI Generic`、`llvmpipe`、`softpipe`、`SwiftShader`）；
  - 分级输出：`Gl43Compute`（OpenGL $\ge 4.3$）、`Gl33Shader`（OpenGL $\ge 3.3$ 且满足资源下限）、`CpuFallback`（不满足或强制关闭）。
- **GPU 变形 Mapper**：[`src/visualization/render/DeformationPolyDataMapper.h`](../../src/visualization/render/DeformationPolyDataMapper.h)、[`src/visualization/render/DeformationPolyDataMapper.cpp`](../../src/visualization/render/DeformationPolyDataMapper.cpp)
  - 继承 `vtkOpenGLPolyDataMapper`，构造时禁用 `AUTO_SHIFT_SCALE`（`SetVBOShiftScaleMethod(DISABLE_SHIFT_SCALE)`），保证 `vertexMC.xyz` 与物理毫米坐标完全一致；
  - 静态权重经 `vtkOpenGLBufferObject` + `vtkTextureObject::CreateTextureBuffer` 上传为 `GL_RGBA32F` TBO；每顶点挂载 `aFosdSpan(offset, count)` 与 `aFosdConstOffset(cx, cy, cz)` 顶点属性；
  - 重写 VTK 9.7.3 的 `ReplaceShaderPositionVC`、`ReplaceShaderNormal` 与 `ReplaceShaderColor`：
    - 顶点阶段读取 TBO 计算变形位移（支持 `Displacement` 与 `SurfacePositions` 两种模式）；
    - 片元阶段使用 `normalize(cross(dFdx(vertexVCVSOutput.xyz), dFdy(vertexVCVSOutput.xyz)))` 修正大形变后的光照法线；
    - 硬件拾取阶段（`ren->GetSelector() != nullptr`）自动屏蔽自定义标量着色，确保选择缓冲 ID 编码不受干扰。
  - 若 Shader 编译/链接失败或设置故障标记，置 `m_shaderFaulted = true` 自动回落 CPU。

### 3.3 M3：GPU LUT 云图着色与 Compute Shader 自动色阶归约

- **GPU 标量 LUT 采样**：[`DeformationPolyDataMapper.cpp`](../../src/visualization/render/DeformationPolyDataMapper.cpp)
  - 将 `vtkLookupTable` 采样为 256×1 `GL_RGBA8` 2D 纹理（`CLAMP_TO_EDGE` + `LINEAR`），按纹素中心 `(0.5 + t * 255.0) / 256.0` 映射颜色，并保留 VTK 漫反射/环境光照明（`diffuseIntensity * fosdRgb + ambientIntensity * fosdRgb`）；
  - 支持 `X`/`Y`/`Z`/`Magnitude` 四种标量场与 `Signed`/`Absolute` 两种取值模式；`Custom` 自定义点标量场自动走既有 CPU 路径。
- **OpenGL 4.3 Compute Shader 归约器**：[`src/visualization/render/GpuScalarReducer.h`](../../src/visualization/render/GpuScalarReducer.h)、[`src/visualization/render/GpuScalarReducer.cpp`](../../src/visualization/render/GpuScalarReducer.cpp)
  - 内嵌 `#version 430 core` Compute Shader，每工作组 256 线程，通过共享内存并行归约全网格顶点的 `min`/`max`；
  - 4 个静态 SSBO（`weights`、`spans`、`constOffsets`、`origZ`）仅在模型变更时上传，每帧仅更新 `uDofs[64]`、`uMode`、`uField`、`uValueMode`，支持 `Displacement` 与 `SurfacePositions` 两种模式；
  - 当处于 `Gl33Shader` 级别或 Compute Shader 编译/GL 调用出错时，自动无缝回退到基于 `CompiledDeformationModel` 的轻量 CPU 归约，不影响渲染。
- **着色控制器接入**：[`src/visualization/render/ScalarColorMapper.h`](../../src/visualization/render/ScalarColorMapper.h)、[`src/visualization/render/ScalarColorMapper.cpp`](../../src/visualization/render/ScalarColorMapper.cpp)
  - `Normalized` 与 `Physical + Automatic` 模式调用归约获取真实 `[dataMin, dataMax]`；`Physical + Manual` 直接使用用户区间，跳过 Compute Shader 调度。

### 3.4 M4：GPU 交互闭环、包围盒防裁剪与配置策略

- **硬件拾取与双精度反算**：[`src/visualization/interaction/PointPicker.cpp`](../../src/visualization/interaction/PointPicker.cpp)、[`src/visualization/marker/KeyPointManager.cpp`](../../src/visualization/marker/KeyPointManager.cpp)
  - GPU 延迟模式下启用 `vtkHardwareSelector`（`FIELD_ASSOCIATION_CELLS`）直接从硬件变形后的渲染缓冲读取命中三角面；使用 `vtkSmartPointer<vtkProp>` RAII 守卫在拾取期间临时隐藏辅助 Actor，避免误选及生命周期悬垂；
  - 对命中三角形的 3 个顶点调用 `CompiledDeformationModel::evaluatePointMm()` 进行 `double` 精确反算，并投影至屏幕空间选取最近顶点，兼顾 50× 大倍率形变命中率与 `<= 1e-11 mm` 数值精度；
  - 非 GPU 模式或硬件拾取不可用时保留原 `vtkPointPicker` 回退路径。
- **动态包围盒与防裁剪**：[`DeformationPolyDataMapper.cpp`](../../src/visualization/render/DeformationPolyDataMapper.cpp)、[`DeformationRenderer.cpp`](../../src/visualization/render/DeformationRenderer.cpp)、[`VisualizationControl.cpp`](../../src/visualization/VisualizationControl.cpp)
  - 基于 `estimateMaxDisplacementBoundMm() * max(1, |scale|)` 扩展 `GetBounds()`，并在 GPU 帧更新和倍率调整后调用 `ResetCameraClippingRange()`，防止大倍率形变被近/远裁剪面切空。
- **运行时配置与桌面 GL 上下文协商**：
  - [`src/config/interfaces/CoreParameters.h`](../../src/config/interfaces/CoreParameters.h)、[`src/config/codec/ParameterCodec.cpp`](../../src/config/codec/ParameterCodec.cpp)、[`src/config/codec/ParameterValidation.cpp`](../../src/config/codec/ParameterValidation.cpp)、[`src/config/core-defaults.ini`](../../src/config/core-defaults.ini)
  - [`ui/FOSD-Classic-QWidgets/model/WorkbenchModel.cpp`](../../ui/FOSD-Classic-QWidgets/model/WorkbenchModel.cpp)、[`ui/FOSD-Classic-QWidgets/application/ClassicWorkbench.cpp`](../../ui/FOSD-Classic-QWidgets/application/ClassicWorkbench.cpp)
  - `ClassicWorkbench` 在挂载 `QVTKOpenGLNativeWidget` 前按 `4.3 Core -> 3.3 Core -> VTK 默认 3.2` 自动协商最高可用 OpenGL 上下文，解决 AMD/Mesa 驱动因 VTK 默认请求 3.2 Core 而被锁死在 3.2 导致 GPU 加速降级的问题。

---

## 4. 配置项、环境变量与分级降级

### 4.1 INI 运行时配置（`[visualization.runtime]`）

| 键名 | 默认值 | 允许值 | 说明 |
| --- | --- | --- | --- |
| `accelerationMode` | `auto` | `auto` / `gpu` / `cpu` | `auto`：满足硬件能力且顶点数 $\ge$ 阈值时自动启用 GPU；`gpu`：满足硬件能力即强制启用；`cpu`：强制走 CPU 路径 |
| `gpuMinVertexThreshold` | `5000` | $\ge 0$ 整数 | `auto` 模式下启用 GPU 加速的最小模型顶点数阈值 |

### 4.2 诊断与回归环境变量

| 环境变量 | 作用 |
| --- | --- |
| `FOSD_FORCE_GPU_TIER=cpu\|gl33\|gl43` | 强制模拟对应硬件分级，用于验证 CPU 回退与 GL 3.3 路径 |
| `FOSD_FORCE_SHADER_FAIL=1` | 强制模拟 Shader 故障，验证自动降级至 CPU 渲染 |

### 4.3 三级能力降级矩阵

| 分级 | 触发条件 | 顶点变形 | 标量云图 | 自动色阶归约 | 拾取 |
| --- | --- | --- | --- | --- | --- |
| `Gl43Compute` | OpenGL $\ge 4.3$ 非软件渲染 | GPU TBO + Vertex Shader | GPU LUT Fragment Shader | OpenGL 4.3 Compute Shader | `vtkHardwareSelector` + 单点 double 反算 |
| `Gl33Shader` | $3.3 \le$ OpenGL $< 4.3$ 且满足上限 | GPU TBO + Vertex Shader | GPU LUT Fragment Shader | 轻量 CPU 归约 | `vtkHardwareSelector` + 单点 double 反算 |
| `CpuFallback` | OpenGL $< 3.3$ / 软件光栅 / 强制 CPU / 故障 | CPU 扁平并行 `evaluateAllMm` | CPU `vtkDoubleArray` | CPU 遍历 | `vtkPointPicker` |

---

## 5. 独立盲审发现与修复摘要

在 M1–M4 分段提交后，对 `FOSD_Modern..HEAD` 全量代码进行了独立盲审和真机测试，共定位并修复 9 项关键缺陷（提交 `9efa392`）：

1. **VTK `AUTO_SHIFT_SCALE` 导致大坐标网格 GPU 位移放大数百倍（P0）**：对 `0..1400 mm` 网格，VTK 默认将 VBO `vertexMC` 归一化至 `[-1, 1]`，导致直接加毫米位移产生严重几何错位（未着色 PSNR 仅 9.18 dB）。在 `DeformationPolyDataMapper` 构造中调用 `SetVBOShiftScaleMethod(DISABLE_SHIFT_SCALE)` 后，未着色 PSNR 升至 **80.57 dB**，三种 LUT 模式均达 **52.76–58.40 dB**。
2. **VTK 9.7.3 Shader 注入钩子失效（P0）**：原 `ReplaceShaderValues` 事后查找锚点容易失效；改为规范重写 `ReplaceShaderPositionVC`、`ReplaceShaderNormal`、`ReplaceShaderColor`，修正光照叠加与 LUT 纹素中心坐标，并移除每帧不必要的 `this->Modified()`。
3. **Compute Shader 首次调用即被销毁（P0）**：`GpuScalarReducer::ensureStaticBuffers` 错误调用 `ReleaseGraphicsResources(nullptr)` 清除了刚编译好的 `m_program`；拆分为 `releaseBuffers()` 仅释放 SSBO，并补齐 `SurfacePositions` 模式、`glGetError()` 回退与上下文安全析构。
4. **`Normalized` 标量模式范围传递错误与 `Manual` 冗余调度（P0）**：`Normalized` 模式原先向 Shader 传 `(0, 1)` 导致自动范围失效，已改为传递归约得到的真实 `(dataMin, dataMax)`；`Physical + Manual` 模式跳过 Compute Shader 调度。
5. **硬件拾取缺失与 RAII 悬垂崩溃（P0）**：补全 `PointPicker` 的 `vtkHardwareSelector` 细胞拾取 + 3 顶点屏幕空间最近点 double 反算；使用 `vtkSmartPointer<vtkProp>` 并在 `selectPoint()` 之前结束守卫作用域，修复 50× 拾取时旧选中标记析构引发的 `0xc0000005` 崩溃。
6. **大倍率包围盒膨胀不足（P1）**：原先直接用 `max(|dof|)` 作毫米上界，对 FBG 弧度/米制自由度偏小约 700 倍；改为编译期预计算 `maxRowWeightL1`/`maxConstOffset` 并由 `estimateMaxDisplacementBoundMm()` 计算保守毫米上界，同步调用 `ResetCameraClippingRange()`。
7. **`QVTKOpenGLNativeWidget` 启动阶段未初始化上下文导致 `glGetString` 空指针崩溃（P0）**：`vtkGenericOpenGLRenderWindow` 在窗口显示前无 GL 上下文且 GLAD 函数指针为空；在 `GpuCapabilityProbe` 中先校验 `GetReadyForRendering()`、`IsCurrent()` 及 GLAD 函数指针，并在首次有效帧按需重探。
8. **桌面应用在 AMD 驱动下被 `QVTKOpenGLNativeWidget::defaultFormat()` 锁死在 OpenGL 3.2（P0）**：VTK 默认请求 3.2 Core，导致 Radeon RX 550X 在桌面工作台被降级为 `CpuFallback`；在 `ClassicWorkbench` 中按 `4.3 Core -> 3.3 Core -> 3.2` 自动探测协商后，真实桌面视口稳定获得 `GL 4.3 (tier=2 Gl43Compute)`。
9. **配置覆盖副作用与测试覆盖加固（P1）**：修复 `setAccelerationMode()` 误覆盖 `refreshIntervalMs` 的问题，并将 `test_gpu_deformation`、`test_gpu_scalar_color`、`test_gpu_interaction` 升级为涵盖真实 GPU 像素差异、3 种 LUT PSNR、7 组 Compute 归约误差和 1×/10×/50× 硬件拾取的强断言套件。

---

## 6. 实测验证结果

### 测试环境

- **操作系统与工具链**：Windows 11 x64，MSVC 2022 / Visual Studio 18 2026，Qt 6.11.2，VTK 9.7.3，Release 配置
- **实测 GPU**：`ATI Technologies Inc. · Radeon RX 550X`（离屏 `OpenGL 4.6`，桌面 `QVTKOpenGLNativeWidget` `OpenGL 4.3 Core`，探测级别 `tier=2 Gl43Compute`）

### 6.1 全 7 算法精度与性能（`test_deformation_weights`）

| 算法 | CPU `double` 最大误差（mm） | GPU `float32` 模拟最大误差（mm） | 断言要求 |
| --- | --- | --- | --- |
| `HYYIFE` | `1.39e-17` | `1.11e-09` | 通过 |
| `Wing3FbgIFE` | `0` | `1.87e-08` | 通过 |
| `YzxFiveIFE` | `1.11e-16` | `5.91e-08` | 通过 |
| `ImuBSplineIFE` | `0` | `0` | 通过 |
| `ImuBSplineSurface` | `0` | `3.58e-08` | 通过 |
| `ImuLagrange1m` | `1.14e-13` | `2.93e-05` | 通过 |
| `ImuQ81m` | `1.14e-13` | `2.93e-05` | 通过 |

- 基准耗时（HYY 合成网格）：10,000 点编译 `3 ms` / 扁平并行 `< 1 ms`；100,000 点编译 `24 ms` / 扁平并行 `5 ms`。

### 6.2 GPU 变形渲染与三模式 LUT 着色一致性（`test_gpu_deformation` / `test_gpu_scalar_color`）

| 验证项 | 实测指标 | 结果 |
| --- | --- | --- |
| 基础 GPU vs CPU 变形渲染（`test_gpu_deformation`） | `PSNR = 99 dB`，`maxPixelDiff = 0`，相对未变形像素变化 `7764` | 通过 |
| 未着色 20×10 HYY GPU vs CPU 变形 | `PSNR = 80.57 dB`，`maxPixelDiff = 1`，GPU/CPU 相对未变形变化均为 `2787` | 通过 |
| LUT 模式 `Normalized`（自动归约） | `PSNR = 58.40 dB`，`maxPixelDiff = 4`，`usedCompute = true` | 通过 |
| LUT 模式 `Physical + Automatic` | `PSNR = 58.40 dB`，`maxPixelDiff = 4`，`usedCompute = true` | 通过 |
| LUT 模式 `Physical + Manual` | `PSNR = 52.76 dB`，`maxPixelDiff = 4`，`usedCompute = false`（跳过归约） | 通过 |
| `ScalarColorMapper::clear()` 清除后 vs 未着色 | `PSNR = 99 dB`，`maxPixelDiff = 0` | 通过 |
| 10,000 点 Compute Shader 归约（7 组场/符号组合） | `errLo = 0 mm`，`errHi = 0 ~ 7.51e-07 mm` | 通过 |
| 强制 `FOSD_FORCE_GPU_TIER=cpu` / `gl33` 与 `FOSD_FORCE_SHADER_FAIL=1` | 均自动降级且结果与 CPU 参考一致 | 通过 |

### 6.3 交互拾取、桌面上下文与全套回归

- **硬件拾取与 50× 防裁剪（`test_gpu_interaction`）**：
  - `scale = 1×`：命中 `id=130 @ (169, 74)`，`litPixels = 2560`，误差 `<= 1e-11 mm`；
  - `scale = 10×`：命中 `id=130 @ (169, 96)`，`litPixels = 2594`，误差 `<= 1e-11 mm`；
  - `scale = 50×`：命中 `id=90 @ (169, 195)`，`litPixels = 732`（无裁剪），误差 `<= 1e-11 mm`；
  - 非关键点拒绝、`[visualization.runtime]` 持久化回环与 `auto`/`gpu`/`cpu` 阈值门控全部通过。
- **全量构建与 CTest 回归**：
  - `cmake --build --preset fosd-widgets-full-release` 全目标（含 `FOSD-Classic-QWidgets.exe` 部署）编译通过；
  - 27 项非私有数据/非显示器方向依赖测试 **27/27（100%）通过**（`test_gpu_deformation`、`test_gpu_scalar_color`、`test_gpu_interaction`、`test_deformation_weights`、`test_visualization`、`test_keypoint_interaction`、`test_scene_environment`、`test_workbench_model`、`test_workbench_markers`、`test_end_to_end` 等全部通过）；
  - `test_workbench_main` 26/27 通过（唯一失败项 `startupAspectAndVtkSpace` 为多屏竖屏几何断言，与本次改动无关），实测真实 `QVTKOpenGLNativeWidget` 探测为 `tier=2 GL=4.3 Radeon RX 550X`；
  - `test_imu_membrane` 因独立工作树未含 `.gitignore` 排除的本地私有 STL 未纳入该轮；
  - `git diff --check` 与 `py tools/check-public-data.py` 均通过。
