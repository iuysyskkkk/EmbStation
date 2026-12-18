param(
    [ValidateSet("auto", "msvc", "mingw", "static")]
    [string]$Kit = "auto",
    [ValidateSet("release", "debug")]
    [string]$Config = "release",
    [string]$QtBin = "",
    [string]$QtVersion = "",
    [string]$VsVarsBat = "",
    [string]$BuildDir = "",
    [switch]$Clean,
    [switch]$Test,
    [switch]$TestOnly,
    [switch]$Run
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common-env.ps1")

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$AppPro   = Join-Path $RepoRoot "EmbStation\EmbStation.pro"
$TestPro  = Join-Path $RepoRoot "tests\unit\unit_tests.pro"

# Resolve kit
$SelectedKit = $Kit
$ResolvedQtBin = ""
$ResolvedVsVars = ""
$ResolvedMinGwBin = ""

if ($SelectedKit -eq "auto") {
    $msvcReady = $false
    try {
        $ResolvedQtBin  = Find-QtBin -Kit "msvc" -ExplicitBin $QtBin -QtVersion $QtVersion
        $ResolvedVsVars = Find-VsVarsBat -ExplicitVsVarsBat $VsVarsBat
        $SelectedKit    = "msvc"
        $msvcReady      = $true
    } catch {
        $msvcReady = $false
    }

    if (-not $msvcReady) {
        try {
            $ResolvedQtBin    = Find-QtBin -Kit "mingw" -ExplicitBin $QtBin -QtVersion $QtVersion
            $ResolvedMinGwBin = Find-MinGwToolsBin -QtBin $ResolvedQtBin
            $SelectedKit      = "mingw"
            Write-Warning "MSVC toolchain or Qt MSVC kit not found; falling back to MinGW (note: Windows WinRT BLE requires MSVC)."
        } catch {
            throw "Could not find a usable Qt 6 toolchain (neither MSVC nor MinGW). Install Qt 6 + MSVC/MinGW or pass -QtBin."
        }
    }
} elseif ($SelectedKit -eq "msvc" -or $SelectedKit -eq "static") {
    $ResolvedQtBin  = Find-QtBin -Kit $SelectedKit -ExplicitBin $QtBin -QtVersion $QtVersion
    $ResolvedVsVars = Find-VsVarsBat -ExplicitVsVarsBat $VsVarsBat
} else {
    $ResolvedQtBin    = Find-QtBin -Kit "mingw" -ExplicitBin $QtBin -QtVersion $QtVersion
    $ResolvedMinGwBin = Find-MinGwToolsBin -QtBin $ResolvedQtBin
}

if ($SelectedKit -eq "static" -and $Config -eq "debug") {
    Write-Warning "Static Qt kit is built in release mode; switching Config to release."
    $Config = "release"
}

$DetectedQtVer = Get-QtVersionFromQmake (Join-Path $ResolvedQtBin "qmake.exe")
$IsMsvcBased   = ($SelectedKit -eq "msvc" -or $SelectedKit -eq "static")
$MakeTool      = if ($IsMsvcBased) { Find-MsvcMakeTool -QtBin $ResolvedQtBin } else { $null }

$AppBuildDir  = if (-not [string]::IsNullOrWhiteSpace($BuildDir)) {
    Resolve-RepoPath -RepoRoot $RepoRoot -Path $BuildDir
} else {
    Join-Path $RepoRoot "build-$SelectedKit"
}
$TestBuildDir = Join-Path $RepoRoot "build-tests-$SelectedKit"

Write-Host "=== EmbStation Build Environment ==="
Write-Host "  Kit         : $SelectedKit ($Config)"
Write-Host "  Qt Bin      : $ResolvedQtBin (Qt $DetectedQtVer)"
if ($IsMsvcBased) {
    Write-Host "  VS Env Bat  : $ResolvedVsVars"
    Write-Host "  Make Tool   : $($MakeTool.Name)"
} else {
    Write-Host "  MinGW Bin   : $ResolvedMinGwBin"
}

function Invoke-QtProjectBuild {
    param(
        [string]$ProjectFile,
        [string]$OutBuildDir
    )

    if ($Clean -and (Test-Path $OutBuildDir)) {
        Remove-Item -Recurse -Force $OutBuildDir
    }
    New-Item -ItemType Directory -Force -Path $OutBuildDir | Out-Null

    $makefileName = if ($Config -eq "debug") { "Makefile.Debug" } else { "Makefile.Release" }
    $jobs = [Math]::Max(1, [Environment]::ProcessorCount)
    $extraQmakeArgs = if ($SelectedKit -eq "static") { "CONFIG+=static" } else { "" }

    if ($IsMsvcBased) {
        $makeCmd = if ($MakeTool.Name -eq "jom") {
            "`"$($MakeTool.Path)`" /NOLOGO -f $makefileName"
        } else {
            "nmake /NOLOGO $Config"
        }
        cmd /c "`"$ResolvedVsVars`" > nul && cd /d `"$OutBuildDir`" && `"$ResolvedQtBin\qmake.exe`" `"$ProjectFile`" $extraQmakeArgs && $makeCmd"
        if ($LASTEXITCODE -ne 0) { throw "MSVC build failed for $ProjectFile (exit code $LASTEXITCODE)" }
    } else {
        $origPath = $env:PATH
        try {
            $env:PATH = "$ResolvedQtBin;$ResolvedMinGwBin;" + $origPath
            Push-Location $OutBuildDir
            & (Join-Path $ResolvedQtBin "qmake.exe") $ProjectFile -spec win32-g++
            if ($LASTEXITCODE -ne 0) { throw "qmake failed for $ProjectFile (exit code $LASTEXITCODE)" }
            & (Join-Path $ResolvedMinGwBin "mingw32-make.exe") -f $makefileName "-j$jobs"
            if ($LASTEXITCODE -ne 0) { throw "mingw32-make failed for $ProjectFile (exit code $LASTEXITCODE)" }
        } finally {
            Pop-Location
            $env:PATH = $origPath
        }
    }
}

$AppExe = Join-Path $AppBuildDir "$Config\EmbStation.exe"

if (-not $TestOnly) {
    Write-Host "[Build] Building EmbStation ($SelectedKit / $Config)..."
    Invoke-QtProjectBuild -ProjectFile $AppPro -OutBuildDir $AppBuildDir
    Write-Host "Built executable: $AppExe"

    if ($SelectedKit -eq "static") {
        $staticReleaseDir = Join-Path $RepoRoot "releases\static"
        New-Item -ItemType Directory -Force -Path $staticReleaseDir | Out-Null
        $stagedExe = Join-Path $staticReleaseDir "EmbStation.exe"
        Copy-Item $AppExe $stagedExe -Force
        $hash = Write-ExeSha256File -ExePath $stagedExe -ShaFilePath (Join-Path $staticReleaseDir "SHA256SUMS.txt")
        $sizeMb = [math]::Round(((Get-Item $stagedExe).Length / 1MB), 2)
        Write-Host "Updated static release: $stagedExe ($sizeMb MB, SHA-256: $hash)"
    }
}

if ($Test -or $TestOnly) {
    Write-Host "[Test] Building unit tests ($SelectedKit / $Config)..."
    Invoke-QtProjectBuild -ProjectFile $TestPro -OutBuildDir $TestBuildDir

    $TestExe = Join-Path $TestBuildDir "$Config\tst_workbench.exe"
    $TestLog = Join-Path $TestBuildDir "test-results.txt"
    Write-Host "[Test] Running $TestExe..."
    $origPath = $env:PATH
    try {
        if ($SelectedKit -ne "static") {
            $runtimePaths = @($ResolvedQtBin)
            if ($SelectedKit -eq "mingw") { $runtimePaths += $ResolvedMinGwBin }
            $env:PATH = ($runtimePaths -join ";") + ";" + $origPath
        }
        if (Test-Path $TestLog) { Remove-Item -Force $TestLog }
        & $TestExe -o "$TestLog,txt"
        $testExit = $LASTEXITCODE
        if (Test-Path $TestLog) {
            Get-Content $TestLog | ForEach-Object { Write-Host $_ }
        }
        if ($testExit -ne 0) { throw "Unit tests failed with exit code $testExit" }
    } finally {
        $env:PATH = $origPath
    }
}

if ($Run) {
    $launchExe = if ($SelectedKit -eq "static") { Join-Path $RepoRoot "releases\static\EmbStation.exe" } else { $AppExe }
    if (-not (Test-Path $launchExe)) {
        throw "Executable not found at $launchExe. Build without -TestOnly first."
    }
    Write-Host "[Run] Launching $launchExe..."
    $origPath = $env:PATH
    try {
        if ($SelectedKit -ne "static") {
            $runtimePaths = @($ResolvedQtBin)
            if ($SelectedKit -eq "mingw") { $runtimePaths += $ResolvedMinGwBin }
            $env:PATH = ($runtimePaths -join ";") + ";" + $origPath
        }
        Start-Process -FilePath $launchExe
    } finally {
        $env:PATH = $origPath
    }
}
