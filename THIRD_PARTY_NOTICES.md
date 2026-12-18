# Third-Party Notices & Open-Source Licensing

EmbStation's original source code (including the desktop workbench source under `EmbStation/`, the C99/Python/C-ABI SDKs under `sdk/`, scripts, tests, and documentation) is licensed under the **MIT License** (see [`LICENSE`](LICENSE)).

The `sdk/` headers and helper libraries have **zero Qt dependencies** and may be integrated into proprietary or open-source embedded MCU firmware under the MIT License.

---

## Qt 6 Open Source Framework

- **Project**: The Qt Framework (Qt 6) — <https://www.qt.io/>
- **Copyright**: Copyright (C) The Qt Company Ltd. and other contributors.
- **Modules Used**: `QtCore`, `QtGui`, `QtQml`, `QtQuick`, `QtQuickControls2`, `QtOpenGL`, `QtNetwork`, `QtSerialPort`, `QtBluetooth` (all available under LGPLv3 / GPLv3 dual licensing; no GPL-only Qt modules are linked).
- **License**: GNU Lesser General Public License v3.0 (LGPL-3.0) / GNU General Public License v3.0 (GPL-3.0) — <https://www.gnu.org/licenses/>

### Binary Distribution Notice

1. **Dynamically Linked Builds (`dist/portable/`)**:
   - Dynamically linked against Qt 6 shared libraries (`Qt6*.dll`) in accordance with **LGPL-3.0**. Users may replace the Qt dynamic libraries with compatible versions.
2. **Statically Linked Single-File Builds (`releases/static/EmbStation.exe`)**:
   - Statically linked against Qt 6 Open Source Edition. When distributed as a combined standalone binary, the combined binary is distributed under the terms of **GPL-3.0** as required by Qt Open Source static linking, and the complete corresponding source code of EmbStation is publicly available in this repository (<https://github.com/iuysyskkkk/EmbStation>).
   - Corresponding Qt 6 source code is available from <https://download.qt.io/official_releases/qt/>.
