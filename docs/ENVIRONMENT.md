# Petit Pro 开发环境准备清单

> 目标：在**任意一台 Windows 机器**上，按本文档把依赖放进仓库的 `vendor/`（或写 `config/env.local.ps1` 指向已有安装），
> 运行 `pwsh scripts/doctor.ps1` 得到 **16 PASS / 0 FAIL**，然后 `pwsh scripts/build.ps1` 一键出包。
>
> 本清单中的版本号来自原项目 README 的实测环境与仓库脚本的实际调用；标注「未在本机验证」的条目是下载指引，不是已跑通的记录。

---

## 1. 生产目录结构

```
petit-pro/
├─ README.md                      项目总说明（原始逆向/移植记录 + 生产布局入口）
├─ .gitignore                     忽略 build/ dist/ vendor/ p12/jks/apk/so/dex 等
├─ config/
│  ├─ env.defaults.ps1            默认路径与参数（脚本自动加载；默认全部指向 vendor/）
│  ├─ env.local.example.ps1       本机覆盖示例 → 复制为 config/env.local.ps1（已 gitignore）
│  └─ android/AndroidManifest_perm.xml   已加 SYSTEM_ALERT_WINDOW 的二进制 Manifest（1.0.0 底包配套）
├─ src/
│  ├─ native/wrapper.c            原生逻辑（il2cpp 表、ESP、飞行、传送、拾取、丢弃…）
│  ├─ java/naiwa/Overlay.java     悬浮窗 UI + ESP 绘制 + 设置持久化
│  └─ assets/                     悬浮球素材 naiwa_frog.png / naiwa_island.png
├─ scripts/
│  ├─ common.ps1                  加载 config、提供 Invoke-Native / Resolve-Required 等
│  ├─ doctor.ps1                  环境自检（16 项），有 FAIL 退出码 1
│  ├─ build-native.ps1            clang 编译 wrapper.c → build/native/libmain.so（校验 ELF/AArch64）
│  ├─ build-java.ps1              ECJ → class → Python 打 jar → d8 → build/java/dex/classes.dex
│  ├─ new-keystore.ps1            Python cryptography 生成测试 PKCS#12 证书
│  ├─ package.ps1                 重打包 → zipalign → apksigner sign/verify → dist/petit-pro[-ver].apk
│  ├─ build.ps1                   一键：build-native + build-java + package
│  ├─ deploy.ps1                  安装（可选 -Uninstall）→ appops 授权 → 启动 → 抓 Naiwa 日志
│  └─ logs.ps1                    查看/跟踪 Naiwa 日志（-Follow）
├─ tools/                         全部 Python 脚本已 argparse 参数化，PowerShell 已参数化
│  ├─ repack_apk.py               重打包（自动选第一个空闲 classesN.dex 槽位；校验 ELF/dex；原子写出）
│  ├─ axml_add_perm.py            从底包生成带 SYSTEM_ALERT_WINDOW 的 Manifest
│  ├─ dump_manifest_perm.py       只读检查底包 Manifest 权限
│  ├─ gen_test_p12.py             生成测试 p12（--out --password）
│  ├─ elftab.py / dis_il2api.py / dis_slot71.py   分析 libil2cpp.so（--lib；后两者需 capstone）
│  ├─ gen_adbkey.ps1              生成 adbkey 到 -OutDir（默认 ~/.android）
│  └─ find_ndk.py                 解析 SDK repository XML（--xml）
├─ reference/pc/                  PC 端 Iris 源码与混淆 RVA 表，只读参照（原 pc-reference/）
├─ vendor/                        外部依赖落地处（gitignore）：见第 2 节
├─ build/                         中间产物（gitignore）：native/ java/ signing/ repacked.apk aligned.apk ...
└─ dist/                          最终产物（gitignore）：petit-pro.apk + .sha256
```

**旧路径对照**（原 README 正文写于重构前）：`android_emu/port/wrapper.c` → `src/native/wrapper.c`；`android_emu/port/java/naiwa/Overlay.java` → `src/java/naiwa/Overlay.java`；`android_emu/port/*.png` → `src/assets/`；`android_emu/port/AndroidManifest_perm.xml` → `config/android/`；`pp_tools/` → `tools/`；`iris-src/PetitPlanet-Iris-1.0.4/` → `reference/pc/`。

