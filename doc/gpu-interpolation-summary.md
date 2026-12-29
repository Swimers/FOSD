# FOSD GPU 变形插值运算与渲染加速总结

本文档基于当前 `FOSD_Modern` 主线代码（含 M1–M4 分段实现、盲审加固 `9efa392`、合并 `3deccf4`、卡顿修复 `dc06b95` 及后续 V2/V3 场景增强）总结 FOSD 中利用 GPU 进行变形插值运算的功能、实现方法、运算过程与数据链路变化。完整架构设计、盲审缺陷与历史验收明细另见 [`doc/architecture/gpu-deformation-acceleration.md`](architecture/gpu-deformation-acceleration.md)。

---

## 1. 核心思路与数学前提

FOSD 当前支持的全部 **7 种变形重构算法**，对静态网格的每个顶点 $p_i=(x_i,y_i,z_i)$ 均满足**统一的仿射线性结构**：

$$\mathbf{u}_i(\mathbf{d}) = \mathbf{c}_i + \sum_{k=\text{offset}_i}^{\text{offset}_i+\text{count}_i-1} \mathbf{w}_k \cdot d_{\text{idx}_k}$$

- $\mathbf{d}\in\mathbb{R}^M$：每帧由解算层产出的少量自由度向量（当前算法 $M\in[12,46]$，Shader uniform 上限 `64`）；
- $\mathbf{c}_i\in\mathbb{R}^3$：仅与静态顶点和算法参数相关的常数偏置（单位 mm）；
- $(\text{idx}_k,\mathbf{w}_k)$：稀疏 CSR 权重表（实测平均每顶点约 8–14 项、最大 23 项）。

因此插值运算被拆分为两个时间尺度：

1. **低频预编译（模型加载/算法切换时执行一次）**：在 CPU 导出静态权重表并打包上传 GPU；
2. **高频逐帧插值（实时采集/回放/交互每帧执行）**：CPU 只求解 `M <= 64` 个自由度，逐顶点插值直接融合进 OpenGL 渲染管线（**方案 A：VTK OpenGL2 Shader 融合**），零新增第三方 SDK，兼容 NVIDIA / AMD / Intel 显卡及 Windows / Linux。

### 已接入统一权重编译的 7 种算法

| 类别 | 算法类 | 几何模式（`GeometrySource`） |
| --- | --- | --- |
| FBG 梁/翼面 | `HYYIFE`、`Wing3FbgIFE`、`YzxFiveIFE` | `Displacement`（原始坐标 + 缩放 × 位移） |
| IMU 相对位移 | `ImuBSplineIFE`、`ImuMembraneIFE`（`ImuLagrange1m`、`ImuQ81m`） | `Displacement` |
| IMU 直接曲面 | `ImuBSplineSurface` | `SurfacePositions`（直接替换 `z` 坐标） |

---

## 2. 已实现的 GPU 加速功能与模块

