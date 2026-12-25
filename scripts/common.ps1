# Petit Pro - shared helpers for all scripts/*.ps1 (dot-source this file).
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot '..\config\env.defaults.ps1')
$localConfig = Join-Path $PSScriptRoot '..\config\env.local.ps1'
if (Test-Path $localConfig) { . $localConfig }

function Write-Step([string]$Message) { Write-Host "==> $Message" -ForegroundColor Cyan }
function Write-Ok([string]$Message)   { Write-Host "[ OK ] $Message" -ForegroundColor Green }
function Write-Warn([string]$Message) { Write-Host "[WARN] $Message" -ForegroundColor Yellow }
function Write-Err([string]$Message)  { Write-Host "[FAIL] $Message" -ForegroundColor Red }

function Resolve-Required {
    param([Parameter(Mandatory = $true)][string]$Name, [string]$Path, [string]$Hint = '')
    if (-not $Path -or -not (Test-Path -LiteralPath $Path)) {
        $msg = "缺少 $Name`: $Path"
        if ($Hint) { $msg += "`n        $Hint" }
        throw $msg
    }
    return $Path
}

function Invoke-Native {
    param([Parameter(Mandatory = $true)][string]$Exe, [string[]]$Arguments = @(), [string]$Label = '')
    if (-not $Label) { $Label = Split-Path -Leaf $Exe }
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Label 失败（退出码 $LASTEXITCODE）" }
}

function Get-FileSha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}
