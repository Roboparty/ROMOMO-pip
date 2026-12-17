# Third-party adapter SDKs

ROMOMO-pip dynamically loads vendor DLLs at runtime but does **not** redistribute
any vendor SDK binaries, headers or archives. Download them from the official
sources below and install/configure them locally.

| Adapter / backend | Required files (Windows x64) | Official download | Source / attribution |
|---|---|---|---|
| ZLG 周立功 USBCANFD (`zlg:` / `zlgcan.dll`) | `zlgcan.dll`, `zlgcan.h`, `kerneldlls/` | https://www.zlg.cn/data/upload/software/Can/CAN_lib.zip | ZLG 致远电子官方资料页：https://www.zlg.cn/can/down/down/id/22.html （`CAN_lib.zip`，官方更新时间 2025-08-15） |
| GCAN 广成 USBCANFD (`gcan:` / `gfcan:` / `ECANFDVCI64.dll`) | `ECANFDVCI64.dll`, `GCANUSB_x64.dll`, `ECanFDVci.h` | https://www.gcan.com.cn/3d05/1e95/3b27/d9d8 （页面内“④二次开发DLL.rar”） | GCAN 广成科技官方下载页：https://www.gcan.com.cn/3d05/1e95/3b27/d9d8 ；二次开发说明：https://www.gcan.com.cn/3d05/1e95/cd01/3741/2cea |
| RoboParty EtherCANFD (`gs_usb`) | gs_usb 固件/协议（无需厂商 DLL） | https://github.com/Roboparty/EtherCANFD | RoboParty 官方适配器代码仓库 |
| ZLG USBCANFD Linux driver | `usbcanfd` DKMS 内核模块（SocketCAN） | https://github.com/wentywenty/zlg-deb | ZLG USBCANFD-200U/400U Linux DKMS 驱动 |

## ZLG USBCANFD

- 官方压缩包 `CAN_lib.zip` 包含：
  - `zlgcan_x64/zlgcan.dll`
  - `zlgcan_x64/zlgcan.h`
  - `zlgcan_x64/zlgcan.lib`
  - `zlgcan_x64/kerneldlls/`
  - 以及对应 `zlgcan_x86/` 32 位文件。
- Windows 构建时 CMake 会自动下载官方 zip 到 `thirdparty/zlg/CAN_lib.zip`
  （该压缩包已被 `.gitignore` 忽略，不进入版本库），仅使用其中头文件参与编译。
- 运行时请安装 ZLG 官方驱动，并将 `zlgcan.dll` 与 `kerneldlls/` 放到 `PATH`、
  可执行程序目录，或设置环境变量 `MOTORS_ZLG_DLL`。

## GCAN / GF-CAN USBCANFD

- `ECanFDVci.h`、`ECANFDVCI64.dll`、`GCANUSB_x64.dll` 来自 GCAN 官方二次开发 DLL 包
  （页面下载项“④二次开发DLL.rar”，更新日期 2023-11-10）。
- 本仓库按公开头文件定义了兼容 ABI，构建时不需要下载/分发 GCAN 头文件或 DLL。
- 运行时请安装 GCAN 官方驱动，并将 `ECANFDVCI64.dll` 与 `GCANUSB_x64.dll` 放到
  `PATH`、可执行程序目录，或设置环境变量 `MOTORS_GCAN_DLL`。

## Notes

- 所有第三方 SDK/DLL 均受其各自许可证约束；请从官方页面获取并遵守对应许可。
- 本目录仅保存说明文档；不提交任何 `.zip` / `.rar` / `.dll` 文件。
