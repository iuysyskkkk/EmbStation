# Shared toolchain and Qt 6 auto-discovery helpers for EmbStation Windows scripts.
# Dot-source this file from other scripts in scripts/:
#   . (Join-Path $PSScriptRoot "common-env.ps1")

Set-StrictMode -Version Latest

function Resolve-RepoPath {
    param(
        [Parameter(Mandatory = $true)][string]$RepoRoot,
        [Parameter(Mandatory = $true)][string]$Path
    )
    if ([System.IO.Path]::IsPathRooted($Path)) {
        return $Path
    }
    return (Join-Path $RepoRoot $Path)
}

function ConvertTo-VersionSafe {
    param([string]$Text)
    if ([string]::IsNullOrWhiteSpace($Text)) {
        return [version]"0.0.0.0"
    }
    if ($Text -match '^(\d+)\.(\d+)(?:\.(\d+))?(?:\.(\d+))?') {
        $major = [int]$Matches[1]
        $minor = [int]$Matches[2]
        $build = if ($Matches[3]) { [int]$Matches[3] } else { 0 }
        $rev   = if ($Matches[4]) { [int]$Matches[4] } else { 0 }
        return [version]::new($major, $minor, $build, $rev)
    }
    return [version]"0.0.0.0"
}

function Get-QtVersionFromQmake {
    param([Parameter(Mandatory = $true)][string]$QmakePath)
    if (-not (Test-Path $QmakePath)) { return $null }
    try {
        $ver = (& $QmakePath -query QT_VERSION 2>$null)
        if ($LASTEXITCODE -eq 0 -and -not [string]::IsNullOrWhiteSpace($ver)) {
            return $ver.Trim()
        }
    } catch {}
    return $null
}

