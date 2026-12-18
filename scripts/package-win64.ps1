param(
    [string]$QtMsvcBin = "",
    [string]$QtVersion = "",
    [string]$VsVarsBat = "",
    [string]$OutDir = "dist\portable\EmbStation-win64",
    [switch]$Zip,
    [switch]$KeepBuildDir
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common-env.ps1")

$RepoRoot   = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$ProFile    = Join-Path $RepoRoot "EmbStation\EmbStation.pro"
$QmlDir     = Join-Path $RepoRoot "EmbStation\qml"
$BuildDir   = Join-Path $RepoRoot "build-release-pkg"
$FullOutDir = Resolve-RepoPath -RepoRoot $RepoRoot -Path $OutDir

$QtMsvcBin = Find-QtBin -Kit "msvc" -ExplicitBin $QtMsvcBin -QtVersion $QtVersion
$VsVarsBat = Find-VsVarsBat -ExplicitVsVarsBat $VsVarsBat
$MakeTool  = Find-MsvcMakeTool -QtBin $QtMsvcBin
$DetectedQtVer = Get-QtVersionFromQmake (Join-Path $QtMsvcBin "qmake.exe")

Write-Host "=== EmbStation Win64 Portable Packaging ==="
Write-Host "  Qt MSVC Bin : $QtMsvcBin (Qt $DetectedQtVer)"
Write-Host "  VS Env Bat  : $VsVarsBat"
Write-Host "  Make Tool   : $($MakeTool.Name) ($($MakeTool.Path))"
Write-Host "  Output Dir  : $FullOutDir"

Write-Host "[1/4] Building Release (MSVC 64-bit, WinRT BLE)..."
if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

$makeCmd = if ($MakeTool.Name -eq "jom") {
    "`"$($MakeTool.Path)`" /NOLOGO -f Makefile.Release"
} else {
    "nmake /NOLOGO release"
}

cmd /c "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && `"$QtMsvcBin\qmake.exe`" `"$ProFile`" && $makeCmd"
if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE" }

Write-Host "[2/4] Preparing standalone folder: $FullOutDir"
if (Test-Path $FullOutDir) { Remove-Item -Recurse -Force $FullOutDir }
New-Item -ItemType Directory -Force -Path $FullOutDir | Out-Null

Copy-Item (Join-Path $BuildDir "release\EmbStation.exe") (Join-Path $FullOutDir "EmbStation.exe")

Write-Host "[3/4] Running windeployqt (bundling Qt6 + QML + VC runtime)..."
$origPath = $env:PATH
try {
    $env:PATH = "$QtMsvcBin;" + $origPath
    & (Join-Path $QtMsvcBin "windeployqt.exe") `
        --release `
        --qmldir "$QmlDir" `
        --no-translations `
        --compiler-runtime `
        (Join-Path $FullOutDir "EmbStation.exe")
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed with exit code $LASTEXITCODE" }
} finally {
    $env:PATH = $origPath
}

# Bundle MSVC x64 CRT DLLs alongside exe for zero-dependency portable launch
$crtDir = Find-MsvcCrtDir -VsVarsBat $VsVarsBat
if ($crtDir) {
    Write-Host "  Bundling MSVC CRT DLLs from: $crtDir"
    Copy-Item (Join-Path $crtDir "msvcp140*.dll") $FullOutDir -Force -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $crtDir "vcruntime140*.dll") $FullOutDir -Force -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $crtDir "concrt140*.dll") $FullOutDir -Force -ErrorAction SilentlyContinue
} else {
    Write-Warning "Could not locate Visual Studio x64 CRT redistributable directory; target machines may need VC++ Redistributable."
}

if (-not $KeepBuildDir) {
    Write-Host "[4/4] Cleaning temporary build directory..."
    Remove-Item -Recurse -Force $BuildDir
} else {
    Write-Host "[4/4] Keeping temporary build directory: $BuildDir"
}

$totalMb = [math]::Round(((Get-ChildItem -Recurse -File $FullOutDir | Measure-Object -Property Length -Sum).Sum / 1MB), 1)
Write-Host "Done! Portable package ready at: $FullOutDir ($totalMb MB)"

if ($Zip) {
    $zipPath = "$FullOutDir.zip"
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
    Compress-Archive -Path (Join-Path $FullOutDir "*") -DestinationPath $zipPath
    $zipMb = [math]::Round(((Get-Item $zipPath).Length / 1MB), 1)
    Write-Host "Archive created at: $zipPath ($zipMb MB)"
}
