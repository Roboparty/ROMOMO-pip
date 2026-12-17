# ROMOMO-pip

Python bindings for the RoboParty ROMOMO joint module motor SDK (`motors_py`).

- PyPI distribution: `romomo-pip`
- Python import: `motors_py`
- Repository: https://github.com/Roboparty/ROMOMO-pip
- Product / documentation: https://roboparty.com/products/ROMOMO

## Installation

```bash
pip install romomo-pip
```

The package builds the C++ ROBOPARTY motors SDK (`roboparty_motors`, pinned as a
read-only git submodule and patched during build for portability) and exposes
the `motors_py` pybind11 module.

### Linux

Linux uses the native SocketCAN backend (`socketcan`), so the kernel `can` /
`canfd` modules and a SocketCAN interface (for example `can0` or `can1`) must be
available.

Build-time dependencies (Debian/Ubuntu):

```bash
sudo apt-get install -y build-essential cmake ninja-build \
  libspdlog-dev libfmt-dev libeigen3-dev libboost-system-dev libusb-1.0-0-dev
```

### Windows

Windows uses the libusb / WinUSB `gs_usb` backend for RoboParty EtherCANFD
adapters. The INF file is under `winusb/ethercanfd_winusb.inf`; install it from
an elevated prompt when the adapter is not bound automatically:

```powershell
pnputil /add-driver winusb\ethercanfd_winusb.inf /install
```

Runtime interfaces are named `can0`..`can3` (device 0, channel 0..3) or
`gsusb<dev>:ch<ch>`. Bitrates can be overridden with `MOTORS_GSUSB_BITRATE` and
`MOTORS_GSUSB_DBITRATE`.

## Usage

```python
import motors_py

mode = motors_py.MotorControlMode.MIT
print(dir(motors_py))
```

## Building from source

```bash
git clone --recursive https://github.com/Roboparty/ROMOMO-pip.git
cd ROMOMO-pip
sh scripts/prepare.sh
pip install .
```

`roboparty_motors` is a read-only upstream submodule. Local changes belong in
this repository (`ROMOMO-pip`), not in the submodule.

### Patches

Compatibility patches are split by concern under `patches/` and applied in
filename order by `scripts/prepare.sh`:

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

`prepare.sh` is idempotent and tries a 3-way merge when upstream context shifts.
After updating the `roboparty_motors` submodule, run `sh scripts/prepare.sh` and
refresh only the patch that fails instead of editing the submodule.

## License

GPL-3.0-only. See [LICENSE](LICENSE).
