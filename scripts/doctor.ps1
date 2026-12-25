#requires -Version 5.1
<#
.SYNOPSIS
  环境自检：逐项核对构建/打包/部署依赖，打印 PASS / FAIL 与修复建议。有 FAIL 时退出码 1。
.EXAMPLE
  pwsh scripts/doctor.ps1
#>
[CmdletBinding()]
param()
. (Join-Path $PSScriptRoot 'common.ps1')

$script:results = New-Object System.Collections.Generic.List[object]
function Add-Check([string]$Group, [string]$Name, [string]$Status, [string]$Detail, [string]$Fix = '') {
    $script:results.Add([pscustomobject]@{ Group = $Group; Status = $Status; Name = $Name; Detail = $Detail; Fix = $Fix })
}
function Test-PathItem([string]$Group, [string]$Name, [string]$Path, [string]$Fix) {
    if ($Path -and (Test-Path -LiteralPath $Path)) { Add-Check $Group $Name 'PASS' $Path '' }
    else { Add-Check $Group $Name 'FAIL' ("未找到: " + $Path) $Fix }
}

Write-Host 'Petit Pro 环境自检' -ForegroundColor White
Write-Host "仓库根目录: $PetitRoot`n"

# ---------------- 运行时 ----------------
if ($Python -and (Test-Path -LiteralPath $Python)) {
    $pyVer = ((& $Python --version 2>&1) | Out-String).Trim()
    Add-Check '运行时' 'Python' 'PASS' "$pyVer @ $Python" ''
    $hasCrypto = $false
    & $Python -c "import cryptography" 2>$null | Out-Null
    $hasCrypto = ($LASTEXITCODE -eq 0)
    if (Test-Path -LiteralPath $KeystorePath) {
        Add-Check '运行时' 'cryptography 模块' 'PASS' "已存在证书 $KeystorePath，本次无需生成" ''
    } elseif ($hasCrypto) {
        Add-Check '运行时' 'cryptography 模块' 'PASS' '可生成测试证书' ''
    } else {
        Add-Check '运行时' 'cryptography 模块' 'FAIL' '未安装（生成 test.p12 需要）' "& `"$Python`" -m pip install cryptography   # 或自备 p12 并设置 `$KeystorePath"
    }
} else {
    Add-Check '运行时' 'Python' 'FAIL' '未找到可用 Python 3' '安装 Python 3.10+ 并加入 PATH，或在 config\env.local.ps1 设置 $Python（或环境变量 PETIT_PYTHON）'
}

if ($JavaExe -and (Test-Path -LiteralPath $JavaExe)) {
    $jv = ((& $JavaExe -version 2>&1) | Select-Object -First 1 | Out-String).Trim()
    Add-Check '运行时' 'Java (java.exe)' 'PASS' "$jv @ $JavaExe" ''
} else {
    Add-Check '运行时' 'Java (java.exe)' 'FAIL' "未找到: $JavaExe" '安装 JDK 17 或 21，设置 JAVA_HOME 或在 config\env.local.ps1 设置 $JavaExe'
}
Test-PathItem '运行时' 'ECJ 编译器' $EcjJar '下载 Eclipse ECJ jar 到 vendor\tools\ecj.jar，或在 config\env.local.ps1 设置 $EcjJar'

# ---------------- Android SDK ----------------
Test-PathItem 'SDK' 'adb.exe' $Adb '安装 Android platform-tools 到 vendor\sdk\platform-tools，或设置 $AndroidSdk'
if ($Adb -and (Test-Path -LiteralPath $Adb)) {
    $devLines = @(& $Adb devices 2>$null | Where-Object { $_ -match '^\S+\s+(device|unauthorized|offline)$' -and $_ -notmatch '^List of devices' })
    $online = @($devLines | Where-Object { $_ -match '\s+device$' -and $_ -notmatch '^emulator-' })
    $unauth = @($devLines | Where-Object { $_ -match '\s+unauthorized$' })
    if ($online.Count -gt 0) {
        $names = @($online | ForEach-Object { ($_ -split '\s+')[0] }) -join ', '
        Add-Check 'SDK' '已授权真机' 'PASS' $names ''
    } elseif ($unauth.Count -gt 0) {
        Add-Check 'SDK' '已授权真机' 'FAIL' '设备未授权（unauthorized）' '在手机弹窗点“允许 USB 调试”；必要时删掉 ~/.android/adbkey 后重新插拔（可用 tools\gen_adbkey.ps1 生成新 key）'
    } else {
        Add-Check 'SDK' '已授权真机' 'FAIL' 'adb devices 没有在线设备' 'USB 连接 arm64 真机、开启开发者选项与 USB 调试，手机上确认 RSA 指纹'
    }
}
Test-PathItem 'SDK' 'android.jar (platform 34)' $AndroidJar '安装 SDK Platform 34，或在 config\env.local.ps1 设置 $AndroidPlatform / $AndroidJar'
Test-PathItem 'SDK' 'd8.bat' $D8 '安装 SDK build-tools 34.0.0 到 vendor\sdk\build-tools\34.0.0（或设置 $BuildToolsVersion）'
Test-PathItem 'SDK' 'zipalign.exe' $Zipalign '同上：需要 build-tools 34.0.0'
Test-PathItem 'SDK' 'apksigner.jar' $ApksignerJar '同上：需要 build-tools 34.0.0'