---

## 2. 环境清单（需要你准备的东西）

把下表的文件放到 `vendor/` 对应位置即可零配置；已有安装则复制 `config/env.local.example.ps1` 为 `config/env.local.ps1` 改路径。**标 ★ 为硬性必需**，其余为可选增强。

### 2.1 系统与硬件

| 项 | 要求 | 说明 |
|---|---|---|
| 操作系统 | Windows 10/11 x64 | 脚本为 PowerShell，依赖 Windows 版 NDK/SDK 工具链 |
| PowerShell | 5.1+（推荐 7 / `pwsh`） | 本机已有 `pwsh` |
| 磁盘 | ≥ 8 GB 空闲 | NDK r28c 解压后约 3–4 GB；SDK/APK/中间产物另计 |
| 测试真机 ★ | arm64-v8a，Android 10(API 29)+，原开发环境在 Android 16 实测 | 非模拟器；开启开发者选项 + USB 调试；能 `adb devices` 显示 `device` |
| 数据线/驱动 | 支持数据传输的 USB 线 | Windows 可能需要厂商 ADB 驱动 |

### 2.2 工具与依赖

| 项 | 版本 | 默认位置（`vendor/` 下） | 用途 / 校验 | 获取方式（未在本机实测下载） |
|---|---|---|---|---|
| ★ 原版 APK | 与 README 配套的 `1.0.0`：`PetitPlanet_1.0.0.apk`（`com.miHoYo.Planet`，arm64-v8a） | `vendor/apk/PetitPlanet_1.0.0.apk` | 当重打包底包并抽出 `libmain_orig.so`；脚本校验含 `lib/arm64-v8a/libmain.so`、`libil2cpp.so` | 你自己的安装包备份；**版本必须匹配**，否则运行时反射锚点/字段偏移可能失效 |
| ★ Android SDK platform-tools | 任意近期版本 | `vendor/sdk/platform-tools/adb.exe` | 安装/启动/日志/appops | Android SDK Platform-Tools 官方 zip 解压；或 Android Studio 的 `%LOCALAPPDATA%\Android\Sdk\platform-tools` 拷贝/设 `$AndroidSdk` |
| ★ SDK Platform 34 | `platforms;android-34` | `vendor/sdk/platforms/android-34/android.jar` | 编译 `Overlay.java`、d8 `--lib` | `sdkmanager "platforms;android-34"`（cmdline-tools 下载自 Android 开发者官网），把生成的 `platforms/android-34` 放到 `vendor/sdk/platforms/`；或设 `$AndroidSdk` 指向已有 SDK |
| ★ build-tools | `34.0.0` | `vendor/sdk/build-tools/34.0.0/`：`d8.bat`、`zipalign.exe`、`lib/apksigner.jar` | d8 生成 dex、4 字节对齐、v2+ 签名与校验 | `sdkmanager "build-tools;34.0.0"`（同上；版本不同时改 `config/env.local.ps1` 的 `$BuildToolsVersion`） |
| ★ NDK | **r28c**（`android-ndk-r28c-windows.zip`） | `vendor/ndk/android-ndk-r28c/`，脚本使用 `toolchains/llvm/prebuilt/windows-x86_64/bin/aarch64-linux-android29-clang.cmd` | 编译 `wrapper.c` | Android NDK 官方下载页 / `sdkmanager "ndk;28.2.13676358"`（r28c 的包版本号，若不符以解压出的目录名为准）；解压后目录名不是 `android-ndk-r28c` 就设 `$NdkRoot` |
| ★ Java 运行时 | JRE/JDK 17 或 21 | `java.exe` 在 PATH，或设 `JAVA_HOME` / `$JavaExe` | 运行 ECJ、d8、apksigner（只需 `java.exe`，不需要 `jar.exe`） | 本机已有 `java 17.0.12`，直接可用；原 README 用 JRE 21 亦可 |
| ★ ECJ 编译器 jar | Eclipse JDT Core 的独立 `ecj` jar（选支持 `-source 1.8` 的近期版本） | `vendor/tools/ecj.jar` | 编译 `Overlay.java`（含全部 `Overlay$N.class`） | Maven Central：`org.eclipse.jdt:ecj`（`https://repo1.maven.org/maven2/org/eclipse/jdt/ecj/`）下载 jar 后改名 `ecj.jar`；或设 `$EcjJar` |
| ★ Python 3 | 3.10+（本机已有 3.12.14，自带运行时自动探测） | PATH 上的 `python.exe`，或设 `PETIT_PYTHON` / `$Python` | 跑 `tools/*.py`；给 class 打 jar | 本机已满足，无需额外安装 |
| ★ Python 包 `cryptography` | 任意近期版本 | 装进上面那个 Python | 仅首次自动生成 `build/signing/test.p12` 时需要；已有证书则不需要 | `"<python>" -m pip install cryptography`；或自备 p12 并设 `$KeystorePath`/`$KeystorePass` |
| 可选 `capstone` | 5.x | 同上 | `dis_il2api.py` / `dis_slot71.py` 反汇编 | `"<python>" -m pip install capstone`；不装不影响构建 |
| 可选 Android cmdline-tools | 最新 | 任意目录 | 用 `sdkmanager` 拉取上面三项 SDK 组件 | Android 开发者官网 Command line tools only |
| 可选 `zip`/`unzip` 等 | — | — | 解压下载包用系统自带 `Expand-Archive`/`tar` 即可 | — |

