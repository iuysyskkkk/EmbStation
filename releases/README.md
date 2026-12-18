# EmbStation Releases Directory

This directory stores prebuilt **single-file standalone static executables** tracked in Git so teammates and users on Windows 10/11 (x64) can run EmbStation directly after `git clone` / `git pull` without installing Qt or MSVC runtimes.

## Directory Layout

```text
releases/
├── README.md
└── static/
    ├── EmbStation.exe      # Latest zero-DLL single-file static build (Win64 MSVC, WinRT BLE)
    └── SHA256SUMS.txt      # SHA-256 checksum & build metadata
```

> Note: Dynamic portable builds (`dist/portable/`) and GitHub Release staging bundles (`dist/release-<tag>/`) remain under `dist/` and are excluded by `.gitignore`.

## How to Rebuild the Static Executable

1. Build and install a static Qt 6 toolchain once per machine (auto-downloads the 5 required Qt 6 submodules if local Qt sources are absent):
   ```powershell
   .\scripts\build-qt-static.ps1
   ```
2. Build the standalone static `EmbStation.exe` directly into `releases/static/`:
   ```powershell
   .\scripts\build-app-static.ps1
   # or via the unified build script:
   .\scripts\build.ps1 -Kit static
   ```
