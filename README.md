# ROMOMO-pip

[![CI and Publish](https://github.com/Roboparty/ROMOMO-pip/actions/workflows/workflow.yml/badge.svg)](https://github.com/Roboparty/ROMOMO-pip/actions/workflows/workflow.yml)
[![PyPI](https://img.shields.io/pypi/v/romomo)](https://pypi.org/project/romomo/)
[![Python](https://img.shields.io/badge/python-3.10%20%7C%203.11%20%7C%203.12-3776AB)](pyproject.toml)
[![License](https://img.shields.io/badge/license-GPL--3.0--only-blue)](LICENSE)

Python bindings for the RoboParty ROMOMO joint module motor SDK (`romomo`).

- **PyPI distribution:** `romomo`
- **Python import:** `romomo`
- **Repository:** https://github.com/Roboparty/ROMOMO-pip
- **Product / documentation:** https://roboparty.com/products/ROMOMO
- **Organization:** https://github.com/Roboparty
- **ROMOMO main repository:** https://github.com/Roboparty/ROMOMO
- **Upstream SDK submodule (read-only):** https://github.com/Roboparty/roboparty_motors

## Features

- pybind11 Python bindings for the RoboParty C++ motor SDK.
- Motor types exposed through `MotorDriver.create_motor`: `DM`, `EVO`, `LRO`, `RP`, `XYN`.
- Control modes: `NONE`, `MIT`, `POS`, `SPD`.
- Linux: native **SocketCAN** backend for classic CAN and CAN-FD.
- Windows: **libusb / WinUSB gs_usb** backend for RoboParty EtherCANFD adapters
  (classic CAN and CAN-FD).
- Includes position/speed/MIT commands, parameter/flash helpers, error and
  temperature/current/position/speed queries.

## Supported platforms

| OS | Architecture | CAN backend | Interface names |
|---|---|---|---|
| Linux | x86_64 | SocketCAN (kernel `can` / `gs_usb`) | `can0`, `can1`, ... |
| Windows | x64 | libusb / WinUSB `gs_usb` | `can0`..`can3`, `gsusb<idx>:ch<ch>` |

Supported Python versions: **3.10, 3.11, 3.12**.

On Linux, the SocketCAN interface must exist and be brought up before opening
the motors (see your adapter / distribution documentation).

## Installation

```bash
pip install romomo
```

Then import the module:

```python
import romomo
```

### Windows driver

RoboParty EtherCANFD adapters are expected to bind to WinUSB automatically
through their MSOS 2.0 descriptors, so no INF file installation is required.
If an adapter is not bound to WinUSB on a particular machine, verify the
firmware version / USB descriptors and use the standard WinUSB setup for that
adapter.

The INF uses `VID_1209&PID_2323`. A production deployment may require a signed
catalog.

### Windows interface naming and bitrates

- `can0`..`can3` select `gsusb` device 0, channel 0..3.
- `gsusb<idx>` selects device `<idx>`, channel 0.
- `gsusb<idx>:ch<ch>` selects an explicit device/channel pair.

Optional environment variables:

- `MOTORS_GSUSB_BITRATE`: nominal/arbitration bitrate (default `1000000`).
- `MOTORS_GSUSB_DBITRATE`: CAN-FD data-phase bitrate (default `5000000`).
- `MOTORS_GSUSB_ONE_SHOT`: set to `1` to enable one-shot transmission mode.

## Usage

```python
import romomo

print(romomo.MotorControlMode.MIT)
print([name for name in dir(romomo) if not name.startswith("_")])
```

Creating a motor driver instance (low-level API; choose the `motor_type`,
`motor_model` and interface arguments for your hardware):

```python
import romomo

motor = romomo.MotorDriver.create_motor(
    motor_id=1,
    interface_type="canfd",       # "can"/"canfd"/"ethercanfd"; Linux uses SocketCAN, Windows uses gs_usb
    interface="can0",
    motor_type="LRO",
    motor_model=0,               # see roboparty_motors headers for model enums
    master_id_offset=0,
    motor_zero_offset=0.0,
)
```

> **Safety:** this is a low-level SDK with motor enable, zeroing and motion
> commands. Verify bus state, power supply, limits and hardware safety before
> sending any command. Do not use it against unauthorized or unrestrained
> hardware.

### API summary

- Lifecycle / configuration: `lock_motor`, `unlock_motor`, `init_motor`,
  `deinit_motor`, `set_motor_control_mode`, `get_motor_control_mode`.
- Motion commands: `motor_pos_cmd`, `motor_spd_cmd`, `motor_mit_cmd`,
  `motors_mit_cmd`.
- Status / feedback: `refresh_motor_status`, `get_response_count`,
  `get_motor_pos`, `get_motor_spd`, `get_motor_current`,
  `get_motor_temperature`, `get_error_id`, `get_motor_id`, `get_can_name`.
- Maintenance: `clear_motor_error`, `set_motor_zero`, `write_motor_flash`,
  `get_motor_param`, `reset_motor_id`.

## Building from source

```bash
git clone --recursive https://github.com/Roboparty/ROMOMO-pip.git
cd ROMOMO-pip
python scripts/prepare.py   # Windows / Linux / macOS
pip install .
```

Linux build dependencies (Debian/Ubuntu):

```bash
sudo apt-get install -y build-essential cmake ninja-build \
  libspdlog-dev libfmt-dev libeigen3-dev libboost-system-dev libusb-1.0-0-dev
```

Windows build dependencies are provided by vcpkg (`fmt`, `spdlog`, `eigen3`,
`boost-system`, `libusb`) and the MSVC toolchain; the CI workflow uses the
`x64-windows-static-md` triplet.

`roboparty_motors` is a read-only upstream submodule. Local changes belong in
this repository (`ROMOMO-pip`), not in the submodule.

### Patches

Compatibility patches are split by concern under `patches/` and applied in
filename order by `scripts/prepare.py`. Each patch is a standard
`git format-patch` file with a descriptive subject/body and a
`Signed-off-by: wentywenty <2321901849@qq.com>` trailer:

- `0001-cmake-msvc-ccache-portable.patch`: MSVC flags, optional ccache, disable
  `-march=native` for portable wheels.
- `0002-cmake-optional-python.patch`: optional Python bindings and non-Windows
  pthread linkage.
- `0003-windows-can-backend-sources.patch`: use the Windows gs_usb backend
  sources in the CAN/CAN-FD target CMake files.
- `0004-portable-can-frame-header.patch`: portable CAN/CAN-FD frame definitions
  and header includes.
- `0005-xyn-canfd-interface.patch`: route the XYN CAN-FD driver through the
  `MotorsCANFD` interface.
- `0006-python-module-name.patch`: build the Python extension as `romomo`
  (`import romomo`).

`prepare.py` is idempotent and tries a 3-way merge when upstream context shifts.
After updating the `roboparty_motors` submodule, run `python scripts/prepare.py`
and refresh only the patch that fails instead of editing the submodule.

## CI/CD

`.github/workflows/workflow.yml` builds wheels on Linux (`ubuntu-22.04`, repaired
with `auditwheel`) and Windows (`windows-latest`) for Python 3.10/3.11/3.12, runs
an import smoke test, and publishes to PyPI via Trusted Publishing on version
tags (`v*`), GitHub Releases, or manual `workflow_dispatch`.

## License

GPL-3.0-only. See [LICENSE](LICENSE).