### 2.3 签名与设备

| 项 | 说明 |
|---|---|
| 测试签名证书 | 不用准备：首次 `package.ps1` 发现 `build/signing/test.p12` 不存在会自动生成（口令 `android`）；也可手动 `pwsh scripts/new-keystore.ps1`。也可自备 PKCS#12/JKS 并在 `config/env.local.ps1` 覆盖 `$KeystorePath`、`$KeystorePass`、`$KeystoreAlias` |
| adb 授权 | 手机开 USB 调试后首次连接在手机上点「允许 USB 调试」；未授权可参考 `tools/gen_adbkey.ps1 -OutDir <你的 .android 目录>`（写 `adbkey`/`adbkey.pub`）后重插 |
| 签名冲突 | 重打包使用测试证书，与官方包签名不同：首次安装/换证书需 `pwsh scripts/deploy.ps1 -Uninstall`（卸载官方包，会清应用数据）。**用备用测试机/测试账号**，仅单机/自建账号研究 |

### 2.4 环境变量（可选，优先级低于 `config/env.local.ps1`）

| 变量 | 作用 |
|---|---|
| `ANDROID_HOME` / `ANDROID_SDK_ROOT` | 指向已有 Android SDK 根（其下需有 `platform-tools`、`platforms/android-34`、`build-tools/34.0.0`） |
| `ANDROID_NDK_HOME` / `ANDROID_NDK_ROOT` | 指向已有 NDK r28c 根目录 |
| `JAVA_HOME` | 指向 JDK/JRE 根；不设则取 PATH 里的 `java.exe` |
| `PETIT_PYTHON` | 指定 Python 解释器完整路径 |
| `PETIT_ROOT` | 覆盖仓库根目录（默认脚本自动推导，一般不用设） |

---

## 3. 准备步骤（按顺序做）

1. **放底包**：把原版 `PetitPlanet_1.0.0.apk` 复制到 `vendor/apk/PetitPlanet_1.0.0.apk`。
   核对：`Get-FileHash vendor\apk\PetitPlanet_1.0.0.apk -Algorithm SHA256`（记录哈希，防止拿错包）；`tar -tf vendor\apk\PetitPlanet_1.0.0.apk | Select-String 'libmain|il2cpp'` 应能看到 `lib/arm64-v8a/libmain.so` 与 `lib/arm64-v8a/libil2cpp.so`。
2. **装 SDK 组件**（已有 Android SDK 可跳过拷贝，直接在 `config/env.local.ps1` 写 `$AndroidSdk = 'C:\Android\Sdk'`）：
   - 需要三个目录结构：`platform-tools/`、`platforms/android-34/`、`build-tools/34.0.0/`；
   - 用 cmdline-tools 的 `sdkmanager`：`sdkmanager "platform-tools" "platforms;android-34" "build-tools;34.0.0"`，然后让 `$AndroidSdk` 指向该 SDK 根（或把这三项拷进 `vendor/sdk/`）。注意 `vendor/sdk/` 下应直接是 `platform-tools/`、`platforms/`、`build-tools/`，不要再套一层 `cmdline-tools`。