| 模块 | 关键文件 | 核心职责 |
| --- | --- | --- |
| 权重模型与扁平求值 | [`src/core/models/DeformationWeights.h`](../src/core/models/DeformationWeights.h)、[`DeformationWeights.cpp`](../src/core/models/DeformationWeights.cpp) | 定义 `CompiledDeformationModel`、`VertexWeightSpan`、`WeightEntry`、`GpuWeightEntry`；提供单点 `double` 精确求值（`evaluatePointMm`/`evaluatePointByIdMm`）、多线程扁平并行求值（`evaluateAllMm`，≥16,384 点启用，最多 8 线程）、GPU `float32` 打包（`packGpuWeights`）与包围盒位移上界估计（`estimateMaxDisplacementBoundMm`） |
| 权重编译器 | [`src/calculation/WeightCompiler.h`](../src/calculation/WeightCompiler.h) | `compileWeights` / `compileBeamWeights` 统一导出 CSR 权重表，剔除零权重，校验有限值并预计算 `maxRowWeightL1` / `maxConstOffset`（任一点越界或异常则整表放弃） |
| 解算控制与延迟发布 | [`src/calculation/CalculationControl.h`](../src/calculation/CalculationControl.h)、[`CalculationControl.cpp`](../src/calculation/CalculationControl.cpp) | 在模型/算法/YZX 参数变更时 `refreshCompiledWeights()`；由 `setGpuDeformationEnabled()` 控制发布 `gpuDeferredPoints=true` 延迟帧，跳过全点插值循环与 `QMap` 构造 |
| OpenGL 能力探测 | [`src/visualization/render/GpuCapabilityProbe.h`](../src/visualization/render/GpuCapabilityProbe.h)、[`GpuCapabilityProbe.cpp`](../src/visualization/render/GpuCapabilityProbe.cpp) | 探测 OpenGL 版本、`GL_VENDOR`/`GL_RENDERER`、`GL_MAX_TEXTURE_BUFFER_SIZE` 等；拦截软件光栅器；输出 `Gl43Compute` / `Gl33Shader` / `CpuFallback` 三级能力；在 [`ClassicWorkbench.cpp`](../ui/FOSD-Classic-QWidgets/application/ClassicWorkbench.cpp) 中主动协商 `4.3 Core -> 3.3 Core -> 3.2` 上下文 |
| GPU 变形与着色 Mapper | [`src/visualization/render/DeformationPolyDataMapper.h`](../src/visualization/render/DeformationPolyDataMapper.h)、[`DeformationPolyDataMapper.cpp`](../src/visualization/render/DeformationPolyDataMapper.cpp) | 继承 `vtkOpenGLPolyDataMapper`，禁用 `AUTO_SHIFT_SCALE`；管理 TBO 权重缓冲与 LUT 纹理；重写 VTK 9.7.3 的 `ReplaceShaderPositionVC`/`ReplaceShaderNormal`/`ReplaceShaderColor`；支持动态包围盒膨胀防裁剪与故障自动回退 |
| Compute Shader 归约器 | [`src/visualization/render/GpuScalarReducer.h`](../src/visualization/render/GpuScalarReducer.h)、[`GpuScalarReducer.cpp`](../src/visualization/render/GpuScalarReducer.cpp) | `#version 430 core` Compute Shader + 4 个静态 SSBO + 256 线程组共享内存并行归约 `min`/`max`；兼容 `vtkGenericOpenGLRenderWindow` 桌面上下文；低版本或异常自动回退 `evaluateAllMm()` |
| 标量 LUT 着色 | [`src/visualization/render/ScalarColorMapper.h`](../src/visualization/render/ScalarColorMapper.h)、[`ScalarColorMapper.cpp`](../src/visualization/render/ScalarColorMapper.cpp) | `Normalized` 与 `Physical+Automatic` 模式调用归约，`Physical+Manual` 跳过归约；按 Mapper/色调/区间缓存 LUT 状态，避免每帧重传纹理 |
| 硬件拾取与关键点 | [`src/visualization/interaction/PointPicker.cpp`](../src/visualization/interaction/PointPicker.cpp)、[`src/visualization/marker/KeyPointManager.cpp`](../src/visualization/marker/KeyPointManager.cpp) | GPU 模式下用 `vtkHardwareSelector`（细胞级拾取，配合 `PassGuard` 旁路后处理与 `PickableGuard` 隔离辅助 Actor）命中变形后三角面，再对 3 个顶点做 `double` 精确单点反算；关键点与显示点同样按需单点反算 |
| 策略门控与 UI 优化 | [`src/visualization/VisualizationControl.cpp`](../src/visualization/VisualizationControl.cpp)、[`ModelPanelPresenter.cpp`](../ui/FOSD-Classic-QWidgets/features/visualization/presenters/ModelPanelPresenter.cpp)、[`FormBinding.cpp`](../ui/FOSD-Classic-QWidgets/common/FormBinding.cpp)、[`ResultMetricText.h`](../ui/FOSD-Classic-QWidgets/common/ResultMetricText.h) | `[visualization.runtime]` 控制 `auto/gpu/cpu` 与顶点数阈值（默认 `5000`）；修复关键点下拉框每帧 4× 全量重建导致的 GUI 阻塞；补齐 GPU 延迟模式下最大变形/高度范围指标计算 |

---

## 3. 调用 GPU 时的插值运算完整过程

### 阶段 A：初始化与静态数据上传（一次性，不随每帧重复）

1. **能力探测与策略门控**：
   - `ClassicWorkbench` 在创建 `QVTKOpenGLNativeWidget` 前通过 `preferredVtkSurfaceFormat()` 协商最高 Core Profile（避免 AMD 驱动被 VTK 默认请求封顶在 OpenGL 3.2）。
   - `GpuCapabilityProbe::probe()` 检查 `GetReadyForRendering()`、`IsCurrent()`、GLAD 函数指针及软件渲染黑名单，确定加速分级：
     - OpenGL ≥ 4.3：`Gl43Compute`
     - OpenGL ≥ 3.3 且资源达标：`Gl33Shader`
     - 其余 / `FOSD_FORCE_GPU_TIER=cpu` / `FOSD_FORCE_SHADER_FAIL=1`：`CpuFallback`
   - `VisualizationControl::updateAccelerationPolicy()` 结合 `accelerationMode`（`auto`/`gpu`/`cpu`）与顶点数阈值 `gpuMinVertexThreshold`（默认 `5000`），通过 `gpuDeformationActiveChanged` 信号同步给 `CalculationControl`。
