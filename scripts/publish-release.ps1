<#
.SYNOPSIS
  Configure EmbStation GitHub repository SEO metadata (Description + Topics)
  and publish a GitHub Release with the standalone static EmbStation.exe attached.

.DESCRIPTION
  Requires GitHub CLI (`gh`) authenticated via `gh auth login`.
  Reads the version automatically from EmbStation/src/app/AppVersion.h unless -Tag is specified.

.EXAMPLE
  .\scripts\publish-release.ps1 -MetadataOnly
  .\scripts\publish-release.ps1
  .\scripts\publish-release.ps1 -Tag v4.7.4 -DryRun
#>
[CmdletBinding()]
param(
    [string]$Repo = "iuysyskkkk/EmbStation",
    [string]$Tag = "",
    [switch]$MetadataOnly,
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path

# 1. Verify gh CLI & authentication
$ghCmd = Get-Command gh -ErrorAction SilentlyContinue
if (-not $ghCmd) {
    throw "GitHub CLI (gh) not found. Install via: winget install GitHub.cli"
}
if (-not $DryRun) {
    & gh auth status 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "GitHub CLI is not authenticated. Run 'gh auth login' first, then re-run this script."
    }
}

# 2. Resolve version tag from AppVersion.h
if (-not $Tag) {
    $verFile = Join-Path $RepoRoot "EmbStation\src\app\AppVersion.h"
    $content = Get-Content $verFile -Raw
    if ($content -match 'kAppVersion\s*=\s*"([^"]+)"') {
        $Tag = "v$($Matches[1])"
    } else {
        throw "Could not parse kAppVersion from $verFile"
    }
}

$Description = "All-in-one Windows embedded workbench: BLE GATT debugger, Serial & J-Link RTT console, 60 FPS GPU Wave Scope, SSH/SFTP, BIN/HEX/S19 Firmware Diff & Patcher, Crypto Lab, EN/ZH i18n, and built-in AI MCP server (37 tools)."

$Topics = @(
    "embedded",
    "mcu",
    "ble",
    "gatt",
    "serial",
    "uart",
    "jlink",
    "rtt",
    "wave",
    "plot",
    "scope",
    "oscilloscope",
    "firmware",
    "hex",
    "diff",
    "ssh",
    "sftp",
    "crc",
    "crypto",
    "mcp"
)

Write-Host "==> Configuring GitHub About metadata for $Repo" -ForegroundColor Cyan
Write-Host "    Description: $Description"
Write-Host "    Topics ($($Topics.Count)): $($Topics -join ', ')"

if (-not $DryRun) {
    & gh repo edit $Repo --description $Description
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to update repository description."
    }
    $topicPayload = (@{ names = $Topics } | ConvertTo-Json -Compress)
    $topicPayload | & gh api --method PUT "repos/$Repo/topics" --input - | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to replace repository topics."
    }
    Write-Host "    Repository metadata updated." -ForegroundColor Green
}

if ($MetadataOnly) {
    Write-Host "==> Done (-MetadataOnly)." -ForegroundColor Green
    exit 0
}

# 3. Verify static binary & checksums
$ExePath = Join-Path $RepoRoot "releases\static\EmbStation.exe"
$ShaPath = Join-Path $RepoRoot "releases\static\SHA256SUMS.txt"
if (-not (Test-Path $ExePath)) { throw "Missing static executable: $ExePath" }
if (-not (Test-Path $ShaPath)) { throw "Missing checksum file: $ShaPath" }

$ShaLine = (Get-Content $ShaPath -First 1).Trim()
$SizeMB = [math]::Round((Get-Item $ExePath).Length / 1MB, 2)

$Notes = @"
## EmbStation $Tag — All-in-One Windows Embedded Workbench

Zero-install standalone static executable (~$SizeMB MB, zero Qt/MSVC DLL dependencies on Windows 10/11 x64).

