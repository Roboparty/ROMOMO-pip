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

## License

GPL-3.0-only. See [LICENSE](LICENSE).
