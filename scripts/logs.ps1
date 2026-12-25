#requires -Version 5.1
<#
.SYNOPSIS
  抓取真机上 wrapper.c 的 Naiwa 日志。
.EXAMPLE
  pwsh scripts/logs.ps1            # 打印当前缓冲
  pwsh scripts/logs.ps1 -Follow    # 持续跟踪（Ctrl+C 退出）
#>
[CmdletBinding()]
param(
    [string]$Serial = '',
    [switch]$Follow,
    [string]$Tag = 'Naiwa:V'
)
. (Join-Path $PSScriptRoot 'common.ps1')

if (-not $Serial) { $Serial = $DeviceSerial }
$adb = Resolve-Required 'adb.exe' $Adb '安装 platform-tools 或设置 $Adb'
if (-not $Serial) {
    $devLine = @(& $adb devices 2>$null | Where-Object { $_ -match '^\S+\s+device$' -and $_ -notmatch '^emulator-' }) | Select-Object -First 1
    if (-not $devLine) { throw 'adb 没找到已授权真机' }
    $null = "$devLine" -match '^(\S+)\s+device$'
    $Serial = $Matches[1]
}
if ($Follow) {
    & $adb -s $Serial logcat -v time -s $Tag
} else {
    & $adb -s $Serial logcat -d -s $Tag
}
