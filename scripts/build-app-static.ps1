param(
    [string]$QtStaticBin = "C:\Qt6\6.9.0\msvc2022_64_static\bin",
    [string]$VsVarsBat = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
    [string]$OutDir = "dist\EmbStation-static"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
$ProFile = Join-Path $RepoRoot "EmbStation\EmbStation.pro"
$BuildDir = Join-Path $RepoRoot "build-static-msvc"
$FullOutDir = Join-Path $RepoRoot $OutDir

if (-not (Test-Path (Join-Path $QtStaticBin "qmake.exe"))) {
    throw "Static Qt qmake not found at $QtStaticBin. Run scripts\build-qt-static.ps1 first."
}
if (-not (Test-Path $VsVarsBat)) {
    throw "Visual Studio vcvars64.bat not found at $VsVarsBat"
}

Write-Host "[1/3] Configuring & building single-EXE static EmbStation..."
if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

cmd /c "`"$VsVarsBat`" > nul && cd /d `"$BuildDir`" && `"$QtStaticBin\qmake.exe`" `"$ProFile`" CONFIG+=static && nmake /NOLOGO release"
if ($LASTEXITCODE -ne 0) { throw "Static app build failed with exit code $LASTEXITCODE" }

Write-Host "[2/3] Copying single EXE to $FullOutDir..."
if (Test-Path $FullOutDir) { Remove-Item -Recurse -Force $FullOutDir }
New-Item -ItemType Directory -Force -Path $FullOutDir | Out-Null

$targetExe = Join-Path $FullOutDir "EmbStation.exe"
Copy-Item (Join-Path $BuildDir "release\EmbStation.exe") $targetExe

Write-Host "[3/3] Cleaning temporary build dir..."
Remove-Item -Recurse -Force $BuildDir

$sizeMb = [math]::Round(((Get-Item $targetExe).Length / 1MB), 2)
Write-Host "Done! Single-file static executable ready at: $targetExe ($sizeMb MB)"