2. **权重预编译**：
   - `CalculationWorker::refreshCompiledWeights()` 调用当前算法的 `compileModelWeights()`，生成只读不可变的 `CompiledDeformationModelPtr`，同时保留 `double` 原始权重（用于 CPU 回退与拾取反算）。
3. **显存静态资源绑定**：
   - `DeformationPolyDataMapper::AttachPointAttributes()` 向静态网格挂载两个逐顶点属性：
     - `aFosdSpan`（`FOSD_Span`）：`(offset低16位, offset高16位, count)`；
     - `aFosdConstOffset`（`FOSD_ConstOffset`）：`(cx, cy, cz)`。
   - `RenderPieceStart()` 将 `packGpuWeights()` 的 `float4(dofIndex, wx, wy, wz)` 数组上传为 **`GL_RGBA32F` 纹理缓冲对象（TBO，`uFosdWeightTbo`）**；禁用 VTK `AUTO_SHIFT_SCALE`，确保 `vertexMC.xyz` 保持精确物理毫米坐标。
   - 若启用自动色阶归约且处于 `Gl43Compute`，`GpuScalarReducer` 将 `spans`、`weights`、`offsets`（含原始 `origZ`）上传为 3 个静态 `GL_STATIC_DRAW` SSBO。

### 阶段 B：每帧实时插值与渲染

1. **CPU 仅解算自由度**：
   - `CalculationWorker::publishResult()` / `publishSurfaceResult()` 计算 `M` 个 `nodeDofs` 并检查有限性；
   - 因 `m_gpuDeformationEnabled == true`，设置 `result.gpuDeferredPoints = true`，**跳过全点插值循环和 `displacementMap`/`deformedModel` 两个 `QMap` 构造**，直接发布 `(compiledModel, nodeDofs, geometrySource)`。
2. **（可选）GPU Compute Shader 自动色阶归约**：
   - 若开启标量云图且为 `Normalized` 或 `Physical + Automatic` 模式，`GpuScalarReducer::reduce()` 派发 `#version 430 core` Compute Shader（每组 256 线程）；
   - 各线程读取 SSBO 权重与 `uDofs[64]` 计算本顶点标量（`X`/`Y`/`Z`/`Magnitude` + `Signed`/`Absolute`，兼容 `Displacement` 与 `SurfacePositions`）；
   - 在共享内存 `sMin`/`sMax` 中并行树形归约，每组写出 `(groupMin, groupMax)` 到 `partial` SSBO，CPU 仅回读极小的 `ceil(N/256) * 2` 个 `float` 求全局 `[min, max]`。
   - `Physical + Manual` 模式直接跳过归约。
3. **动态包围盒防裁剪**：
   - `DeformationRenderer::applyResult()` 用 `estimateMaxDisplacementBoundMm() * max(1, |scale|)` 更新 `m_boundsPadding`，`GetBounds()` 动态膨胀包围盒，`VisualizationControl` 在渲染前调用 `ResetCameraClippingRange()`，防止大倍率形变被裁剪。
4. **Uniform 更新**：
   - `SetMapperShaderParameters()` 仅向着色器传入极小的标量/数组 uniform：`uFosdDofs[64]`、`uFosdDofCount`、`uFosdMode`、`uFosdScale`、`uFosdScalarField`、`uFosdValueMode`、`uFosdColorEnabled`、`uFosdScalarMin`/`uFosdScalarMax` 及纹理单元索引。
   - `LUT` 纹理（256×1 `GL_RGBA8`）仅在色调/范围变化时重建上传。
