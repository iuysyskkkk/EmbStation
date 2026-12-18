param(
    [string]$QtMsvcBin = "C:\Qt6\6.9.0\msvc2022_64\bin",
    [string]$VsVarsBat = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
    [string]$OutDir = "dist\EmbStation-win64"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
$ProFile = Join-Path $RepoRoot "EmbStation\EmbStation.pro"
$QmlDir = Join-Path $RepoRoot "EmbStation\qml"
$BuildDir = Join-Path $RepoRoot "build-release-pkg"
$FullOutDir = Join-Path $RepoRoot $OutDir

if (-not (Test-Path (Join-Path $QtMsvcBin "qmake.exe"))) {
    throw "Qt MSVC qmake not found at $QtMsvcBin"
}
if (-not (Test-Path $VsVarsBat)) {
    throw "Visual Studio vcvars64.bat not found at $VsVarsBat"
}

Write-Host "[1/4] Building Release (MSVC 2022 64-bit, WinRT BLE)..."
if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

cmd /c "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && `"$QtMsvcBin\qmake.exe`" `"$ProFile`" && nmake /NOLOGO release"
if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE" }

Write-Host "[2/4] Preparing standalone folder: $FullOutDir"
if (Test-Path $FullOutDir) { Remove-Item -Recurse -Force $FullOutDir }
New-Item -ItemType Directory -Force -Path $FullOutDir | Out-Null

Copy-Item (Join-Path $BuildDir "release\EmbStation.exe") (Join-Path $FullOutDir "EmbStation.exe")

Write-Host "[3/4] Running windeployqt (bundling Qt6 + QML + VC runtime)..."
$env:PATH = "$QtMsvcBin;" + $env:PATH
& (Join-Path $QtMsvcBin "windeployqt.exe") `
    --release `
    --qmldir "$QmlDir" `
    --no-translations `
    --compiler-runtime `
    (Join-Path $FullOutDir "EmbStation.exe")
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed with exit code $LASTEXITCODE" }

# Bundle MSVC x64 CRT DLLs alongside exe for zero-dependency portable launch
$crtDir = Get-ChildItem "C:\Program Files\Microsoft Visual Studio\2022" -Recurse -Directory -Filter "Microsoft.VC143.CRT" -ErrorAction SilentlyContinue |
          Where-Object { $_.FullName -match "\\x64\\" } | Select-Object -First 1
if ($crtDir) {
    Copy-Item (Join-Path $crtDir.FullName "msvcp140*.dll") $FullOutDir -Force
    Copy-Item (Join-Path $crtDir.FullName "vcruntime140*.dll") $FullOutDir -Force
}

Write-Host "[4/4] Cleaning temporary build directory..."
Remove-Item -Recurse -Force $BuildDir

$totalMb = [math]::Round(((Get-ChildItem -Recurse -File $FullOutDir | Measure-Object -Property Length -Sum).Sum / 1MB), 1)
Write-Host "Done! Portable package ready at: $FullOutDir ($totalMb MB)"
