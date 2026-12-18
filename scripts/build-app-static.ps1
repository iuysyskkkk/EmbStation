param(
    [string]$QtStaticBin = "",
    [string]$QtVersion = "",
    [string]$VsVarsBat = "",
    [string]$OutDir = "releases\static",
    [switch]$AutoBuildQt,
    [switch]$KeepBuildDir
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common-env.ps1")

$RepoRoot   = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$ProFile    = Join-Path $RepoRoot "EmbStation\EmbStation.pro"
$BuildDir   = Join-Path $RepoRoot "build-static-msvc"
$FullOutDir = Resolve-RepoPath -RepoRoot $RepoRoot -Path $OutDir

try {
    $QtStaticBin = Find-QtBin -Kit "static" -ExplicitBin $QtStaticBin -QtVersion $QtVersion
} catch {
    if ($AutoBuildQt) {
        Write-Host "Static Qt 6 kit not found; invoking scripts\build-qt-static.ps1 first..."
        & (Join-Path $PSScriptRoot "build-qt-static.ps1") -QtVersion $QtVersion -VsVarsBat $VsVarsBat
        $QtStaticBin = Find-QtBin -Kit "static" -QtVersion $QtVersion
    } else {
        throw
    }
}

$VsVarsBat     = Find-VsVarsBat -ExplicitVsVarsBat $VsVarsBat
$MakeTool      = Find-MsvcMakeTool -QtBin $QtStaticBin
$DetectedQtVer = Get-QtVersionFromQmake (Join-Path $QtStaticBin "qmake.exe")

Write-Host "=== EmbStation Static Single-EXE Build ==="
Write-Host "  Qt Static Bin : $QtStaticBin (Qt $DetectedQtVer)"
Write-Host "  VS Env Bat    : $VsVarsBat"
Write-Host "  Make Tool     : $($MakeTool.Name) ($($MakeTool.Path))"
Write-Host "  Output Dir    : $FullOutDir"

Write-Host "[1/3] Configuring & building single-EXE static EmbStation..."
if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

$makeCmd = if ($MakeTool.Name -eq "jom") {
    "`"$($MakeTool.Path)`" /NOLOGO -f Makefile.Release"
} else {
    "nmake /NOLOGO release"
}

cmd /c "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && `"$QtStaticBin\qmake.exe`" `"$ProFile`" CONFIG+=static && $makeCmd"
if ($LASTEXITCODE -ne 0) { throw "Static app build failed with exit code $LASTEXITCODE" }

Write-Host "[2/3] Staging static executable & SHA256SUMS.txt in $FullOutDir..."
New-Item -ItemType Directory -Force -Path $FullOutDir | Out-Null

$targetExe = Join-Path $FullOutDir "EmbStation.exe"
Copy-Item (Join-Path $BuildDir "release\EmbStation.exe") $targetExe -Force
$shaFile = Join-Path $FullOutDir "SHA256SUMS.txt"
$hash = Write-ExeSha256File -ExePath $targetExe -ShaFilePath $shaFile

# Verify DLL dependencies using dumpbin (should have zero Qt6*.dll or vcruntime/msvcp DLLs)
Write-Host "[Verify] Checking DLL imports of $targetExe..."
$depOutput = cmd /c "`"$VsVarsBat`" > nul && dumpbin /nologo /dependents `"$targetExe`"" 2>$null
if ($LASTEXITCODE -eq 0 -and $depOutput) {
    $dlls = @($depOutput | Where-Object { $_ -match '^\s+\S+\.dll\s*$' } | ForEach-Object { $_.Trim() })
    $badDlls = @($dlls | Where-Object { $_ -match '^(Qt6|VCRUNTIME|MSVCP|CONCRT)' })
    Write-Host "  Linked DLLs ($($dlls.Count)): $($dlls -join ', ')"
    if ($badDlls.Count -gt 0) {
        Write-Warning "Non-system runtime DLLs detected: $($badDlls -join ', ')"
    } else {
        Write-Host "  Verified: Zero Qt / MSVC runtime DLL dependencies (100% standalone)."
    }
}

if (-not $KeepBuildDir) {
    Write-Host "[3/3] Cleaning temporary build dir..."
    Remove-Item -Recurse -Force $BuildDir
} else {
    Write-Host "[3/3] Keeping temporary build dir: $BuildDir"
}

$sizeMb = [math]::Round(((Get-Item $targetExe).Length / 1MB), 2)
Write-Host "Done! Single-file static executable ready at: $targetExe ($sizeMb MB)"
Write-Host "SHA-256: $hash (saved to $shaFile)"