5. **Vertex Shader 并行插值变形**：
   - 在 `ReplaceShaderPositionVC` 注入的逻辑中，每个顶点在 GPU 上并行执行：
     - 用 `aFosdSpan` 定位 TBO 起点与非零项数；
     - 循环 `texelFetch(uFosdWeightTbo, fosdBase + fosdK)` 累加 `uFosdDofs[dof] * weight.xyz` 至 `aFosdConstOffset`；
     - `uFosdMode == 1`（`Displacement`）：`fosdVertexMC = vertexMC + uFosdScale * fosdAcc`；
     - `uFosdMode == 2`（`SurfacePositions`）：`fosdVertexMC = (vertexMC.x, vertexMC.y, fosdAcc.z)`；
     - 同时算出标量值写入 `vFosdScalarVSOutput` 传给片元着色器；
     - 将 VTK 的 `MCVCMatrix * vertexMC` 与 `MCDCMatrix * vertexMC` 替换为 `fosdVertexMC`。
6. **Fragment Shader 法线重算与云图着色**：
   - `ReplaceShaderNormal`：用 `cross(dFdx(vertexVCVSOutput.xyz), dFdy(vertexVCVSOutput.xyz))` 实时重算变形后的表面法线（背面自动翻转），保证大形变光照准确。
   - `ReplaceShaderColor`：当 `uFosdColorEnabled == 1`（且非硬件拾取通道 `ren->GetSelector() == nullptr`）时，按纹素中心 `(0.5 + fosdT * 255.0) / 256.0` 采样 `uFosdLutTex`，并叠加漫反射与环境光强度。

### 阶段 C：按需交互拾取与关键点查询

- 静态 `m_displayMesh` 坐标在 GPU 模式下不再每帧回写，因此交互拾取改为：
  1. `PointPicker::pick()` 启动 `vtkHardwareSelector`（`FIELD_ASSOCIATION_CELLS`），期间通过 `PassGuard` 旁路 SSAO/ACES 等后处理通道、通过 `PickableGuard` 临时关闭辅助 Actor，直接从 GPU 变形后的渲染缓冲读取命中的三角面 ID（着色器在拾取通道自动关闭 LUT 着色避免干扰 ID 编码）；
  2. 仅对该三角形的 **3 个顶点** 调用 `CompiledDeformationModel::evaluatePointByIdMm()` 进行 `double` 精确反算，经模型姿态矩阵与 `WorldToDisplay()` 投影到屏幕空间选取最近可选项。
- `KeyPointManager::position()` 仅对已显示/已选中的少量关键点按需单点反算，精度保持 `<= 1e-11 mm`。

---

## 4. 数据链路相较于之前的对比

### 改造前（CPU 全量串行 + 全量回传）

```text
解算线程（每帧）:
  nodeDofs (M <= 46)
    └─▶ 串行遍历全网格 N 个顶点，逐点虚函数 calculateDisplacement(pos, dofs)
          └─▶ 构造并填充 2 个 QMap (displacementMap, deformedModel)   [O(N) 堆分配]
                 │
                 ▼ 跨线程发布快照
GUI / 渲染线程（每帧）:
  DeformationRenderer: 遍历 QMap 写入新 vtkPoints                     [O(N) CPU 拷贝]
    └─▶ VTK 重新上传整张网格 VBO 到 GPU                                [O(N) PCIe 带宽]
  ScalarColorMapper: 遍历 QMap 写 vtkDoubleArray 并重建 LUT/色彩数组  [O(N) CPU + 上传]
  PointPicker: vtkPointPicker 在 CPU 变形后的网格上求交
  ModelPanelPresenter: dataChanged 触发 4× 全量清空重建 QComboBox      [UI 卡顿主因]
```

### 改造后（GPU 延迟求值 + Shader 融合 + 冗余回退）

```text
[模型/算法变更时执行一次]
  静态模型 + 算法 ─▶ WeightCompiler ─▶ CompiledDeformationModel (只读共享)
                                         ├─ double 权重（CPU 回退 / 单点精确反算）
                                         └─ float4 TBO / SSBO（一次性驻留显存）

[每帧实时链路]
  解算线程:
    nodeDofs (M <= 46) ─▶ gpuDeferredPoints = true（跳过全点循环与 QMap 分配）
                            │
                            ▼ 仅传递 shared_ptr(compiledModel) + M 个 double
  GPU / 渲染线程:
    ├─ GpuScalarReducer（仅自动色阶且 GL 4.3+）:
    │     SSBO + Compute Shader 并行归约 ─▶ 仅回读 ceil(N/256)×2 个 float
    ├─ DeformationPolyDataMapper:
    │     每帧仅传 uFosdDofs[64] ─▶ Vertex Shader 查 TBO 变形 ─▶ Fragment 法线 + LUT
    ├─ PointPicker / KeyPointManager:
    │     vtkHardwareSelector 命中三角面 ─▶ 仅 3 顶点/少数关键点 CPU double 反算
    └─ ModelPanelPresenter / FormBinding:
          关键点集合变更才刷新下拉框，常规刷新零 UI 重建开销
```

