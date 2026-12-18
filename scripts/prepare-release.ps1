param(
    [Parameter(Mandatory = $true)]
    [string]$Version,
    [string]$StaticExePath = "releases\static\EmbStation.exe",
    [string]$BuildInfo = "",
    [switch]$PublishGitHub
)

$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common-env.ps1")

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Tag      = if ($Version.StartsWith("v")) { $Version } else { "v$Version" }
$SrcExe   = Resolve-RepoPath -RepoRoot $RepoRoot -Path $StaticExePath

if (-not (Test-Path $SrcExe)) {
    throw "Static executable not found at $SrcExe. Run scripts\build-app-static.ps1 first."
}

if ([string]::IsNullOrWhiteSpace($BuildInfo)) {
    $detectedVer = $null
    try {
        $staticBin = Find-QtBin -Kit "static"
        $detectedVer = Get-QtVersionFromQmake (Join-Path $staticBin "qmake.exe")
    } catch {}
    $qtLabel = if ($detectedVer) { "Qt $detectedVer" } else { "Qt 6" }
    $BuildInfo = "Built with $qtLabel Static MSVC 64-bit (``-static -static-runtime``)."
}

$ReleaseDir = Join-Path $RepoRoot "dist\release-$Tag"
if (Test-Path $ReleaseDir) { Remove-Item -Recurse -Force $ReleaseDir }
New-Item -ItemType Directory -Force -Path $ReleaseDir | Out-Null

$AssetName = "EmbStation-$Tag-win64-static.exe"
$AssetPath = Join-Path $ReleaseDir $AssetName
Copy-Item $SrcExe $AssetPath -Force

$Hash    = (Get-FileHash $AssetPath -Algorithm SHA256).Hash
$SizeMb  = [math]::Round(((Get-Item $AssetPath).Length / 1MB), 2)
$ShaPath = Join-Path $ReleaseDir "SHA256SUMS.txt"
"$Hash  $AssetName" | Out-File -FilePath $ShaPath -Encoding ascii -NoNewline

$NotesPath = Join-Path $ReleaseDir "RELEASE_NOTES.md"
@"
# EmbStation $Tag (Embedded Workstation)

Single-file standalone Windows x64 executable — **zero Qt or MSVC runtime DLLs required**. Just download and run on Windows 10 / 11 (x64).

## Included Tools
- **Bluetooth LE (`Ctrl+1`)**: WinRT BLE GATT Scanner & Inspector, Adv Data/UUID & RSSI slider filtering, CCCD Subscribe, collapsible side-by-side Session Log.
- **Serial Port (`Ctrl+2`)**: High-throughput UART / USB-CDC console, CRC/Checksum auto-append, streaming capture, Quick Send, one-click TXT/CSV/JSON export.
- **Wave Scope (`Ctrl+3`)**: Real-time multi-source plotter (`UART/USB-CDC`, `J-Link RTT / OpenOCD TCP`, `UDP`, `Motor FOC Sim`), `CSV/Key:Val` + `JustFloat` + `EmbFrame(CRC16)`, `Ctrl+Wheel` X-zoom / `Shift+Wheel` Y-zoom, drag-and-drop channel grouping, custom parameter commands & JSON profiles.
- **Protocol Lab (`Ctrl+4`)**: HEX/ASCII, CRC16-Modbus/CCITT, CRC32, Sum8, XOR8, Little/Big-Endian inspector.
- **Firmware Diff (`Ctrl+5`)**: Cross-format MCU BIN / Intel HEX / Motorola S19 address-level comparator with drag-and-drop.
- **Crypto Lab (`Ctrl+6`)**: AES-128/192/256 (ECB/CBC/CTR), AES-CMAC, SM4, XXTEA, Hash & HMAC, Base64/HEX — with file drag-and-drop & byte-range slicing.

## Download & Integrity
| Asset | Size | SHA-256 |
| :--- | ---: | :--- |
| ``$AssetName`` | $SizeMb MB | ``$Hash`` |

> $BuildInfo
"@ | Out-File -FilePath $NotesPath -Encoding utf8

Write-Host "Release bundle staged in: $ReleaseDir"
Write-Host "  - $AssetName ($SizeMb MB)"
Write-Host "  - SHA256SUMS.txt ($Hash)"
Write-Host "  - RELEASE_NOTES.md"

if ($PublishGitHub) {
    $ghCmd = Get-Command gh -ErrorAction SilentlyContinue
    if (-not $ghCmd) {
        throw "GitHub CLI (gh) not found. Install via 'winget install GitHub.cli' or upload assets manually on GitHub Releases."
    }
    & gh release create $Tag $AssetPath $ShaPath --title "EmbStation $Tag" --notes-file $NotesPath
    if ($LASTEXITCODE -ne 0) { throw "gh release create failed with exit code $LASTEXITCODE" }
    Write-Host "Published GitHub Release $Tag successfully!"
}
