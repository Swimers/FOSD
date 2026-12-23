# 参考文件与项目

| 资料 | 内容 |
| --- | --- |
| [FBG 数据包与 Qt 解析参考](CommunicationProtocol/) | [基于旧源码的 FBG 数据包说明](CommunicationProtocol/FBG逆向解包.md)、[Qt 解析代码](CommunicationProtocol/QT解析代码.txt)、[收包示例](CommunicationProtocol/QT解析格式.txt) 和 [原始 C++ 解析示例](CommunicationProtocol/analyzepackets.cpp)。 |
| [IMU Modbus 通信速查](CommunicationProtocol/Modbus协议/README.md) | 八路四元数轮询、设备配置、报文校验与代码入口。附 [协议手册](CommunicationProtocol/Modbus协议/Modbus协议.pdf) 和 [Windows C++ SDK 示例项目](CommunicationProtocol/Modbus协议/C++/README.md)。 |
| [IMU MATLAB 资料](IMU/) | 重构脚本、输入 CSV、MAT 输出和对比图。完整参考流程参见 [2015/2022 MATLAB 项目说明](IMU/2015_2022_IMU_MATLAB/README_中文使用说明.md)。 |

MATLAB 和 C++ 示例保留原有目录结构，方便按各项目自身说明查看和运行。当前上位机的协议与算法接入见 [协议解析](../architecture/protocol-integration.md) 和 [解算模块](../architecture/calculation-integration.md)。
