#requires -Version 5.1
<#
.SYNOPSIS
  重打包 -> zipalign -> 签名 -> 校验，产出 dist\petit-pro[-版本].apk
.PARAMETER RegenerateManifest
  忽略 config\android\AndroidManifest_perm.xml，用 tools/axml_add_perm.py 从底包重新生成到 build\manifest\。
.PARAMETER Version
  可选，写入输出文件名：dist\petit-pro-<Version>.apk
.EXAMPLE
  pwsh scripts/package.ps1
  pwsh scripts/package.ps1 -Version 0.2.0 -RegenerateManifest
#>
[CmdletBinding()]
param(
    [switch]$RegenerateManifest,
    [string]$Version = ''
)
. (Join-Path $PSScriptRoot 'common.ps1')

$baseApk = Resolve-Required '原版底包 APK' $BaseApk '把 PetitPlanet_1.0.0.apk 放到 vendor\apk\ 或在 config\env.local.ps1 里设置 $BaseApk'
$wrapper = Resolve-Required 'wrapper libmain.so' (Join-Path $PetitRoot 'build\native\libmain.so') '先运行 scripts\build-native.ps1'
$dex     = Resolve-Required 'helper classes.dex' (Join-Path $PetitRoot 'build\java\dex\classes.dex') '先运行 scripts\build-java.ps1'
$py      = Resolve-Required 'Python' $Python '设置 PETIT_PYTHON 或 $Python'
$zipalign = Resolve-Required 'zipalign.exe' $Zipalign '安装 Android SDK build-tools 34.0.0（或设置 $Zipalign）'
$java    = Resolve-Required 'java.exe' $JavaExe '安装 JDK 17/21 并设置 JAVA_HOME（或设置 $JavaExe）'
$apksigner = Resolve-Required 'apksigner.jar' $ApksignerJar '安装 Android SDK build-tools 34.0.0（或设置 $ApksignerJar）'

$buildDir = Join-Path $PetitRoot 'build'
$distDir  = Join-Path $PetitRoot 'dist'
New-Item -ItemType Directory -Force $buildDir, $distDir | Out-Null

# ---- 1) Manifest（优先用仓库里对好版本的 AndroidManifest_perm.xml）----
$manifest = Join-Path $PetitRoot 'config\android\AndroidManifest_perm.xml'
if ($RegenerateManifest -or -not (Test-Path -LiteralPath $manifest)) {
    $genManifest = Join-Path $buildDir 'manifest\AndroidManifest_perm.xml'
    New-Item -ItemType Directory -Force (Split-Path -Parent $genManifest) | Out-Null
    Write-Step "从底包生成带 SYSTEM_ALERT_WINDOW 的 Manifest -> $genManifest"
    Invoke-Native -Exe $py -Label 'axml_add_perm.py' -Arguments @((Join-Path $PetitRoot 'tools\axml_add_perm.py'), '--src', $baseApk, '--out', $genManifest)
    $manifest = $genManifest
}

# ---- 2) 重打包 ----
$repacked = Join-Path $buildDir 'repacked.apk'
$assets   = Join-Path $PetitRoot 'src\assets'
$repackArgs = @((Join-Path $PetitRoot 'tools\repack_apk.py'), '--apk', $baseApk, '--wrapper', $wrapper, '--dex', $dex, '--manifest', $manifest, '--out', $repacked)
if (Test-Path -LiteralPath $assets) { $repackArgs += @('--assets-dir', $assets) }
Write-Step "重打包 -> $repacked"
Invoke-Native -Exe $py -Label 'repack_apk.py' -Arguments $repackArgs

# ---- 3) zipalign ----
$aligned = Join-Path $buildDir 'aligned.apk'
if (Test-Path -LiteralPath $aligned) { Remove-Item -LiteralPath $aligned -Force }
Write-Step "zipalign -f -p 4 -> $aligned"
Invoke-Native -Exe $zipalign -Label 'zipalign' -Arguments @('-f', '-p', '4', $repacked, $aligned)

# ---- 4) 签名（证书不存在时自动生成测试证书）----
if (-not (Test-Path -LiteralPath $KeystorePath)) {
    Write-Step "未找到证书，先生成测试证书 $KeystorePath"
    & (Join-Path $PSScriptRoot 'new-keystore.ps1') -Out $KeystorePath -Password $KeystorePass
}
$leaf = if ($Version) { "petit-pro-$Version.apk" } else { 'petit-pro.apk' }
$distApk = Join-Path $distDir $leaf
if (Test-Path -LiteralPath $distApk) { Remove-Item -LiteralPath $distApk -Force }
$signArgs = @('-jar', $apksigner, 'sign', '--ks', $KeystorePath, '--ks-type', 'PKCS12', '--ks-pass', "pass:$KeystorePass")
if ($KeystoreAlias) { $signArgs += @('--ks-key-alias', $KeystoreAlias) }
$signArgs += @('--out', $distApk, $aligned)
Write-Step "apksigner sign -> $distApk"
Invoke-Native -Exe $java -Label 'apksigner sign' -Arguments $signArgs

# ---- 5) 校验 ----
Write-Step 'apksigner verify'
Invoke-Native -Exe $java -Label 'apksigner verify' -Arguments @('-jar', $apksigner, 'verify', '--verbose', '--print-certs', $distApk)
if (-not (Test-Path -LiteralPath $distApk)) { throw "签名未产出 $distApk" }
$hash = Get-FileSha256 $distApk
Set-Content -LiteralPath "$distApk.sha256" -Value "$hash  $leaf" -Encoding ASCII
Write-Ok ("产物：{0}  ({1:N0} bytes)  sha256={2}" -f $distApk, (Get-Item -LiteralPath $distApk).Length, $hash)
Write-Host "下一步：pwsh scripts/deploy.ps1 -Apk `"$distApk`""
