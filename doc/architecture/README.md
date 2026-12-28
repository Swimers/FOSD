# 软件架构

Classic 工作台使用 View、Presenter 和 WorkbenchModel 分层组织交互与业务调用。通信与协议模块发布波长和 IMU 数据快照，解算、存储及 VTK 可视化按各自接口接入。

| 主题 | 文档 |
| --- | --- |
| Classic 工作台 | [三层 MVP 架构](classic-mvp-ui-backend-connection.md)、[开发学习指南](classic-mvp-learning-guide.md)、[业务闭环与线程](formal-workbench-integration.md)、[界面源码目录](../../ui/FOSD-Classic-QWidgets/README.md) |
| 通信与解算 | [协议解析与共享数据](protocol-integration.md)、[解算与模型接入](calculation-integration.md)、[数据存储](storage-integration.md) |
| 三维可视化 | [渲染与标量映射](visualization-integration.md)、[GPU 变形与着色加速](gpu-deformation-acceleration.md)、[关键点与拾取](keypoint-picking-integration.md)、[场景与相机](scene-environment-integration.md)、[早期架构设计稿](writing-block.md) |
| 配置与数据边界 | [核心参数与运行时 INI](core-parameters.md)、[INI 读写接口](config-integration.md)、[公开源码与私有数据边界](private-data-boundary.md) |
| 构建与独立助手 | [CMake 目标与依赖](build-structure.md)、[QML 通信助手](communication-assistant-QML.md)、[QWidgets 通信助手](communication-assistant-widgets.md) |

构建结构文档保留早期目标名称及源码位置。当前构建命令和可用预设见 [独立构建预设](../user-guides/build-presets.md)。历史迁移过程见 [Agent 输出](../agent-output/README.md)。


## fosd_logging

The fosd_logging module owns application log categories, bounded asynchronous dispatch, rotating file sinks, Windows crash dumps, and sanitized diagnostic bundle generation. It depends on Qt Core and keeps private model and measurement data outside exported bundles.
