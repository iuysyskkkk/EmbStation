<#
.SYNOPSIS
    Zero-config CLI helper for invoking a running EmbStation local MCP server.
    Automatically discovers endpoint & Bearer token from %LOCALAPPDATA%\EmbStation\mcp.json.
#>
[CmdletBinding()]
param(
    [switch]$Health,
    [switch]$ListTools,
    [switch]$ListResources,
    [string]$ResourceUri = "",
    [string]$Tool = "",
    [string]$ArgsJson = "{}",
    [string]$DiscoveryFile = (Join-Path $env:LOCALAPPDATA "EmbStation\mcp.json")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $DiscoveryFile)) {
    $legacyPath = Join-Path $env:LOCALAPPDATA "EmbStation\EmbStation\mcp.json"
    if (Test-Path $legacyPath) {
        $DiscoveryFile = $legacyPath
    } else {
        Write-Error "EmbStation MCP discovery file not found at '$DiscoveryFile'. Launch EmbStation.exe (AI MCP starts automatically in Read-Only mode)."
        exit 1
    }
}

$cfg = Get-Content $DiscoveryFile -Raw -Encoding UTF8 | ConvertFrom-Json
$url = [string]$cfg.url
$token = [string]$cfg.token
$healthUrl = $url -replace "/mcp$", "/health"

if ($Health) {
    $resp = Invoke-RestMethod -Uri $healthUrl -Method Get -TimeoutSec 5
    $resp | ConvertTo-Json -Depth 6
    exit 0
}

$headers = @{
    "Authorization" = "Bearer $token"
    "Content-Type"  = "application/json; charset=utf-8"
}

function Invoke-McpRpc([hashtable]$Payload) {
    $json = $Payload | ConvertTo-Json -Depth 12 -Compress
    $bytes = [System.Text.Encoding]::UTF8.GetBytes($json)
    $resp = Invoke-RestMethod -Uri $url -Method Post -Headers $headers -Body $bytes -TimeoutSec 15
    return $resp
}

if ($ListTools) {
    $r = Invoke-McpRpc @{ jsonrpc = "2.0"; id = 1; method = "tools/list" }
    $r.result.tools | ConvertTo-Json -Depth 8
    exit 0
}

if ($ListResources) {
    $r = Invoke-McpRpc @{ jsonrpc = "2.0"; id = 1; method = "resources/list" }
    $r.result.resources | ConvertTo-Json -Depth 8
    exit 0
}

if (-not [string]::IsNullOrWhiteSpace($ResourceUri)) {
    $r = Invoke-McpRpc @{
        jsonrpc = "2.0"; id = 1; method = "resources/read"
        params  = @{ uri = $ResourceUri }
    }
    $r.result.contents[0].text
    exit 0
}

if (-not [string]::IsNullOrWhiteSpace($Tool)) {
    $parsedArgs = if ([string]::IsNullOrWhiteSpace($ArgsJson)) { @{} } else { $ArgsJson | ConvertFrom-Json }
    $r = Invoke-McpRpc @{
        jsonrpc = "2.0"; id = 1; method = "tools/call"
        params  = @{ name = $Tool; arguments = $parsedArgs }
    }
    if ($r.error) {
        Write-Error ("MCP JSON-RPC Error: " + ($r.error | ConvertTo-Json -Compress))
        exit 1
    }
    $txt = $r.result.content[0].text
    Write-Output $txt
    if ($r.result.isError) { exit 2 }
    exit 0
}

Write-Output "Usage: embstation_mcp.ps1 [-Health | -ListTools | -ListResources | -ResourceUri <uri> | -Tool <name> [-ArgsJson '<json>']]"
