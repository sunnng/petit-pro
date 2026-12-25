#requires -Version 5.1
<#
.SYNOPSIS
  安装 dist\petit-pro.apk 到真机、授予悬浮窗 appop、启动游戏并抓 Naiwa 日志。
.PARAMETER Apk
  要安装的 APK，默认 dist\petit-pro.apk
.PARAMETER Serial
  设备序列号；不传则取 config 的 $DeviceSerial，再否则取 adb devices 里第一台非模拟器设备
.PARAMETER Uninstall
  安装前先卸载官方/旧签名包（签名不一致时必须；会清应用数据）
.PARAMETER NoStart
  只安装 + appops，不启动游戏、不抓日志
.EXAMPLE
  pwsh scripts/deploy.ps1
  pwsh scripts/deploy.ps1 -Uninstall -SleepSec 40
#>
[CmdletBinding()]
param(
    [string]$Apk = '',
    [string]$Serial = '',
    [switch]$Uninstall,
    [switch]$NoStart,
    [int]$SleepSec = 35,
    [string]$LogFilter = ''
)
. (Join-Path $PSScriptRoot 'common.ps1')

if (-not $Apk) { $Apk = Join-Path $PetitRoot 'dist\petit-pro.apk' }
if (-not $Serial) { $Serial = $DeviceSerial }
if (-not $LogFilter) { $LogFilter = $LogcatFilter }
$adb = Resolve-Required 'adb.exe' $Adb '安装 platform-tools 到 vendor\sdk\platform-tools 或设置 $AndroidSdk；也可把 platform-tools 加进 PATH 后设置 $Adb'
$Apk = Resolve-Required 'APK' $Apk '先运行 pwsh scripts\build.ps1 产出 dist\petit-pro.apk'

if (-not $Serial) {
    $devLines = @(& $adb devices 2>$null | Where-Object { $_ -match '^(\S+)\s+device$' -and $_ -notmatch '^emulator-' })
    if ($devLines.Count -eq 0) { throw "adb 没找到已授权真机。先 `adb devices` 确认显示 device，再在 config\env.local.ps1 设置 `$DeviceSerial 或传 -Serial。" }
    $null = $devLines[0] -match '^(\S+)\s+device$'
    $Serial = $Matches[1]
}
Write-Step "目标设备：$Serial"

if ($Uninstall) {
    Write-Step "卸载旧包 $GamePackage（应用数据会被清空）"
    & $adb -s $Serial uninstall $GamePackage 2>&1 | ForEach-Object { "    $_" }
}

Write-Step "安装 $Apk"
$installOut = & $adb -s $Serial install -r --no-incremental $Apk 2>&1 | ForEach-Object { "$_" }
$installCode = $LASTEXITCODE
$installOut | ForEach-Object { "    $_" }
$joined = ($installOut -join "`n")
if ($installCode -ne 0 -or $joined -match 'Failure|INSTALL_FAILED') {
    if ($joined -match 'INSTALL_FAILED_UPDATE_INCOMPATIBLE|signatures do not match') {
        throw "签名与已安装版本不一致：加 -Uninstall 先卸载（会清数据）再安装。"
    }
    throw "adb install 失败（退出码 $installCode）：$($joined.Trim())"
}

Write-Step '授予 SYSTEM_ALERT_WINDOW（每次重装后都必须执行）'
$prevEap = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
$opOut = (& $adb -s $Serial shell appops set $GamePackage SYSTEM_ALERT_WINDOW allow 2>&1 | Out-String)
if ($opOut -match 'SecurityException|MANAGE_APP_OPS_MODES') {
    Write-Warn 'shell 直接 appops 被系统拒绝（OEM Android 16 限制），改用 su 授权'
    $opOut = (& $adb -s $Serial shell "su -c 'appops set $GamePackage SYSTEM_ALERT_WINDOW allow'" 2>&1 | Out-String)
}
$opState = (& $adb -s $Serial shell "appops get $GamePackage SYSTEM_ALERT_WINDOW" 2>&1 | Out-String).Trim()
$ErrorActionPreference = $prevEap
$opOut.Trim() -split "`r?`n" | Where-Object { $_ } | ForEach-Object { "    $_" }
Write-Host "    $opState"
if ($opState -notmatch 'SYSTEM_ALERT_WINDOW:\s*allow') {
    throw "SYSTEM_ALERT_WINDOW 未授权（$opState）。请授予 su/root 权限，或在系统设置→显示在其他应用上层中允许 $GamePackage 后重试。"
}

if ($NoStart) { Write-Ok '安装完成（未启动）'; exit 0 }

& $adb -s $Serial logcat -c 2>$null | Out-Null
Write-Step "启动 $GameActivity"
& $adb -s $Serial shell am start -n $GameActivity 2>&1 | Select-Object -First 2 | ForEach-Object { "    $_" }
Write-Step "等待 ${SleepSec}s 后取日志"
Start-Sleep -Seconds $SleepSec
$pidOut = (& $adb -s $Serial shell pidof $GamePackage 2>$null | Out-String).Trim()
Write-Host "    pid: $pidOut"
& $adb -s $Serial logcat -d 2>&1 | Select-String -Pattern $LogFilter | Select-Object -First 80 | ForEach-Object {
    $line = "$($_.Line)"
    $line.Substring(0, [Math]::Min(210, $line.Length))
}
Write-Ok "部署结束。看日志：pwsh scripts/logs.ps1 -Serial $Serial"