3. **解压 NDK r28c**：把 `android-ndk-r28c-windows.zip` 解压后，让 `vendor/ndk/android-ndk-r28c/toolchains/llvm/prebuilt/windows-x86_64/bin/aarch64-linux-android29-clang.cmd` 存在；若目录名不同（例如 `android-ndk-r28c` 带别的后缀），在 `config/env.local.ps1` 写 `$NdkRoot = '<实际目录>'`。
4. **放 ECJ**：下载 `ecj` jar 改名为 `vendor/tools/ecj.jar`。
5. **补 Python 包**：`& "C:\Users\1\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\python.exe" -m pip install cryptography capstone`（若 PATH 已有 python 则 `python -m pip install cryptography capstone`）。
6. **接真机**：USB 连接、开 USB 调试、手机点允许；`adb devices` 应显示 `<serial>  device`。
7. **验收**：在仓库根目录运行

   ```powershell
   pwsh -NoProfile -File scripts/doctor.ps1
   echo $LASTEXITCODE   # 期望 0
   ```

   目标输出末行：`汇总：16 PASS / 0 FAIL` 与 `全部通过，可以运行 pwsh scripts/build.ps1`。

---

## 4. 构建与运行速查

```powershell
# 0) 自检（准备完 / 换机器 / 升级工具后先跑）
pwsh scripts/doctor.ps1

# 1) 一键全流程：native -> java/dex -> repack -> zipalign -> sign -> verify -> dist\petit-pro.apk
pwsh scripts/build.ps1
pwsh scripts/build.ps1 -Version 0.1.0          # 产物 dist\petit-pro-0.1.0.apk (+ .sha256)

# 2) 分步 / 增量
pwsh scripts/build-native.ps1                  # 只改 wrapper.c 时
pwsh scripts/build-java.ps1                    # 只改 Overlay.java 时
pwsh scripts/build.ps1 -SkipJava               # 等价于 native + package（复用已有 dex）
pwsh scripts/build.ps1 -SkipNative             # 等价于 java + package（复用已有 libmain.so）
pwsh scripts/build.ps1 -NoPackage              # 只编译不打包
pwsh scripts/package.ps1 -RegenerateManifest   # 不用仓库自带 Manifest，从底包重新生成到 build\manifest\
pwsh scripts/new-keystore.ps1 -Force           # 重新生成测试证书

# 3) 部署（-Uninstall 首次/签名变化时用，会清应用数据）
pwsh scripts/deploy.ps1
pwsh scripts/deploy.ps1 -Uninstall -SleepSec 40
pwsh scripts/deploy.ps1 -Serial 85KZ7DVCSCGMZHBI -Apk dist\petit-pro-0.1.0.apk

# 4) 日志
pwsh scripts/logs.ps1                          # 当前缓冲里的 Naiwa 日志
pwsh scripts/logs.ps1 -Follow                  # 持续跟踪
```

**每次重装后必须**执行 `adb shell appops set com.miHoYo.Planet SYSTEM_ALERT_WINDOW allow`——`deploy.ps1` 已自动做；手工安装时别忘了。

**验收信号**（`deploy.ps1` 抓到的 logcat）：`JNI_OnLoad: overlay cls=... show=...` 非空 → Java 类与 JNI 注册对上；`live[iter]: guid=... pos=(...)` → IL2CPP 反射链通；`probe: done` → 锚点扫描完成。进世界后出现悬浮球、ESP 标签跟随。

---

## 5. 配置覆盖速查（`config/env.local.ps1`）

```powershell
$AndroidSdk        = 'C:\Android\Sdk'            # 或 vendor\sdk
$BuildToolsVersion = '34.0.0'
$AndroidPlatform   = 'android-34'
$NdkRoot           = 'C:\Android\Sdk\ndk\28.2.13676358'
$JavaExe           = 'C:\Program Files\Java\jdk-21\bin\java.exe'
$EcjJar            = 'D:\tools\ecj.jar'
$Python            = 'C:\Python312\python.exe'
$BaseApk           = 'D:\android_sysimg\PetitPlanet_1.0.0.apk'
$KeystorePath      = 'D:\keys\petit-test.p12'
$KeystorePass      = 'android'
$KeystoreAlias     = ''
$DeviceSerial      = '85KZ7DVCSCGMZHBI'
```

