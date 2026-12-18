param(
    [string]$QtSrcDir = "",
    [string]$QtVersion = "",
    [string]$BuildDir = "",
    [string]$PrefixDir = "",
    [string]$VsVarsBat = "",
    [string]$CMakeBin = "",
    [string]$NinjaBin = "",
    [string]$MirrorUrl = "https://download.qt.io/official_releases/qt",
    [switch]$DownloadSrc,
    [switch]$DownloadOnly,
    [switch]$ConfigureOnly,
    [switch]$BuildAndInstallOnly,
    [switch]$CleanAfterInstall,
    [switch]$Force
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common-env.ps1")

$RequiredModules = @(
    @{ Name = "qtbase";        VerifyCmake = "lib\cmake\Qt6Core\Qt6CoreConfig.cmake" },
    @{ Name = "qtshadertools"; VerifyCmake = "lib\cmake\Qt6ShaderTools\Qt6ShaderToolsConfig.cmake" },
    @{ Name = "qtdeclarative"; VerifyCmake = "lib\cmake\Qt6QuickControls2\Qt6QuickControls2Config.cmake" },
    @{ Name = "qtconnectivity"; VerifyCmake = "lib\cmake\Qt6Bluetooth\Qt6BluetoothConfig.cmake" },
    @{ Name = "qtserialport";  VerifyCmake = "lib\cmake\Qt6SerialPort\Qt6SerialPortConfig.cmake" }
)

$QtInfo = Get-PreferredQtInfo -QtVersion $QtVersion
$TargetVer = $QtInfo.Version
$TargetRoot = $QtInfo.Root

# Decide whether to use an existing full Qt Src tree or modular submodule tarballs
$UseFullSrcTree = $false
if (-not $DownloadSrc) {
    if (-not [string]::IsNullOrWhiteSpace($QtSrcDir)) {
        $QtSrcDir = Find-QtSrcDir -ExplicitSrcDir $QtSrcDir
        $UseFullSrcTree = $true
    } else {
        try {
            $QtSrcDir = Find-QtSrcDir -QtVersion $QtVersion
            $UseFullSrcTree = $true
        } catch {
            $UseFullSrcTree = $false
        }
    }
}

if ($UseFullSrcTree) {
    $verParent = Split-Path $QtSrcDir -Parent
    $verFolder = Split-Path $verParent -Leaf
    if ($verFolder -match '^6\.\d+(\.\d+)?$') {
        $TargetVer = $verFolder
    }
    if ([string]::IsNullOrWhiteSpace($PrefixDir)) {
        $PrefixDir = Join-Path $verParent "msvc2022_64_static"
    }
} else {
    if ([string]::IsNullOrWhiteSpace($PrefixDir)) {
        $PrefixDir = Join-Path $TargetRoot "$TargetVer\msvc2022_64_static"
    }
}

if ([string]::IsNullOrWhiteSpace($BuildDir)) {
    # Keep build path short to avoid Windows MAX_PATH issues while staying user-writable on any machine
    $BuildDir = Join-Path $env:TEMP "qt-sb-$TargetVer"
}

$VsVarsBat = Find-VsVarsBat -ExplicitVsVarsBat $VsVarsBat
$CMakeBin  = Find-ToolBinDir -ExeName "cmake.exe" -ExplicitDir $CMakeBin -QtRelativeCandidates @("Tools\CMake_64\bin") -VsVarsBat $VsVarsBat
$NinjaBin  = Find-ToolBinDir -ExeName "ninja.exe" -ExplicitDir $NinjaBin -QtRelativeCandidates @("Tools\Ninja") -VsVarsBat $VsVarsBat

Write-Host "=== Qt $TargetVer Static MSVC 64-bit Build ==="
Write-Host "  Mode       : $(if ($UseFullSrcTree) { "Full local Qt Src ($QtSrcDir)" } else { "Auto-download 5 submodules (~88 MB)" })"
Write-Host "  Build Dir  : $BuildDir"
Write-Host "  Prefix Dir : $PrefixDir"
Write-Host "  VS Env Bat : $VsVarsBat"
Write-Host "  CMake Bin  : $CMakeBin"
Write-Host "  Ninja Bin  : $NinjaBin"

$origPath = $env:PATH
$origCl   = $env:CL
try {
    $env:PATH = "$CMakeBin;$NinjaBin;" + $origPath
    # Required on VS 2026+ (MSVC 14.5x) where <experimental/coroutine> (used by Windows SDK WinRT in C++17) triggers STL1011
    $winrtFixFlag = "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS"
    if ([string]::IsNullOrWhiteSpace($origCl)) {
        $env:CL = $winrtFixFlag
    } elseif ($origCl -notmatch [regex]::Escape($winrtFixFlag)) {
        $env:CL = "$origCl $winrtFixFlag"
    }

    if ($UseFullSrcTree) {
        if (-not $BuildAndInstallOnly) {
            Write-Host "[Configure] Preparing $BuildDir -> prefix $PrefixDir"
            if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
            New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

            $subList = ($RequiredModules | ForEach-Object { $_.Name }) -join ","
            $cfgCmd = "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && `"$QtSrcDir\configure.bat`" " +
                      "-prefix `"$PrefixDir`" " +
                      "-release -static -static-runtime " +
                      "-opensource -confirm-license " +
                      "-nomake examples -nomake tests " +
                      "-schannel " +
                      "-submodules $subList"

            cmd /c $cfgCmd
            if ($LASTEXITCODE -ne 0) { throw "Qt static configure failed with exit code $LASTEXITCODE" }
        }

        if (-not $ConfigureOnly) {
            Write-Host "[Build] Compiling static Qt $TargetVer with Ninja..."
            cmd /c "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && cmake --build . --parallel"
            if ($LASTEXITCODE -ne 0) { throw "Qt static build failed with exit code $LASTEXITCODE" }

            Write-Host "[Install] Installing static Qt to $PrefixDir..."
            cmd /c "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && cmake --install ."
            if ($LASTEXITCODE -ne 0) { throw "Qt static install failed with exit code $LASTEXITCODE" }
        }
    } else {
        if ($TargetVer -notmatch '^(\d+\.\d+)\.\d+$') {
            throw "Expected full 3-part Qt version (e.g. 6.11.1) for submodule download, got: $TargetVer"
        }
        $majorMinor = $Matches[1]
        $mirrorBase = $MirrorUrl.TrimEnd('/')

        $curlCmd = Get-Command curl.exe -ErrorAction SilentlyContinue
        $tarCmd  = Get-Command tar.exe -ErrorAction SilentlyContinue
        if (-not $tarCmd) { throw "tar.exe not found; required to extract Qt .tar.xz submodule archives." }

        $srcRoot = Join-Path $BuildDir "src"
        New-Item -ItemType Directory -Force -Path $srcRoot | Out-Null

        # Step 1: Download & extract the 5 required submodules
        foreach ($mod in $RequiredModules) {
            $name = $mod.Name
            $archiveName = "$name-everywhere-src-$TargetVer.tar.xz"
            $archivePath = Join-Path $srcRoot $archiveName
            $extractDir  = Join-Path $srcRoot "$name-everywhere-src-$TargetVer"
            $doneStamp   = Join-Path $extractDir ".extracted_ok"
            $url = "$mirrorBase/$majorMinor/$TargetVer/submodules/$archiveName"

            if ($Force -and (Test-Path $extractDir)) {
                Remove-Item -Recurse -Force $extractDir
            }

            if (-not (Test-Path $doneStamp)) {
                Write-Host "[Download] $archiveName ..."
                if ($curlCmd) {
                    & $curlCmd.Source -fL --retry 3 --retry-delay 2 -C - -o $archivePath $url
                    if ($LASTEXITCODE -ne 0) { throw "Failed to download $url (curl exit $LASTEXITCODE)" }
                } else {
                    Invoke-WebRequest -Uri $url -OutFile $archivePath -UseBasicParsing
                }

                Write-Host "[Extract]  $archiveName ..."
                if (Test-Path $extractDir) { Remove-Item -Recurse -Force $extractDir }
                & $tarCmd.Source -xf $archivePath -C $srcRoot
                if ($LASTEXITCODE -ne 0) { throw "Failed to extract $archivePath (tar exit $LASTEXITCODE)" }
                Set-Content -Path $doneStamp -Value $TargetVer -Encoding ascii
            } else {
                Write-Host "[Cached]   $name source already extracted."
            }
        }

        if ($DownloadOnly) {
            Write-Host "All 5 Qt $TargetVer submodule sources downloaded to: $srcRoot"
            return
        }

        # Step 2: Configure, build, and install each submodule in dependency order
        for ($i = 0; $i -lt $RequiredModules.Count; $i++) {
            $mod = $RequiredModules[$i]
            $name = $mod.Name
            $verifyPath = Join-Path $PrefixDir $mod.VerifyCmake
            $modSrcDir = Join-Path $srcRoot "$name-everywhere-src-$TargetVer"
            $modBuildDir = Join-Path $BuildDir "b-$name"
            $stepTag = "[$($i + 1)/$($RequiredModules.Count)] $name"

            $alreadyInstalled = (-not $Force) -and (Test-Path $verifyPath)
            if ($alreadyInstalled -and $name -eq "qtbase") {
                # Ensure qtbase was built with WinRT support enabled (required by qtconnectivity WinRT BLE)
                $coreCfg = Join-Path $PrefixDir "include\QtCore\qtcore-config.h"
                if (-not (Test-Path $coreCfg) -or -not (Select-String -Path $coreCfg -Pattern "#define QT_FEATURE_cpp_winrt 1" -Quiet)) {
                    Write-Host "$stepTag detected without QT_FEATURE_cpp_winrt=1; rebuilding qtbase with WinRT enabled..."
                    $alreadyInstalled = $false
                }
            }

            if ($alreadyInstalled) {
                Write-Host "$stepTag already installed at $PrefixDir; skipping (use -Force to rebuild)."
                continue
            }

            if (-not $BuildAndInstallOnly) {
                Write-Host "$stepTag Configuring..."
                if (Test-Path $modBuildDir) { Remove-Item -Recurse -Force $modBuildDir }
                New-Item -ItemType Directory -Force -Path $modBuildDir | Out-Null

                if ($name -eq "qtbase") {
                    $cfgCmd = "`"$VsVarsBat`" > nul && cd /d `"$modBuildDir`" && `"$modSrcDir\configure.bat`" " +
                              "-prefix `"$PrefixDir`" " +
                              "-release -static -static-runtime " +
                              "-opensource -confirm-license " +
                              "-nomake examples -nomake tests " +
                              "-schannel"
                } else {
                    $qtCfgModule = Join-Path $PrefixDir "bin\qt-configure-module.bat"
                    if (-not (Test-Path $qtCfgModule)) {
                        throw "qt-configure-module.bat not found at $qtCfgModule. qtbase must be installed first."
                    }
                    $cfgCmd = "`"$VsVarsBat`" > nul && cd /d `"$modBuildDir`" && `"$qtCfgModule`" `"$modSrcDir`""
                }

                cmd /c $cfgCmd
                if ($LASTEXITCODE -ne 0) { throw "$stepTag configure failed with exit code $LASTEXITCODE" }
            }

            if (-not $ConfigureOnly) {
                Write-Host "$stepTag Building with Ninja..."
                cmd /c "`"$VsVarsBat`" > nul && cd /d `"$modBuildDir`" && cmake --build . --parallel"
                if ($LASTEXITCODE -ne 0) { throw "$stepTag build failed with exit code $LASTEXITCODE" }

                Write-Host "$stepTag Installing to $PrefixDir..."
                cmd /c "`"$VsVarsBat`" > nul && cd /d `"$modBuildDir`" && cmake --install ."
                if ($LASTEXITCODE -ne 0) { throw "$stepTag install failed with exit code $LASTEXITCODE" }

                if ($CleanAfterInstall -and (Test-Path $modBuildDir)) {
                    Write-Host "$stepTag Cleaning intermediate build directory..."
                    Remove-Item -Recurse -Force $modBuildDir
                }
            }
        }
    }

    if (-not $ConfigureOnly) {
        if ($CleanAfterInstall -and (Test-Path $BuildDir)) {
            Write-Host "Cleaning temporary build root: $BuildDir"
            Remove-Item -Recurse -Force $BuildDir
        }
        Write-Host "Static Qt $TargetVer installed cleanly at: $PrefixDir"
    }
} finally {
    $env:PATH = $origPath
    $env:CL   = $origCl
}
