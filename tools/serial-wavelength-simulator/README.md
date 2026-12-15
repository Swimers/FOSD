# 串口波长模拟器

`SerialWavelengthSimulator` 按下位机 `printf("CH%d_S%d=%f\n", n, i, wavelength)` 的格式向真实或虚拟串口发送波长文本。每个传感器一行，通道和传感器编号从 0 开始，波长保留 6 位小数；数据周期默认包含 `CH0_S0` 至 `CH0_S4`，与串口解码器的连续传感器序列要求一致。

默认的 5 路波长以图片中的测量值为初始值，并按传感器分别缓慢变化。它是用于界面和解算联调的合成数据，不代表设备精确测量结果。

## 使用

主程序与发送端不能同时独占打开同一个串口。请先用虚拟串口对（例如 com0com）创建成对端口：模拟器打开一端，FOSD 上位机选择另一端。也可以用两只 USB 转串口模块交叉连接 TX/RX 并共地。

```powershell
.\SerialWavelengthSimulator.exe --list-ports
.\SerialWavelengthSimulator.exe --port COM10 --baud 115200 --count 100 --interval 100
```

在 FOSD 上位机串口设置里选择配对的接收端，波特率设为 `115200`、数据位 `8`、校验位无、停止位 `1`，打开串口后即可观察波长数据。省略 `--count` 或设为 `0` 时持续发送，按 Ctrl+C 停止。默认值为 1 通道、每通道 5 个传感器、周期 100 ms。

也可以双击 `run-com121.cmd`，它会用 `COM121` 按上述默认参数持续发送。

`--channels` 和 `--sensors` 可调整数据规模（范围均为 1..255）；通道和传感器索引以 0 开始。模拟器保持 `CHn_Si` 的顺序连续发送，不添加图片终端显示用的行号或 `p2=` 等字段。

## 自检

```powershell
.\SerialWavelengthSimulator.exe --self-test
```

自检不需要串口硬件，会将模拟数据送入生产 `SerialPacketDecoder` 和 `SerialWavelengthParser`，检查解码帧数、每帧记录数、通道/传感器编号映射及波长随周期变化。

工程构建会生成 `SerialWavelengthSimulator` 目标；启用 `FOSD_BUILD_TESTS` 后，CTest 也会注册 `test_serial_wavelength_simulator`。