### Highlights
- **Bluetooth LE Debugger**: Native WinRT Active Scanner (ADV_IND + SCAN_RSP + 0xFF Manufacturer Data / iBeacon), full GATT client, SMP Bonding (`Bonded` tab), live Link Parameters (ATT MTU / Connection Interval / PHY), and uncached `Refresh GATT`.
- **Serial & Native J-Link RTT Console**: High-throughput UART/USB-CDC with COM hardware descriptions & hotplug monitoring + native SEGGER `JLink_x64.dll` RTT (runtime MCU catalog, multi-profile history, live Up/Down channels, Ozone/GDBServer coexistence).
- **Standalone SSH Terminal & SFTP Browser**: Interactive OpenSSH terminal + remote file tree with drag-and-drop upload and OS drag-out download.
- **Wave Scope (60 FPS GPU Multi-Stream Plotter)**: 8 data sources (Serial, Native RTT, TCP, UDP, USB HID, USB Bulk, Local Feeder, Motor FOC Sim), Analog + Logic cursors, Radix-2 FFT, `.embcap` auto-save & offline replay, and pluggable JSON / C-ABI native DLL codecs.
- **MCU Firmware Diff & Hex Patcher (BIN / HEX / S19)**: Cross-format address-aligned diff, 1B/2B/4B + LE/BE switching, inline byte editing, Row/Block/All bidirectional sync (`A -> B` / `B -> A`) with Undo, and lossless save.
- **Protocol Lab & Crypto Lab**: Real-time CRC16/CRC32/Sum8/XOR8, LE/BE decoders, AES-128/192/256, AES-CMAC, SM4, XXTEA, MD5/SHA/SHA3/BLAKE2b + HMAC with file byte-range hashing.
- **Built-in Local AI MCP Server (37 Tools)**: Auto-starts in safe Read-Only mode (`AI · RO`) on `127.0.0.1` with Bearer token & automatic port fallback, `--mcp-stdio` bridge, Read/Write safety switch, and live audit log for Claude Code, Cursor, Antigravity, and Codex.
- **Bilingual EN / 简体中文 Language Packs**: Instant zero-restart hot-switch (`EN` / `中` in top bar) with extensible external JSON packs (`i18n/*.json`).

### Verification
- **SHA-256**: ``$ShaLine``
"@

$NotesFile = Join-Path $env:TEMP "embstation-release-$Tag.md"
Set-Content -Path $NotesFile -Value $Notes -Encoding UTF8

Write-Host "==> Publishing GitHub Release $Tag ($SizeMB MB)..." -ForegroundColor Cyan
if ($DryRun) {
    Write-Host "    [DryRun] Would run: gh release create $Tag `"$ExePath`" `"$ShaPath`" --repo $Repo --title `"EmbStation $Tag`" --notes-file `"$NotesFile`""
    exit 0
}

# Check if release already exists (PS 5.1 treats stderr from native commands as terminating under Stop)
$prevEap = $ErrorActionPreference
$ErrorActionPreference = "Continue"
& gh release view $Tag --repo $Repo 2>&1 | Out-Null
$releaseExists = ($LASTEXITCODE -eq 0)
$ErrorActionPreference = $prevEap

if ($releaseExists) {
    Write-Host "    Release $Tag already exists — updating notes and uploading assets (--clobber)..." -ForegroundColor Yellow
    & gh release edit $Tag --repo $Repo --title "EmbStation $Tag" --notes-file $NotesFile
    if ($LASTEXITCODE -ne 0) { throw "gh release edit failed." }
    & gh release upload $Tag $ExePath $ShaPath --repo $Repo --clobber
    if ($LASTEXITCODE -ne 0) { throw "gh release upload failed." }
} else {
    & gh release create $Tag $ExePath $ShaPath --repo $Repo --title "EmbStation $Tag" --notes-file $NotesFile --latest
    if ($LASTEXITCODE -ne 0) { throw "gh release create failed." }
}

Remove-Item $NotesFile -Force -ErrorAction SilentlyContinue
Write-Host "==> Release $Tag published successfully: https://github.com/$Repo/releases/tag/$Tag" -ForegroundColor Green