function Get-QtSearchRoots {
    $roots = New-Object System.Collections.Generic.List[string]

    foreach ($envName in @("EMBSTATION_QT_ROOT", "QT_ROOT", "QT_ROOT_DIR", "QTDIR")) {
        $val = [Environment]::GetEnvironmentVariable($envName)
        if (-not [string]::IsNullOrWhiteSpace($val) -and (Test-Path $val)) {
            $roots.Add($val)
            # If QTDIR points to e.g. C:\Qt\6.11.1\msvc2022_64, also add grandparents
            $p1 = Split-Path $val -Parent
            if ($p1 -and (Test-Path $p1)) {
                $roots.Add($p1)
                $p2 = Split-Path $p1 -Parent
                if ($p2 -and (Test-Path $p2)) { $roots.Add($p2) }
            }
        }
    }

    # Infer Qt root from qmake in PATH if present
    $qmakeCmd = Get-Command qmake -ErrorAction SilentlyContinue
    if ($qmakeCmd -and $qmakeCmd.Source) {
        $kitDir = Split-Path (Split-Path $qmakeCmd.Source -Parent) -Parent
        if ($kitDir) {
            $verDir = Split-Path $kitDir -Parent
            if ($verDir) {
                $qtRoot = Split-Path $verDir -Parent
                if ($qtRoot -and (Test-Path $qtRoot)) { $roots.Add($qtRoot) }
            }
        }
    }

    foreach ($drive in @("C", "D", "E", "F")) {
        foreach ($sub in @("Qt", "Qt6")) {
            $candidate = "${drive}:\$sub"
            if (Test-Path $candidate) { $roots.Add($candidate) }
        }
    }

    if ($env:USERPROFILE) {
        foreach ($sub in @("Qt", "Qt6")) {
            $candidate = Join-Path $env:USERPROFILE $sub
            if (Test-Path $candidate) { $roots.Add($candidate) }
        }
    }

    # Deduplicate while preserving order
    $seen = @{}
    $unique = New-Object System.Collections.Generic.List[string]
    foreach ($r in $roots) {
        try {
            $norm = (Resolve-Path $r -ErrorAction Stop).Path.TrimEnd('\')
        } catch {
            continue
        }
        $key = $norm.ToLowerInvariant()
        if (-not $seen.ContainsKey($key)) {
            $seen[$key] = $true
            $unique.Add($norm)
        }
    }
    return $unique.ToArray()
}

function Find-QtBin {
    param(
        [ValidateSet("msvc", "mingw", "static")]
        [string]$Kit = "msvc",
        [string]$ExplicitBin = "",
        [string]$QtVersion = ""
    )

    # 1. Explicit parameter
    if (-not [string]::IsNullOrWhiteSpace($ExplicitBin)) {
        $qmake = Join-Path $ExplicitBin "qmake.exe"
        if (-not (Test-Path $qmake)) {
            throw "qmake.exe not found in specified path: $ExplicitBin"
        }
        return (Resolve-Path $ExplicitBin).Path
    }

    # 2. Kit-specific environment variable
    $envVar = switch ($Kit) {
        "msvc"   { "EMBSTATION_QT_MSVC_BIN" }
        "mingw"  { "EMBSTATION_QT_MINGW_BIN" }
        "static" { "EMBSTATION_QT_STATIC_BIN" }
    }
    $envBin = [Environment]::GetEnvironmentVariable($envVar)
    if (-not [string]::IsNullOrWhiteSpace($envBin) -and (Test-Path (Join-Path $envBin "qmake.exe"))) {
        return (Resolve-Path $envBin).Path
    }

    # 3. Direct QTDIR\bin if it matches kit
    if ($env:QTDIR -and (Test-Path (Join-Path $env:QTDIR "bin\qmake.exe"))) {
        $dirName = (Split-Path $env:QTDIR -Leaf).ToLowerInvariant()
        $matchesKit = switch ($Kit) {
            "msvc"   { $dirName -match '^msvc.*_64$' -and $dirName -notmatch 'static' }
            "mingw"  { $dirName -match '^mingw.*_64$' -and $dirName -notmatch 'static' }
            "static" { $dirName -match 'static' }
        }
        if ($matchesKit) {
            $qVer = Get-QtVersionFromQmake (Join-Path $env:QTDIR "bin\qmake.exe")
            if ($qVer -and $qVer.StartsWith("6.") -and ([string]::IsNullOrWhiteSpace($QtVersion) -or $qVer -eq $QtVersion)) {
                return (Resolve-Path (Join-Path $env:QTDIR "bin")).Path
            }
        }
    }

    # 4. Scan Qt installation roots for Qt 6.x kits (prefer latest version)
    $kitRegex = switch ($Kit) {
        "msvc"   { '^msvc\d+_64$' }
        "mingw"  { '^mingw.*_64$' }
        "static" { '^msvc.*static$|^static$' }
    }

    $candidates = New-Object System.Collections.Generic.List[object]
    foreach ($root in (Get-QtSearchRoots)) {
        $verDirs = Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue |
                   Where-Object { $_.Name -match '^6\.\d+(\.\d+)?$' }
        foreach ($vd in $verDirs) {
            if (-not [string]::IsNullOrWhiteSpace($QtVersion) -and $vd.Name -ne $QtVersion) {
                continue
            }
            $kitDirs = Get-ChildItem -Path $vd.FullName -Directory -ErrorAction SilentlyContinue |
                       Where-Object { $_.Name -match $kitRegex }
            foreach ($kd in $kitDirs) {
                $binDir = Join-Path $kd.FullName "bin"
                $qmake = Join-Path $binDir "qmake.exe"
                if (Test-Path $qmake) {
                    $candidates.Add([pscustomobject]@{
                        Version = (ConvertTo-VersionSafe $vd.Name)
                        KitName = $kd.Name
                        BinDir  = $binDir
                    })
                }
            }
        }
    }

    if ($candidates.Count -gt 0) {
        $best = $candidates | Sort-Object -Property Version, KitName -Descending | Select-Object -First 1
        return $best.BinDir
    }

    # 5. Fallback: check qmake in PATH
    $qmakeCmd = Get-Command qmake -ErrorAction SilentlyContinue
    if ($qmakeCmd -and $qmakeCmd.Source) {
        $qVer = Get-QtVersionFromQmake $qmakeCmd.Source
        $qSpec = (& $qmakeCmd.Source -query QMAKE_SPEC 2>$null)
        $qStatic = (& $qmakeCmd.Source -query QT_INSTALL_BINS 2>$null)
        if ($qVer -and $qVer.StartsWith("6.") -and ([string]::IsNullOrWhiteSpace($QtVersion) -or $qVer -eq $QtVersion)) {
            $ok = switch ($Kit) {
                "msvc"   { ($qSpec -match 'msvc') -and ($qStatic -notmatch 'static') }
                "mingw"  { ($qSpec -match 'g\+\+') -and ($qStatic -notmatch 'static') }
                "static" { $qStatic -match 'static' }
            }
            if ($ok) {
                return (Split-Path $qmakeCmd.Source -Parent)
            }
        }
    }

    $hint = switch ($Kit) {
        "msvc"   { "Install Qt 6 MSVC 64-bit (e.g. C:\Qt\6.x.y\msvc2022_64) or pass -QtMsvcBin / set EMBSTATION_QT_MSVC_BIN." }
        "mingw"  { "Install Qt 6 MinGW 64-bit (e.g. C:\Qt\6.x.y\mingw_64) or pass -QtBin / set EMBSTATION_QT_MINGW_BIN." }
        "static" { "Run scripts\build-qt-static.ps1 first, or pass -QtStaticBin / set EMBSTATION_QT_STATIC_BIN." }
    }
    throw "Could not auto-detect Qt 6 ($Kit) kit. $hint"
}

function Find-QtSrcDir {
    param(
        [string]$ExplicitSrcDir = "",
        [string]$QtVersion = ""
    )

    if (-not [string]::IsNullOrWhiteSpace($ExplicitSrcDir)) {
        if (-not (Test-Path (Join-Path $ExplicitSrcDir "configure.bat"))) {
            throw "Qt source configure.bat not found at: $ExplicitSrcDir"
        }
        return (Resolve-Path $ExplicitSrcDir).Path
    }

    $candidates = New-Object System.Collections.Generic.List[object]
    foreach ($root in (Get-QtSearchRoots)) {
        $verDirs = Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue |
                   Where-Object { $_.Name -match '^6\.\d+(\.\d+)?$' }
        foreach ($vd in $verDirs) {
            if (-not [string]::IsNullOrWhiteSpace($QtVersion) -and $vd.Name -ne $QtVersion) {
                continue
            }
            $srcDir = Join-Path $vd.FullName "Src"
            if (Test-Path (Join-Path $srcDir "configure.bat")) {
                $candidates.Add([pscustomobject]@{
                    Version = (ConvertTo-VersionSafe $vd.Name)
                    SrcDir  = $srcDir
                })
            }
        }
    }

    if ($candidates.Count -gt 0) {
        return ($candidates | Sort-Object -Property Version -Descending | Select-Object -First 1).SrcDir
    }

    throw "Could not auto-detect Qt 6 source directory (Src\configure.bat). Install Qt Sources via MaintenanceTool or pass -QtSrcDir."
}

function Find-VsVarsBat {
    param([string]$ExplicitVsVarsBat = "")

    if (-not [string]::IsNullOrWhiteSpace($ExplicitVsVarsBat)) {
        if (-not (Test-Path $ExplicitVsVarsBat)) {
            throw "Visual Studio vcvars64.bat not found at: $ExplicitVsVarsBat"
        }
        return (Resolve-Path $ExplicitVsVarsBat).Path
    }

    if ($env:EMBSTATION_VSVARS_BAT -and (Test-Path $env:EMBSTATION_VSVARS_BAT)) {
        return (Resolve-Path $env:EMBSTATION_VSVARS_BAT).Path
    }

    # 1. Use official vswhere.exe (handles VS 2019 / 2022 / 2026+, Community/Pro/Enterprise/BuildTools, custom drives)
    $vswherePaths = @(
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe",
        "${env:ProgramFiles}\Microsoft Visual Studio\Installer\vswhere.exe"
    )
    foreach ($vswhere in $vswherePaths) {
        if (Test-Path $vswhere) {
            $installPaths = @(& $vswhere -all -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -sort -property installationPath 2>$null)
            foreach ($inst in $installPaths) {
                if ([string]::IsNullOrWhiteSpace($inst)) { continue }
                $bat = Join-Path $inst.Trim() "VC\Auxiliary\Build\vcvars64.bat"
                if (Test-Path $bat) {
                    return $bat
                }
            }
        }
    }

    # 2. Fallback scan of standard Visual Studio installation roots
    foreach ($base in @("${env:ProgramFiles}\Microsoft Visual Studio", "${env:ProgramFiles(x86)}\Microsoft Visual Studio")) {
        if (-not (Test-Path $base)) { continue }
        $found = Get-ChildItem -Path $base -Directory -ErrorAction SilentlyContinue |
                 Sort-Object Name -Descending |
                 ForEach-Object {
                     Get-ChildItem -Path $_.FullName -Directory -ErrorAction SilentlyContinue |
                     ForEach-Object { Join-Path $_.FullName "VC\Auxiliary\Build\vcvars64.bat" }
                 } |
                 Where-Object { Test-Path $_ } |
                 Select-Object -First 1
        if ($found) { return $found }
    }

    throw "Could not auto-detect Visual Studio C++ x64 toolchain (vcvars64.bat). Install Visual Studio C++ Desktop Development / Build Tools or pass -VsVarsBat."
}

function Find-MsvcCrtDir {
    param([Parameter(Mandatory = $true)][string]$VsVarsBat)

    # Derive VS root from <VsRoot>\VC\Auxiliary\Build\vcvars64.bat
    $vcRoot = Split-Path (Split-Path (Split-Path $VsVarsBat -Parent) -Parent) -Parent
    $redistRoot = Join-Path $vcRoot "Redist\MSVC"
    if (-not (Test-Path $redistRoot)) {
        return $null
    }

    $crtDirs = Get-ChildItem -Path $redistRoot -Recurse -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue |
               Where-Object {
                   $_.FullName -match '\\x64\\Microsoft\.VC\d+\.CRT$' -and
                   $_.FullName -notmatch '\\onecore\\'
               }

    if (-not $crtDirs) { return $null }

    $ranked = foreach ($d in $crtDirs) {
        $verText = if ($d.FullName -match 'MSVC\\(\d+\.\d+\.\d+)') { $Matches[1] } else { "0.0.0" }
        [pscustomobject]@{
            Version = (ConvertTo-VersionSafe $verText)
            Path    = $d.FullName
        }
    }

    return ($ranked | Sort-Object -Property Version -Descending | Select-Object -First 1).Path
}

function Find-MsvcMakeTool {
    param([string]$QtBin = "")

    $jomCmd = Get-Command jom.exe -ErrorAction SilentlyContinue
    if ($jomCmd -and $jomCmd.Source) {
        return [pscustomobject]@{ Name = "jom"; Path = $jomCmd.Source }
    }

    $searchRoots = New-Object System.Collections.Generic.List[string]
    if (-not [string]::IsNullOrWhiteSpace($QtBin)) {
        # <QtRoot>\<ver>\<kit>\bin -> <QtRoot>
        $p1 = Split-Path $QtBin -Parent
        $p2 = if ($p1) { Split-Path $p1 -Parent } else { $null }
        $p3 = if ($p2) { Split-Path $p2 -Parent } else { $null }
        if ($p3 -and (Test-Path $p3)) { $searchRoots.Add($p3) }
    }
    foreach ($r in (Get-QtSearchRoots)) { $searchRoots.Add($r) }

    foreach ($root in $searchRoots) {
        $jom = Join-Path $root "Tools\QtCreator\bin\jom\jom.exe"
        if (Test-Path $jom) {
            return [pscustomobject]@{ Name = "jom"; Path = $jom }
        }
    }

    return [pscustomobject]@{ Name = "nmake"; Path = "nmake" }
}

function Find-MinGwToolsBin {
    param([string]$QtBin = "")

    $searchRoots = New-Object System.Collections.Generic.List[string]
    if (-not [string]::IsNullOrWhiteSpace($QtBin)) {
        $p1 = Split-Path $QtBin -Parent
        $p2 = if ($p1) { Split-Path $p1 -Parent } else { $null }
        $p3 = if ($p2) { Split-Path $p2 -Parent } else { $null }
        if ($p3 -and (Test-Path $p3)) { $searchRoots.Add($p3) }
    }
    foreach ($r in (Get-QtSearchRoots)) { $searchRoots.Add($r) }

    foreach ($root in $searchRoots) {
        $toolsDir = Join-Path $root "Tools"
        if (-not (Test-Path $toolsDir)) { continue }
        $mingwDir = Get-ChildItem -Path $toolsDir -Directory -Filter "mingw*_64" -ErrorAction SilentlyContinue |
                    Sort-Object Name -Descending |
                    Where-Object { Test-Path (Join-Path $_.FullName "bin\mingw32-make.exe") } |
                    Select-Object -First 1
        if ($mingwDir) {
            return (Join-Path $mingwDir.FullName "bin")
        }
    }

    $makeCmd = Get-Command mingw32-make.exe -ErrorAction SilentlyContinue
    if ($makeCmd -and $makeCmd.Source) {
        return (Split-Path $makeCmd.Source -Parent)
    }

    throw "Could not auto-detect MinGW toolchain (mingw32-make.exe). Install MinGW via Qt MaintenanceTool or add it to PATH."
}

function Find-ToolBinDir {
    param(
        [Parameter(Mandatory = $true)][string]$ExeName,
        [string]$ExplicitDir = "",
        [string[]]$QtRelativeCandidates = @(),
        [string]$VsVarsBat = ""
    )

    if (-not [string]::IsNullOrWhiteSpace($ExplicitDir)) {
        if (-not (Test-Path (Join-Path $ExplicitDir $ExeName))) {
            throw "$ExeName not found in specified directory: $ExplicitDir"
        }
        return (Resolve-Path $ExplicitDir).Path
    }

    $cmd = Get-Command $ExeName -ErrorAction SilentlyContinue
    if ($cmd -and $cmd.Source) {
        return (Split-Path $cmd.Source -Parent)
    }

    foreach ($root in (Get-QtSearchRoots)) {
        foreach ($rel in $QtRelativeCandidates) {
            $dir = Join-Path $root $rel
            if (Test-Path (Join-Path $dir $ExeName)) {
                return $dir
            }
        }
    }

    if (-not [string]::IsNullOrWhiteSpace($VsVarsBat) -and (Test-Path $VsVarsBat)) {
        $vsRoot = Split-Path (Split-Path (Split-Path (Split-Path $VsVarsBat -Parent) -Parent) -Parent) -Parent
        $vsCmakeRoot = Join-Path $vsRoot "Common7\IDE\CommonExtensions\Microsoft\CMake"
        if (Test-Path $vsCmakeRoot) {
            $found = Get-ChildItem -Path $vsCmakeRoot -Recurse -File -Filter $ExeName -ErrorAction SilentlyContinue |
                     Select-Object -First 1
            if ($found) {
                return $found.DirectoryName
            }
        }
    }

    throw "Could not auto-detect $ExeName. Add it to PATH or pass its directory explicitly."
}

function Get-PreferredQtInfo {
    param([string]$QtVersion = "")

    $roots = @(Get-QtSearchRoots)
    $preferredRoot = if ($roots.Count -gt 0) { $roots[0] } else { "C:\Qt" }

    if (-not [string]::IsNullOrWhiteSpace($QtVersion)) {
        return [pscustomobject]@{
            Root    = $preferredRoot
            Version = $QtVersion
        }
    }

    $candidates = New-Object System.Collections.Generic.List[object]
    foreach ($root in $roots) {
        $verDirs = Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue |
                   Where-Object { $_.Name -match '^6\.\d+\.\d+$' }
        foreach ($vd in $verDirs) {
            $candidates.Add([pscustomobject]@{
                Root    = $root
                Version = $vd.Name
                Parsed  = (ConvertTo-VersionSafe $vd.Name)
            })
        }
    }

    if ($candidates.Count -gt 0) {
        $best = $candidates | Sort-Object -Property Parsed -Descending | Select-Object -First 1
        return [pscustomobject]@{
            Root    = $best.Root
            Version = $best.Version
        }
    }

    return [pscustomobject]@{
        Root    = $preferredRoot
        Version = "6.9.0"
    }
}

function Write-ExeSha256File {
    param(
        [Parameter(Mandatory = $true)][string]$ExePath,
        [Parameter(Mandatory = $true)][string]$ShaFilePath
    )
    $hash = (Get-FileHash -Path $ExePath -Algorithm SHA256).Hash
    $name = Split-Path -Path $ExePath -Leaf
    "$hash  $name`n" | Out-File -FilePath $ShaFilePath -Encoding ascii -NoNewline
    return $hash
}