### 核心维度变化表

| 维度 | 改造前 | 改造后（GPU 活跃路径） |
| --- | --- | --- |
| 逐帧插值位置 | CPU 串行虚函数循环 | GPU Vertex Shader 全顶点并行 |
| 跨线程/每帧内存分配 | 2 个 `QMap`（$O(N)$ 节点分配） | 仅传递只读指针 + $M \le 64$ 个 `double` |
| 每帧 CPU → GPU 几何传输 | 整张网格 `vtkPoints` 重上传 VBO | 零顶点回传，仅传 `uFosdDofs[64]` |
| 自动色阶 `min/max` 计算 | CPU 遍历全部点并写 `vtkDoubleArray` | GL 4.3+ Compute Shader 归约；`Manual` 跳过归约 |
| 表面法线更新 | 静态法线或 CPU 重算 | Fragment Shader `dFdx`/`dFdy` 实时修正 |
| 拾取精度与方式 | 依赖 CPU 变形网格 | 硬件缓冲捕获三角面 + 3 顶点 `double` 精确反算 |
| 低配/异常冗余 | 无 | `Gl43Compute` → `Gl33Shader` → `CpuFallback`（扁平并行 `evaluateAllMm`） |

---

## 5. 实测验证摘要与当前边界

### 精度与性能（Windows 11 · Release · AMD Radeon RX 550X · Qt 6.11.2 · VTK 9.7.3）

- **全 7 算法精度**：CPU `double` 扁平求值最大误差 `0 ~ 1.14e-13 mm`；GPU `float32` 模拟最大误差 `0 ~ 2.93e-05 mm`。
- **渲染一致性**：基础 GPU vs CPU `PSNR = 99 dB`（最大像素差 `0`）；20×10 HYY 未着色 `PSNR = 80.57 dB`；三种 LUT 模式 `PSNR = 52.76 ~ 58.40 dB`；`clear()` 后 `PSNR = 99 dB`；10,000 点 Compute Shader 归约误差 `0 ~ 7.51e-07 mm`。
- **交互拾取**：`1× / 10× / 50×` 变形倍率均准确命中且无视锥裁剪，单点反算误差 `<= 1e-11 mm`。
- **真实模型帧耗时（1024×768）**：
  - `YZX5.stl`（5,633 点 / 10,464 面，`QVTKOpenGLNativeWidget` `GL 4.3 tier=2`，`computeUsed=1`）：GPU LUT Manual 数据更新+渲染 **`1.22 ms`（`819 FPS`）**，GPU LUT Auto(Compute) **`1.44 ms`（`696 FPS`）**；对比优化前 UI 下拉框重建 **`162.06 ms`/帧**（`dc06b95` 已消除）。
  - `YZX5_7cell.stl`（33,325 点 / 64,301 面，离屏）：GPU **`1.25–1.58 ms`** vs CPU 扁平 `10.67–14.97 ms`。
  - `Model.stl`（238,403 点 / 476,826 面，离屏）：GPU **`2.13–4.15 ms`** vs CPU 扁平 `59.96–110.70 ms`（约 **27–52×**）。
- **回归检查**：主仓库全套 CTest `28/28` 通过（排除已知多屏竖屏断言测试 `test_workbench_main`）。

### 配置与已知边界

- 运行时配置 `[visualization.runtime]`：`accelerationMode`（`auto`/`gpu`/`cpu`，默认 `auto`）、`gpuMinVertexThreshold`（默认 `5000`）。
- 调试环境变量：`FOSD_FORCE_GPU_TIER=cpu|gl33|gl43`、`FOSD_FORCE_SHADER_FAIL=1`。
- 已知边界：
  - 着色器自由度 uniform 数组固定上限为 `64`（当前 7 种算法最高为 `YzxFiveIFE` 的 `46`）；
  - `ScalarField::Custom` 自定义点标量场仍走 CPU 着色路径；
  - `ResultMetricText` 在信息面板接收新 revision 且处于 GPU 延迟模式时，仍会在 CPU 调用一次 `evaluateAllMm()` 计算最大变形/高度范围（可通过 `m_presentedResult` 去重，超大网格下可进一步考虑复用 `GpuScalarReducer` 归约结果）。
