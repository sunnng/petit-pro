# 换机开发 · 资料清单（Petit Pro）

> 仓库地址：https://github.com/sunnng/petit-pro （`main`）
> 本文说明：GitHub 上已有什么、哪些大文件因 `.gitignore`/GitHub 限制**不在仓库里**、如何把它们从旧机器带过去或重新获取、以及如何校验。
> 背景：`.gitignore` 忽略 `/vendor/`（约 2.98 GB）、`/build/`、`/dist/`；GitHub 单文件上限 100 MB、仓库不宜放 3 GB 二进制，所以这些必须走局域网/USB/网盘拷贝。
> **签名密钥 `build/signing/test.p12`（2,542 B）与 `vendor/tools/ecj.jar`（3.0 MB）已强制加入仓库跟踪**（`git add -f` 绕过 `/build/`、`/vendor/` 忽略），clone 即得，新机无需再拷这两样。

---

## 0. 本机已备好的离线镜像：`E:\petit-pro-vendor\`（换机优先用这个）

旧机已把新电脑缺的三个大件（外加 `tools`）原样镜像到 **`E:\petit-pro-vendor\`**，校验通过：

```
E:\petit-pro-vendor\
├─ apk\PetitPlanet_1.0.0.apk      1 个文件      560.4 MB   SHA-256 f0a010769c5d8472630a2caf6991f91d2cf0e72007edeb9b3cf4bf6144125b89
├─ ndk\android-ndk-r28c\          7,672 个文件  2,172.9 MB （r28c 原样目录）
├─ sdk\{platform-tools, build-tools\34.0.0, platforms\android-34}   11,145 个文件  248.1 MB
└─ tools\ecj.jar                  1 个文件      3.0 MB     SHA-256 f7686c4960cf70c2ebc5c500a73a8cfc04541b730c18f1c5c21329889b137f45
```

新电脑操作：

1. 把旧机的整个 `E:\petit-pro-vendor\` 拷到新机的同一路径（U 盘/移动硬盘/局域网均可，约 2.98 GB）；
2. clone 仓库、还原 vendor、自检、构建：

```powershell
git clone https://github.com/sunnng/petit-pro.git D:\dev\projects\petit-pro
robocopy E:\petit-pro-vendor\apk   D:\dev\projects\petit-pro\vendor\apk   /E /NFL /NDL /NJH /NJS
robocopy E:\petit-pro-vendor\ndk   D:\dev\projects\petit-pro\vendor\ndk   /E /NFL /NDL /NJH /NJS
robocopy E:\petit-pro-vendor\sdk   D:\dev\projects\petit-pro\vendor\sdk   /E /NFL /NDL /NJH /NJS
robocopy E:\petit-pro-vendor\tools D:\dev\projects\petit-pro\vendor\tools /E /NFL /NDL /NJH /NJS
cd D:\dev\projects\petit-pro
pwsh scripts\doctor.ps1      # 16 PASS / 0 FAIL
pwsh scripts\build.ps1       # -> dist\petit-pro.apk
```

> 若新机没有 E 盘：把 `petit-pro-vendor` 放到任意盘，把上面 robocopy 的源路径改成实际路径即可。`tools\ecj.jar` 与 `build\signing\test.p12` 已在仓库中，第 4 条 robocopy 只是覆盖式补齐、可省略。

---

## 1. GitHub 上已有的（clone 即得）

- 全部源码：`src/native/wrapper.c`（已含 netdiag/netdiag2/kcptap 调试模块）、`src/java/naiwa/**`、`src/assets/**`
- 全部脚本：`scripts/*.ps1`、`tools/**`（repack 等）
- 默认配置：`config/env.defaults.ps1`、`config/env.local.example.ps1`
- PC 参考源码：`reference/pc/**`
- 文档：`README.md`、`docs/*.md`（含 `PROTOCOL-REVERSAL-REPORT.md`、`ENVIRONMENT.md`、本文件）
- 本次会话全部协议产物（未被忽略的部分，约 15 MB）：`work/net/**`（分析脚本、pcap、密钥样本、大消息、`REPORT.md`、`bigmsgs/`）
- `vendor/tools/ecj.jar`（3.0 MB，ECJ 编译器；`git add -f` 已跟踪，clone 即得）
- `build/signing/test.p12`（2,542 B，APK 签名密钥；已跟踪）
- 忽略掉的运行产物：`work/net/libs/*.so`、`work/net/__pycache__/`（不需要；见 §3）

## 2. 不在 GitHub、另一台电脑必需补齐的（二选一：整包拷贝 / 重新下载）

### 2.1 最小集合（缺一不可，否则构建失败）

| 本机路径 | 大小 | SHA-256 | 说明 / 获取 |
|---|---|---|---|
| `vendor/apk/PetitPlanet_1.0.0.apk` | 560.4 MB | `f0a010769c5d8472630a2caf6991f91d2cf0e72007edeb9b3cf4bf6144125b89` | 原版底包，`package.ps1` 重打包输入；只能从原来源/旧机拷 |
| `vendor/tools/ecj.jar` | 3.0 MB | `f7686c4960cf70c2ebc5c500a73a8cfc04541b730c18f1c5c21329889b137f45` | ECJ 编译器（build-java 用）；**已提交在仓库（`git add -f`），clone 即得，无需拷** |
| `vendor/sdk/platform-tools/` | — | adb.exe `bae5ce98846b19caa74a34900850caa8b21d01976932b2ad83baeb5de5651aee` | Android SDK platform-tools |
| `vendor/sdk/build-tools/34.0.0/` | — | aapt2 `4c7300d84054aa5e970323166cd078c88cf653110e15a30fbe9f8fe55a6857c0`；apksigner.jar `eefdd6aed9db9fb849e4c98a50d8741e19d1b674ba6547220bcb9c3ed152123a`；zipalign `0876c4652cd53d794a89e091be400ecb03d47c5209a82253c17834fbbd17f8a0`；d8.bat `ccc279cdc020fc20cb7889d829b9dc36a462ce4fca8ac713088f6be100b714d0` | Android SDK build-tools 34.0.0 |
| `vendor/sdk/platforms/android-34/android.jar` | 25.1 MB | `6cea1df3efb77103ac3e2beb9bf4718964b0e0869ab16d39d29d5cbae1c147ad` | android-34 platform |
| `vendor/ndk/android-ndk-r28c/` | 2.17 GB | source.properties `c00aa236fdb205e9be9edd9e2169763e48aca52735efff4e16f34205d49783b5` | NDK r28c（clang 编译 wrapper.c） |
| `build/signing/test.p12` | 2,542 B | `05b8282d3d8181300f13fffeed0c15aea336a8175ad36b4422077e64365ea470`（口令 `android`，见 `config/env.defaults.ps1`） | **APK 签名密钥**：已提交在仓库里（`git add -f` 绕过 `/build/` 忽略），clone 即得。要与已装设备同签名才能 `adb install -r` 覆盖安装 |

> `build/signing/test.p12` 虽被 `.gitignore` 的 `/build/`、`*.p12` 匹配，但已用 `git add -f` 纳入版本控制并推送，`git clone` 后在 `build/signing/test.p12` 直接可用。SHA-256：`05b8282d3d8181300f13fffeed0c15aea336a8175ad36b4422077e64365ea470`。若丢失也可 `pwsh scripts/new-keystore.ps1` 重新生成（会换签名 → 需卸载重装）。

### 2.2 可选

| 路径 | 说明 |
|---|---|
| `config/env.local.ps1` | 本机私有路径覆盖（旧机被 gitignore，可能不存在；不创建也能用默认 `vendor/` 布局） |
| `work/net/libs/*.so` | 从真机拉下的 libil2cpp/libkcpnet 等分析件（被 `*.so` 忽略）；需要时用旧机 `work/net/libs` 或按 `REPORT.md` §5 从设备再 pull |
| `work/net/xor_key_*.bin` | 已提交在仓库里（小文件），但它们是**旧会话**的 key，换局/换设备需按 `REPORT.md` §4 从 `/proc/<pid>/mem` 重新取 |

## 3. 最快迁移方式：整目录打包（推荐）

在旧机（Windows）打包这几个目录/文件，用移动硬盘或局域网拷到新机相同相对位置：

```powershell
# 旧机
cd D:\dev\projects
# 压缩成约 1.3GB 的包（vendor 2.98GB 压缩后）；如走 USB 直接 robocopy 也可以
Compress-Archive -Path .\petit-pro\vendor, .\petit-pro\build\signing, `
  (Join-Path $env:USERPROFILE '.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python') `
  -DestinationPath .\petit-pro-portable.zip -CompressionLevel Optimal
```

或直接拷贝（新机先 clone 仓库到 `D:\dev\projects\petit-pro`）：

```powershell
git clone https://github.com/sunnng/petit-pro.git D:\dev\projects\petit-pro
robocopy D:\dev\projects\petit-pro\vendor \\NEWPC\share\petit-pro\vendor /E /PURGE   # 方向按实际写
```

最省事：旧机把 `D:\dev\projects\petit-pro\vendor` 和 `build\signing` 两个目录原样拷到新机同路径即可。

## 4. 新机自检与首次构建

```powershell
cd D:\dev\projects\petit-pro
# 1) 环境自检：目标 16 PASS / 0 FAIL（缺什么按提示放到 vendor/ 或写 config/env.local.ps1）
pwsh scripts\doctor.ps1
# 2) 需要时生成/放置签名（若从旧机拷了 test.p12 跳过）
# pwsh scripts\new-keystore.ps1        # 只有找不到旧密钥时才用
# 3) 全量构建：native -> ECJ/d8 -> repack -> zipalign -> apksigner -> dist\petit-pro.apk
pwsh scripts\build.ps1
# 4) 快速增量（只改 wrapper.c 时）
pwsh scripts\build.ps1 -SkipJava
# 5) 部署（同签名用 -r 保留数据；首次/签名变化需 -Uninstall，会清数据）
pwsh scripts\deploy.ps1 -Serial <设备序列号> -NoStart
```

依赖：Windows PowerShell 7（`pwsh`）、PATH 里的 `java.exe`（JDK 17/21，用于 apksigner/ECJ 驱动；若不在 PATH 写 `config/env.local.ps1` 的 `$JavaExe`）、Python 3.12（`work/net` 脚本用；设 `$env:PETIT_PYTHON` 或 `config/env.local.ps1` 的 `$Python`）。新机没有 `.dsh` 自带 Python 也没关系，仓库外工具而已；构建本身只用 clang/java。

## 5. 新机验证协议工具（可选，验证拷贝无误）

```powershell
$py = 'C:\Python312\python.exe'   # 改成你的 python
& $py work\net\test_protopp.py                 # 应 7 项 OK
& $py work\net\protopp.py selftest
```

`work/net` 的抓包/密钥是旧会话数据，用于离线验证工具即可；要对新设备注入仍需按 `docs/PROTOCOL-REVERSAL-REPORT.md` §1/§4 重新取当前会话 key、token 并触发 `pp_kcptap`（重装后的 wrapper 已带调试模块，`pp_netdiag*`、`pp_kcptap`、`pp_send_hex` 触发方式见报告）。

## 6. 一键核对清单

- [ ] `git clone https://github.com/sunnng/petit-pro.git`
- [ ] 把旧机 `E:\petit-pro-vendor\` 拷到新机 `E:\petit-pro-vendor\`，按 §0 的 4 条 `robocopy` 还原到 `vendor\{apk,ndk,sdk,tools}`
- [ ] 拷入 `vendor/apk/PetitPlanet_1.0.0.apk`（SHA-256 与 §2.1 一致）
- [ ] 拷入/解压 `vendor/ndk/android-ndk-r28c`（约 2.17 GB）
- [ ] 拷入 `vendor/sdk/{platform-tools,build-tools/34.0.0,platforms/android-34}`
- [ ] 确认 `vendor/tools/ecj.jar` 存在（仓库已跟踪，clone 即得）
- [ ] 确认 `build/signing/test.p12` 存在（仓库已跟踪，clone 即得；口令 `android`）
- [ ] `pwsh scripts/doctor.ps1` → 16 PASS
- [ ] `pwsh scripts/build.ps1` → `dist\petit-pro.apk` 生成且 apksigner verify 通过
- [ ] （可选）`work\net\test_protopp.py` → 7 OK
