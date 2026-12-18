param(
    [string]$QtSrcDir = "C:\Qt6\6.9.0\Src",
    [string]$BuildDir = "D:\QtStaticBuild\6.9.0-msvc2022",
    [string]$PrefixDir = "C:\Qt6\6.9.0\msvc2022_64_static",
    [string]$VsVarsBat = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
    [string]$CMakeBin = "C:\Qt6\Tools\CMake_64\bin",
    [string]$NinjaBin = "C:\Qt6\Tools\Ninja",
    [switch]$ConfigureOnly,
    [switch]$BuildAndInstallOnly
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path (Join-Path $QtSrcDir "configure.bat"))) {
    throw "Qt source configure.bat not found at $QtSrcDir"
}
if (-not (Test-Path $VsVarsBat)) {
    throw "Visual Studio vcvars64.bat not found at $VsVarsBat"
}

$env:PATH = "$CMakeBin;$NinjaBin;" + $env:PATH

if (-not $BuildAndInstallOnly) {
    Write-Host "[Configure] Preparing $BuildDir -> prefix $PrefixDir"
    if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

    $cfgCmd = "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && `"$QtSrcDir\configure.bat`" " +
              "-prefix `"$PrefixDir`" " +
              "-release -static -static-runtime " +
              "-opensource -confirm-license " +
              "-nomake examples -nomake tests " +
              "-schannel " +
              "-submodules qtbase,qtshadertools,qtdeclarative,qtconnectivity,qtserialport"

    cmd /c $cfgCmd
    if ($LASTEXITCODE -ne 0) { throw "Qt static configure failed with exit code $LASTEXITCODE" }
}

if (-not $ConfigureOnly) {
    Write-Host "[Build] Compiling static Qt 6.9.0 with Ninja..."
    $buildCmd = "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && cmake --build . --parallel"
    cmd /c $buildCmd
    if ($LASTEXITCODE -ne 0) { throw "Qt static build failed with exit code $LASTEXITCODE" }

    Write-Host "[Install] Installing static Qt to $PrefixDir..."
    $installCmd = "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && cmake --install ."
    cmd /c $installCmd
    if ($LASTEXITCODE -ne 0) { throw "Qt static install failed with exit code $LASTEXITCODE" }

    Write-Host "Static Qt 6.9.0 installed cleanly at $PrefixDir"
}
