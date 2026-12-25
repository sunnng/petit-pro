#requires -Version 5.1
<#
.SYNOPSIS
  一键构建：npm 风格的 build-native -> build-java -> package。
.EXAMPLE
  pwsh scripts/build.ps1
  pwsh scripts/build.ps1 -SkipJava          # 只改了 wrapper.c
  pwsh scripts/build.ps1 -SkipNative        # 只改了 Overlay.java
  pwsh scripts/build.ps1 -Version 0.2.0 -RegenerateManifest
#>
[CmdletBinding()]
param(
    [switch]$SkipNative,
    [switch]$SkipJava,
    [switch]$NoPackage,
    [switch]$RegenerateManifest,
    [string]$Version = ''
)
. (Join-Path $PSScriptRoot 'common.ps1')
$sw = [Diagnostics.Stopwatch]::StartNew()

if (-not $SkipNative) { & (Join-Path $PSScriptRoot 'build-native.ps1') }
else { Write-Warn '跳过 build-native' }
if (-not $SkipJava) { & (Join-Path $PSScriptRoot 'build-java.ps1') }
else { Write-Warn '跳过 build-java' }
if (-not $NoPackage) {
    $pkgArgs = @{}
    if ($RegenerateManifest) { $pkgArgs['RegenerateManifest'] = $true }
    if ($Version) { $pkgArgs['Version'] = $Version }
    & (Join-Path $PSScriptRoot 'package.ps1') @pkgArgs
} else { Write-Warn '跳过 package' }

$sw.Stop()
Write-Ok ("构建流程结束，用时 {0:N1}s" -f $sw.Elapsed.TotalSeconds)