# ---------------- NDK ----------------
Test-PathItem 'NDK' 'clang wrapper (r28c)' $Clang '解压 android-ndk-r28c-windows 到 vendor\ndk\android-ndk-r28c，或设置 $NdkRoot'

# ---------------- 输入 / 产物 ----------------
Test-PathItem '输入' '原版底包 APK (1.0.0)' $BaseApk '把 PetitPlanet_1.0.0.apk 放到 vendor\apk\，或在 config\env.local.ps1 设置 $BaseApk（版本必须匹配 README 对应的 1.0.0）'
Test-PathItem '输入' 'src/native/wrapper.c' (Join-Path $PetitRoot 'src\native\wrapper.c') '源码缺失，检查仓库完整性'
Test-PathItem '输入' 'src/java/naiwa/Overlay.java' (Join-Path $PetitRoot 'src\java\naiwa\Overlay.java') '源码缺失，检查仓库完整性'
$assetsDir = Join-Path $PetitRoot 'src\assets'
$assetCount = if (Test-Path -LiteralPath $assetsDir) { @(Get-ChildItem -LiteralPath $assetsDir -File).Count } else { 0 }
if ($assetCount -gt 0) { Add-Check '输入' '悬浮球素材' 'PASS' "$assetsDir ($assetCount 个文件)" '' }
else { Add-Check '输入' '悬浮球素材' 'FAIL' "未找到: $assetsDir" '恢复 naiwa_frog.png / naiwa_island.png' }

# ---------------- 输出目录可写 ----------------
foreach ($sub in 'build', 'dist') {
    $dir = Join-Path $PetitRoot $sub
    try {
        New-Item -ItemType Directory -Force $dir | Out-Null
        Add-Check '输出' "$sub/ 可写" 'PASS' $dir ''
    } catch {
        Add-Check '输出' "$sub/ 可写" 'FAIL' $_.Exception.Message '检查仓库目录权限'
    }
}

# ---------------- 汇总 ----------------
$order = @{ '运行时' = 0; 'SDK' = 1; 'NDK' = 2; '输入' = 3; '输出' = 4 }
$sorted = $script:results | Sort-Object @{ Expression = { $order[$_.Group] } }, @{ Expression = { if ($_.Status -eq 'FAIL') { 0 } else { 1 } } }
Write-Host ("{0,-8} {1,-8} {2,-24} {3}" -f '分组', '状态', '项目', '详情') -ForegroundColor DarkGray
foreach ($r in $sorted) {
    $color = switch ($r.Status) { 'PASS' { 'Green' } 'FAIL' { 'Red' } default { 'Yellow' } }
    Write-Host ("{0,-8} {1,-8} {2,-24} {3}" -f $r.Group, $r.Status, $r.Name, $r.Detail) -ForegroundColor $color
}
$fails = @($script:results | Where-Object { $_.Status -eq 'FAIL' })
$passes = @($script:results | Where-Object { $_.Status -eq 'PASS' })
Write-Host ("`n汇总：{0} PASS / {1} FAIL" -f $passes.Count, $fails.Count)
if ($fails.Count -gt 0) {
    Write-Host "`n待办（按上面的修复建议准备）：" -ForegroundColor Yellow
    $i = 0
    foreach ($f in $fails) { $i++; Write-Host ("  {0,2}. [{1}] {2}: {3}" -f $i, $f.Group, $f.Name, $f.Fix) }
    exit 1
}
Write-Host '全部通过，可以运行 pwsh scripts/build.ps1' -ForegroundColor Green
exit 0
