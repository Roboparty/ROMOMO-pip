# ROMOMO-pip

[![PyPI](https://img.shields.io/pypi/v/romomo)](https://pypi.org/project/romomo/)
[![Python](https://img.shields.io/badge/python-3.10%20%7C%203.11%20%7C%203.12-3776AB)](https://pypi.org/project/romomo/)
[![License](https://img.shields.io/badge/license-GPL--3.0--only-blue)](LICENSE)

Python SDK for RoboParty ROMOMO joint modules. · [简体中文](README.zh-CN.md)

- **PyPI package:** `romomo`
- **Python import:** `romomo`
- **Product / documentation:** https://roboparty.com/products/ROMOMO
- **ROMOMO main repository:** https://github.com/Roboparty/ROMOMO
- **SDK repository / issues:** https://github.com/Roboparty/ROMOMO-pip
- **Adapter firmware / protocol code (RoboParty EtherCANFD):** https://github.com/Roboparty/EtherCANFD
- **ZLG USBCANFD Linux driver (DKMS / SocketCAN):** https://github.com/wentywenty/zlg-deb
- **Third-party SDK download links / sources:** [thirdparty/README.md](thirdparty/README.md)

## Installation

```bash
pip install romomo
```

Then import the module:

```python
import romomo
```

Supported Python versions: **3.10, 3.11, 3.12**.

## Supported platforms

| OS | Architecture | CAN backend | Interface names |
|---|---|---|---|
| Linux | x86_64 | SocketCAN | `can0`, `can1`, ... |
| Windows | x64 | libusb / WinUSB `gs_usb` | `can0`..`can3`, `gsusb<idx>:ch<ch>` |

### Supported CAN adapters and backends

| Adapter / backend | Linux | Windows |
|---|---|---|
| SocketCAN kernel-driver adapters | Supported | — |
| gs_usb / candleLight compatible adapters ([RoboParty EtherCANFD](https://github.com/Roboparty/EtherCANFD), CANable compatible) | Supported via SocketCAN | Supported via libusb / WinUSB |
| ZLG 周立功 USBCANFD ([Linux DKMS driver](https://github.com/wentywenty/zlg-deb)) | Supported via SocketCAN kernel driver | Supported (requires ZLG SDK, `zlgcan.dll` not bundled) |
| 广成 GCAN / gfcan USBCANFD | Supported via SocketCAN kernel driver (if available) | Supported (requires GCAN SDK, `ECANFDVCI64.dll` not bundled) |

### Linux

The CAN interface must be created and brought up by the Linux kernel
(SocketCAN) before opening motors, for example with `ip link`. The exact setup
depends on your USB-CAN adapter and distribution.

### Windows

Currently supports RoboParty EtherCANFD and other gs_usb / candleLight
compatible adapters via libusb / WinUSB. The adapter is expected to bind to
WinUSB automatically through its MSOS 2.0 descriptors; no INF file
installation is required.

RoboParty EtherCANFD adapter firmware / protocol code:
https://github.com/Roboparty/EtherCANFD

ZLG 周立功 USBCANFD is supported through the vendor `zlgcan.dll` SDK:
install the ZLG driver and put `zlgcan.dll` + `kerneldlls/` in `PATH` (or next
to the executable, or set `MOTORS_ZLG_DLL`). The DLL is not redistributed here.

- Interface names: `zlg:<dev>:<ch>` (default USBCANFD-200U), or
  `zlg:<type>:<dev>:<ch>` where type is `100u` / `200u` / `400u` / `800u` /
  `800h` / `mini`.
- Optional bitrate suffix: `zlg:200u:0:0@1000000/5000000`.
- Environment variables: `MOTORS_ZLG_BITRATE` (default `1000000`),
  `MOTORS_ZLG_DBITRATE` (default `5000000`), `MOTORS_ZLG_TERMINATION`
  (default `1`).

广成 GCAN/gfcan USBCANFD is supported through the vendor
`ECANFDVCI64.dll` SDK (with `GCANUSB_x64.dll`): install the GCAN driver and put
the DLLs in `PATH`, next to the executable, or set `MOTORS_GCAN_DLL`. The DLLs
are not redistributed here.

- Interface names: `gcan:<dev>:<ch>` (or `gfcan:<dev>:<ch>`), channels `0`/`1`.
- Optional bitrate suffix: `gcan:0:0@1000000/5000000`.
- Environment variables: `MOTORS_GCAN_BITRATE` (default `1000000`),
  `MOTORS_GCAN_DBITRATE` (default `5000000`).

Interface names:

- `can0`..`can3`: gs_usb device 0, channel 0..3.
- `gsusb<idx>`: gs_usb device `<idx>`, channel 0.
- `gsusb<idx>:ch<ch>`: explicit gs_usb device/channel pair.

Optional environment variables:

- `MOTORS_GSUSB_BITRATE`: nominal/arbitration bitrate (default `1000000`).
- `MOTORS_GSUSB_DBITRATE`: CAN-FD data-phase bitrate (default `5000000`).
- `MOTORS_GSUSB_ONE_SHOT`: set to `1` for one-shot transmission mode.

## Quick start

```python
import romomo

print(romomo.MotorControlMode.MIT)
print([name for name in dir(romomo) if not name.startswith("_")])
```

Create a motor driver instance (choose the `motor_type`, `motor_model` and
interface arguments for your hardware):

```python
import romomo

motor = romomo.MotorDriver.create_motor(
    motor_id=1,
    interface_type="canfd",       # "can" / "canfd" / "ethercanfd"
    interface="can0",
    motor_type="LRO",
    motor_model=0,               # see the supported model enums for your motor type
    master_id_offset=0,
    motor_zero_offset=0.0,
)
```

Supported motor types: `DM`, `EVO`, `LRO`, `RP`, `XYN`.

> **Safety:** this is a low-level SDK with motor enable, zeroing and motion
> commands. Verify bus state, power supply, limits and hardware safety before
> sending any command. Do not use it against unauthorized or unrestrained
> hardware.

## API overview

- **Lifecycle / configuration:** `lock_motor`, `unlock_motor`, `init_motor`,
  `deinit_motor`, `set_motor_control_mode`, `get_motor_control_mode`.
- **Motion commands:** `motor_pos_cmd`, `motor_spd_cmd`, `motor_mit_cmd`,
  `motors_mit_cmd`.
- **Status / feedback:** `refresh_motor_status`, `get_response_count`,
  `get_motor_pos`, `get_motor_spd`, `get_motor_current`,
  `get_motor_temperature`, `get_error_id`, `get_motor_id`, `get_can_name`.
- **Maintenance:** `clear_motor_error`, `set_motor_zero`,
  `write_motor_flash`, `get_motor_param`, `reset_motor_id`.
- **Control modes:** `NONE`, `MIT`, `POS`, `SPD`.

## Troubleshooting

- **No CAN interface on Linux:** verify the interface exists in `ip link`, the
  kernel driver is loaded, and the interface is up with matching bitrate.
- **Adapter not found on Windows:** verify the adapter is bound to WinUSB and
  that its firmware provides gs_usb / MSOS 2.0 descriptors.
- **`import romomo` fails:** verify the installed wheel matches your Python
  version and OS/architecture.

## License

GPL-3.0-only. See [LICENSE](LICENSE).
