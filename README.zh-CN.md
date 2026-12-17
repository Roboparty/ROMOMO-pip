# ROMOMO-pip

[![PyPI](https://img.shields.io/pypi/v/romomo)](https://pypi.org/project/romomo/)
[![Python](https://img.shields.io/badge/python-3.10%20%7C%203.11%20%7C%203.12-3776AB)](https://pypi.org/project/romomo/)
[![License](https://img.shields.io/badge/license-GPL--3.0--only-blue)](LICENSE)

RoboParty ROMOMO 关节模组 Python SDK。 · [English](README.md)

- **PyPI 包名：**`romomo`
- **Python 导入：**`romomo`
- **产品 / 文档：**https://roboparty.com/products/ROMOMO
- **ROMOMO 主仓库：**https://github.com/Roboparty/ROMOMO
- **SDK 仓库 / 问题反馈：**https://github.com/Roboparty/ROMOMO-pip
- **适配器固件 / 协议代码（RoboParty EtherCANFD）：**https://github.com/Roboparty/EtherCANFD

## 安装

```bash
pip install romomo
```

导入模块：

```python
import romomo
```

支持的 Python 版本：**3.10、3.11、3.12**。

## 支持平台

| 系统 | 架构 | CAN 后端 | 接口名 |
|---|---|---|---|
| Linux | x86_64 | SocketCAN | `can0`、`can1` 等 |
| Windows | x64 | libusb / WinUSB `gs_usb` | `can0`..`can3`、`gsusb<idx>:ch<ch>` |

### 支持的 CAN 适配器 / 后端

| 适配器 / 后端 | Linux | Windows |
|---|---|---|
| SocketCAN 内核驱动适配器（gs_usb、slcan、ZLG usbcanfd 等） | 支持 | — |
| gs_usb / candleLight 兼容适配器（[RoboParty EtherCANFD](https://github.com/Roboparty/EtherCANFD)、CANable 等） | 通过 SocketCAN 支持 | 通过 libusb / WinUSB 支持 |
| ZLG 周立功 USBCANFD | 通过 SocketCAN 内核驱动支持 | **Coming soon** |
| 广成 GCAN / gfcan USB-CANFD | 通过 SocketCAN 内核驱动支持（若内核驱动可用） | **Coming soon** |
| slcan（串口 ASCII CAN） | 通过 SocketCAN `slcan` 内核驱动支持 | 支持（经典 CAN） |

### Linux

使用前需要由 Linux 内核（SocketCAN）创建并启用 CAN 接口，例如使用 `ip link` 配置；具体步骤取决于 USB-CAN 适配器和发行版。

### Windows

目前支持 RoboParty EtherCANFD 以及其他 gs_usb / candleLight 兼容适配器，通过 libusb / WinUSB 访问。适配器通常通过固件中的 MSOS 2.0 描述符自动绑定 WinUSB，无需安装 INF 文件。

RoboParty EtherCANFD 适配器固件/协议代码：https://github.com/Roboparty/EtherCANFD

ZLG 周立功与广成 GCAN / gfcan 后端 **Coming soon**。

接口命名：

- `can0`..`can3`：gs_usb 第 0 个设备的通道 0..3；
- `gsusb<idx>`：gs_usb 第 `<idx>` 个设备，通道 0；
- `gsusb<idx>:ch<ch>`：显式指定 gs_usb 设备与通道；
- `slcan:COM3`：COM3 上的 slcan 串口适配器（经典 CAN）；
- `slcan:COM3@1000000`：slcan 适配器并显式指定 CAN 波特率。

可选环境变量：

- `MOTORS_GSUSB_BITRATE`：仲裁段波特率，默认 `1000000`；
- `MOTORS_GSUSB_DBITRATE`：CAN-FD 数据段波特率，默认 `5000000`；
- `MOTORS_GSUSB_ONE_SHOT`：设为 `1` 开启单次发送模式；
- `MOTORS_SLCAN_BITRATE`：slcan CAN 波特率，默认 `1000000`；
- `MOTORS_SLCAN_BAUD`：slcan 串口波特率，默认 `115200`。

标准 slcan 仅支持**经典 CAN**，slcan 后端不支持 CAN-FD；CAN-FD 电机请使用 gs_usb / EtherCANFD。

## 快速开始

```python
import romomo

print(romomo.MotorControlMode.MIT)
print([name for name in dir(romomo) if not name.startswith("_")])
```

创建电机驱动实例（`motor_type`、`motor_model` 和接口参数请根据实际硬件选择）：

```python
import romomo

motor = romomo.MotorDriver.create_motor(
    motor_id=1,
    interface_type="canfd",       # "can" / "canfd" / "ethercanfd"
    interface="can0",
    motor_type="LRO",
    motor_model=0,               # 具体型号枚举请参考对应电机类型
    master_id_offset=0,
    motor_zero_offset=0.0,
)
```

支持的电机类型：`DM`、`EVO`、`LRO`、`RP`、`XYN`。

> **安全提示：**本 SDK 为底层接口，包含使能、标零及运动控制指令。下发任何指令前请确认总线状态、供电、限位及硬件安全条件，不要对未授权或未可靠固定的硬件发送指令。

## API 概览

- **生命周期 / 配置：**`lock_motor`、`unlock_motor`、`init_motor`、`deinit_motor`、`set_motor_control_mode`、`get_motor_control_mode`。
- **运动指令：**`motor_pos_cmd`、`motor_spd_cmd`、`motor_mit_cmd`、`motors_mit_cmd`。
- **状态反馈：**`refresh_motor_status`、`get_response_count`、`get_motor_pos`、`get_motor_spd`、`get_motor_current`、`get_motor_temperature`、`get_error_id`、`get_motor_id`、`get_can_name`。
- **维护：**`clear_motor_error`、`set_motor_zero`、`write_motor_flash`、`get_motor_param`、`reset_motor_id`。
- **控制模式：**`NONE`、`MIT`、`POS`、`SPD`。

## 故障排查

- **Linux 找不到 CAN 接口：**检查 `ip link` 中是否存在对应接口、内核驱动是否加载，以及接口是否处于 UP 状态且波特率匹配。
- **Windows 找不到适配器：**确认适配器已绑定 WinUSB，且固件提供 gs_usb / MSOS 2.0 描述符。
- **`import romomo` 失败：**确认安装的 wheel 与当前 Python 版本、操作系统和架构匹配。

## 许可证

GPL-3.0-only，详见 [LICENSE](LICENSE)。