其余可覆盖项见 `config/env.defaults.ps1`（`$AndroidApi`、`$Adb`、`$D8`、`$Zipalign`、`$ApksignerJar`、`$AndroidJar`、`$Clang`、`$GamePackage`、`$GameActivity`、`$LogcatFilter` 等）。

---

## 6. 本次交付时的实测状态（2026-12-22，本机）

`pwsh -NoProfile -File scripts/doctor.ps1` 实跑结果：**7 PASS / 9 FAIL**（共 16 项；未接 adb 时设备在线检查不单列）（FAIL 均为尚未准备的下载项，符合预期）。

| 状态 | 项目 | 说明 / 你需要做的 |
|---|---|---|
| ✅ | Python 3.12.14 | 自带运行时自动探测到 `C:\Users\1\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\python.exe` |
| ✅ | Java 17.0.12 | PATH 上的 `java.exe` 可用（ECJ/d8/apksigner 只需它） |
| ✅ | 源码 / 素材 / Manifest | `wrapper.c`、`Overlay.java`、2 张 png、`config/android/AndroidManifest_perm.xml` 均在位 |
| ✅ | `build/`、`dist/` | 可创建可写 |
| ❌ 待装 | `cryptography`（Python 包） | 用自带 Python 执行 `-m pip install cryptography`（或自备 p12） |
| ❌ 待放 | ECJ `vendor/tools/ecj.jar` | 见 §2.2 / §3 第 4 步 |
| ❌ 待装/待指 | adb、android.jar(platform 34)、d8、zipalign、apksigner.jar | 装 SDK 组件或设 `$AndroidSdk`；并接上已授权真机 |
| ❌ 待解压 | NDK r28c clang | 放到 `vendor/ndk/android-ndk-r28c` 或设 `$NdkRoot` |
| ❌ 待放 | 原版 `PetitPlanet_1.0.0.apk` | 放 `vendor/apk/` 或设 `$BaseApk` |

**已验证的代码级自测**（不依赖上述下载项）：
- 全部 12 个 `.ps1` 通过 PowerShell 语法解析；全部 8 个 `.py` 通过 Python AST 解析。
- `doctor.ps1` 真实运行并正确报告缺失项、退出码 1。
- `repack_apk.py` 用合成 APK 跑通：替换 `libmain.so`、保留原包 `classes.dex`–`classes4.dex`、自动选 `classes5.dex` 放入辅助 dex、改名 `libmain_orig.so`、替换 Manifest、加 assets、无重复条目；显式指定已占用槽位正确报错退出码 2。

**尚未验证**（依赖下载项，装好后由 `build.ps1` 首次真实构建验证）：ECJ 编译参数、d8 实际产出、zipalign/apksigner 实际签名、NDK 编译 `wrapper.c`、真机安装运行。若首次真实构建某步报错，优先把该步输出发回排查。

---

## 7. 注意事项

1. **版本锁定**：底包必须是 README 对应的 1.0.0；升级游戏后方法签名/字段偏移可能变，先看 `Naiwa` 探针日志确认锚点。
2. **不改原包 dex 槽位**：`repack_apk.py` 自动挑第一个空闲 `classesN.dex`（N≥2），不覆盖原包任何 dex；若你手动指定 `--dex-slot`，撞车会直接报错。
3. **不要提交**：`vendor/`、`build/`、`dist/`、`config/env.local.ps1`、`*.p12/*.jks/*.keystore` 已在 `.gitignore`。
4. **测试证书仅供本地测试**，不要用于任何正式发布。
5. **XOM 限制**：Android 16 上 `mprotect(RWX)` 失败（errno 13），inline hook 路线不可行；这是客户端行为，与构建无关。
6. 原 README 中 `deploy.ps1` 的旧脚本已由 `scripts/` 下参数化流水线取代；`tools/` 全部改为命令行参数，不再硬编码 `C:\Users\30818\...`。
