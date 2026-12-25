# ============================================================================
# Petit Pro - 默认构建配置（scripts/common.ps1 自动加载）
# 不要在这里写本机私有路径；个人覆盖写到 config/env.local.ps1（见 env.local.example.ps1）。
# 所有外部依赖默认都放在仓库内的 vendor/ 下；也可以直接用环境变量 ANDROID_HOME /
# ANDROID_SDK_ROOT / ANDROID_NDK_HOME / JAVA_HOME / PETIT_PYTHON 指向已有安装。
# ============================================================================

$PetitRoot = if ($env:PETIT_ROOT) { $env:PETIT_ROOT } else { (Resolve-Path (Join-Path $PSScriptRoot '..')).Path }
$VendorDir = Join-Path $PetitRoot 'vendor'

# ---- Android SDK / build-tools --------------------------------------------
$AndroidSdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } elseif ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } else { Join-Path $VendorDir 'sdk' }
$BuildToolsVersion = '34.0.0'
$AndroidPlatform = 'android-34'
$AndroidApi = 29

$Adb          = Join-Path $AndroidSdk 'platform-tools\adb.exe'
$AndroidJar   = Join-Path $AndroidSdk "platforms\$AndroidPlatform\android.jar"
$D8           = Join-Path $AndroidSdk "build-tools\$BuildToolsVersion\d8.bat"
$Zipalign     = Join-Path $AndroidSdk "build-tools\$BuildToolsVersion\zipalign.exe"
$ApksignerJar = Join-Path $AndroidSdk "build-tools\$BuildToolsVersion\lib\apksigner.jar"

# ---- NDK -------------------------------------------------------------------
$NdkRoot = if ($env:ANDROID_NDK_HOME) { $env:ANDROID_NDK_HOME } elseif ($env:ANDROID_NDK_ROOT) { $env:ANDROID_NDK_ROOT } else { Join-Path $VendorDir 'ndk\android-ndk-r28c' }
$Clang   = Join-Path $NdkRoot "toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android$AndroidApi-clang.cmd"

# ---- JDK / ECJ / Python ----------------------------------------------------
if ($env:JAVA_HOME -and (Test-Path (Join-Path $env:JAVA_HOME 'bin\java.exe'))) {
    $JavaExe = Join-Path $env:JAVA_HOME 'bin\java.exe'
} else {
    $JavaExe = (Get-Command java.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source)
}
$EcjJar = Join-Path $VendorDir 'tools\ecj.jar'

$Python = $env:PETIT_PYTHON
if (-not $Python) {
    $pyCandidates = @(
        (Get-Command python.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source),
        (Get-Command py.exe     -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source),
        (Join-Path $env:USERPROFILE '.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\python.exe')
    )
    foreach ($cand in $pyCandidates) { if ($cand -and (Test-Path $cand)) { $Python = $cand; break } }
}

# ---- 输入 / 签名 / 设备 ----------------------------------------------------
$BaseApk       = Join-Path $VendorDir 'apk\PetitPlanet_1.0.0.apk'
$KeystorePath  = Join-Path $PetitRoot 'build\signing\test.p12'
$KeystorePass  = 'android'
$KeystoreAlias = ''
$DeviceSerial  = ''
$LogcatFilter  = ' Naiwa *:'

$GamePackage  = 'com.miHoYo.Planet'
$GameActivity = 'com.miHoYo.Planet/com.mihoyo.combosdk.ComboSDKActivity'
