# 三通道悬臂机翼 FBG 数据发送模拟器 (`Wing3FbgSimulator`)

用于测试 `Wing3FbgIFE`（`FBG.Wing3`）算法及主程序从通信接收 → 拆帧解析 → 波长标定 → 悬臂机翼变形重构 → 三维显示的完整链路。

## 对应物理模型参数

与 `src/calculation/fbg/Wing3FbgIFE.h` 默认配置严格一致：

* 展向范围：`x ∈ [0, 1600] mm`（`L = 1.6 m`），固定端在原点 `x = 0 mm`
* 3 个 FBG 位置：机翼五等分后的中间三段中心 `480 mm / 800 mm / 1120 mm`（通道 `CH1`，传感器 `1 / 2 / 3`）
* 安装位置：下表面距中性面 `z_f = -32 mm`
* 无载参考波长：`1550.0 / 1555.0 / 1560.0 nm`（默认 `calibrationFactor = 0.00075`，`A = 1`，`B = 0`）

## 一、一键全链路自检（无需打开主程序）

```powershell
.\Wing3FbgSimulator.exe --self-test
```

自检使用独立回环端口与临时配置，完整走通生产代码链路：
`UDP/TCP Socket → PacketDecoder → ProtocolControl (MP / JCS) → StrainCalibration → CalculationControl (Wing3FbgIFE) → CalculationRepository`

验证内容包括：
1. `UDP + MP`：零载基线（零位移）、`50 mm` 翼尖集中载荷（翼中 `15.625 mm`、翼尖 `50.0 mm`、上下蒙皮轴向位移 `±1.500 mm`）、连续 10 帧正弦动态扫频；
2. `UDP + JCS`：`40 mm` 均布气动升力（误差 `< 4%`）；
3. 异常注入：发送 4 传感器错配帧，验证拒绝并保留上次有效重构快照；
4. `TCP + MP`：真实 TCP 服务端/客户端回环重构验证。

## 二、与主程序 (`FOSD-Classic-QWidgets`) 联调

### 1. 主程序准备
1. 在 **解调仪采集页** 配置通信（推荐 UDP）：本地地址 `127.0.0.1`、本地端口 `9000`（目标地址 `127.0.0.1`、目标端口 `9001`），点击 **打开**。
2. 在 **三维变形场页**：
   * 导入机翼 STL 模型（X 范围 `0..1600 mm`）；
   * 将 **解算方法** 切换为 **`FBG · 三通道机翼 IFE`**。

### 2. 发送无载基线用于一键置零
```powershell
.\Wing3FbgSimulator.exe --port 9000 --mode zero --interval 20
```
待解调仪采集页收到 `1550 / 1555 / 1560 nm` 三路波长后，点击 **置零**（通道映射为空时会自动按前 3 路建立默认映射，同时确保 `A = 1.0, B = 0.0, calibrationFactor = 0.00075`）。

### 3. 发送动态/静态载荷观察三维变形
* **正弦连续上下弯曲**（翼尖 `±50 mm`，`0.5 Hz`，50 Hz 帧率）：
  ```powershell
  .\Wing3FbgSimulator.exe --port 9000 --mode sine --tip-mm 50 --freq 0.5 --interval 20
  ```
* **先保持 3 秒零载便于置零，再自动开始正弦弯曲**：
  ```powershell
  .\Wing3FbgSimulator.exe --port 9000 --mode sine --tip-mm 50 --hold-zero 150 --interval 20
  ```
* **静态翼尖集中载荷（`50 mm`）**：
  ```powershell
  .\Wing3FbgSimulator.exe --port 9000 --mode tip --tip-mm 50 --interval 20
  ```
* **静态均布气动升力（`40 mm`，使用 JCS 协议）**：
  ```powershell
  .\Wing3FbgSimulator.exe --port 9000 --protocol jcs --mode uniform --tip-mm 40 --interval 20
  ```
* **通过 TCP 发送**（主程序 TCP 设为服务端监听 `9000`）：
  ```powershell
  .\Wing3FbgSimulator.exe --transport tcp --port 9000 --mode sine --tip-mm 50 --interval 20
  ```

## 三、命令行参数一览

| 参数 | 默认值 | 说明 |
| :--- | :--- | :--- |
| `--self-test` | 关闭 | 运行全链路自动验证 |
| `--transport` | `udp` | 传输方式：`udp` 或 `tcp` |
| `--protocol` | `mp` | 协议格式：`mp` (`5AA5`) 或 `jcs` (`FAFBFAFB`) |
| `--host` | `127.0.0.1` | 目标 IPv4 地址 |
| `--port` | `9000` | 目标端口 |
| `--mode` | `sine` | 载荷模式：`zero` / `tip` / `uniform` / `sine` |
| `--tip-mm` | `50.0` | 目标翼尖垂向挠度（mm） |
| `--freq` | `0.5` | 正弦频率（Hz，`sine` 模式有效） |
| `--cal-factor` | `0.00075` | 应变标定系数（需与主程序一致） |
| `--noise-ue` | `0.0` | 可选微应变扰动幅值（με） |
| `--hold-zero` | `0` | 启动后先发送 N 帧零载基线再加载 |
| `--count` | `0` | 总发送帧数，`0` 表示持续发送直到 `Ctrl+C` |
| `--interval` | `20` | 发送周期（ms） |
| `--sequence` | `1` | MP 协议起始帧序号 |
