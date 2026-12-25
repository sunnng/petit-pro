# Petit Planet（星布谷地）安卓端协议逆向与注入验证 · 会话总结报告

> 日期：2026-12-25　设备：PLQ110（Android 16 / SDK 36，arm64-v8a，adb `192.168.103.155:44169`，带 root）
> 目标包：`com.miHoYo.Planet` v1.0.0（仓库重打包版：`libmain.so` 注入 + `naiwa.Overlay` 悬浮窗）
> 最终目标：**通过协议获取当前场景所有生物信息并完成捕捉**。
> 本会话状态：传输层、应用加密、帧格式、注入通道、多类幂等查询及进场景快照均已打通；**野生生物清单的字段定位与捕捉请求尚未完成**（详见 §10、§11）。

---

## 0. 一句话结论

- 游戏实时流量是 **UDP 5341 上的 KCP 变种**（32 字节头），业务载荷 = `明文帧 XOR 4096 字节循环密钥`。
- 会话有**两把轮换密钥**：服务器在首条大消息（seq `0x0066`）里把本次会话主密钥 `K0`（base64）用启动密钥 `K1` 加密下发；业务帧随后用 `K0`。
- 明文帧 = `45 67` + `seq u16` + `headLen u16` + `payloadLen u32` + `PacketHead protobuf` + `payload protobuf` + `89 AB`。
- 通过进程内 hook `libkcpnet` 的 `kcp_packet_create` / `kcp_client_send_packet`，可以**把任意自构造的加密帧塞进游戏当前 live KCP 会话**（自动 sn/重传）；已实测服务器接受并回执。
- 已验证的协议能力：心跳、查服务器时间、按实体 ID 查归属（有效返回数据 / 无效返回 `retcode=301`）、本人玩家信息回显；**开放问题**：41 个场景实体明细与生物分类、捕捉请求。

---

## 1. 环境与工作流

| 项 | 值 |
|---|---|
| 设备 | PLQ110，Android 16（SDK 36），arm64-v8a，root（`su -c` 可用），系统自带 `/system/bin/tcpdump` 4.99.4 |
| 游戏 | `com.miHoYo.Planet` v1.0.0，入口 `com.mihoyo.combosdk.ComboSDKActivity`；`libil2cpp.so`(474 MB)、`libkcpnet.so`(asio_kcp，导出 `kcp_client_*`) |
| 宿主工具 | 仓库自带 NDK r28c / SDK / adb；Python 3.12（numpy、cryptography；本次 pip 安装 `zstandard`） |
| 构建 | `pwsh scripts/build-native.ps1` / `scripts/build.ps1 -SkipJava` / `scripts/deploy.ps1 -Serial 192.168.103.155:44169 -NoStart`；`check-guards.ps1` 通过 |
| 游戏 UI 坐标（2378×1080 实际像素） | 接受协议 `(1469,768)`；开始游戏 `(1183,813)`；进入游戏 `(1189,811)`；背包图标 `(2265,68)`；关背包 `(1882,48)` |
| 启动 | `adb shell am start -n com.miHoYo.Planet/com.mihoyo.combosdk.ComboSDKActivity`，约 28s 到标题 |
| 抓包 | `su -c "nohup tcpdump -i any -s 0 -U -w /data/local/tmp/xx.pcap [udp port 5341] >/dev/null 2>&1 &"`，pull 回 `work/net/` |

> 重装 APK 不会丢登录态/数据（`adb install -r`，同签名）；重启后进程 pid/会话 token/key 都会变，需重新取 key。

### 1.1 对 wrapper 的改动（`src/native/wrapper.c`）

新增三个只读/调试模块（默认不触发，不影响原有 9 项功能；构建与 guards 通过）：

1. **netdiag**：触发文件 `/data/local/tmp/pp_netdiag` → 枚举全部 IL2CPP 类，匹配关键字输出到 logcat。
2. **netdiag2**：触发文件 `/data/local/tmp/pp_netdiag_m` + 类名清单 `/data/local/tmp/pp_netdiag_classes` → 方法/字段（含字段偏移、方法结构 qword、代码 vma）写入 `/data/user/0/com.miHoYo.Planet/files/pp_netdiag_out.txt`。
3. **kcptap**：触发文件 `/data/local/tmp/pp_kcptap` → 安装 inline hook：
   - `kcp_packet_create` 导出桩（cave=`kcp_client_test_byte_check`）→ 记录调用方 (`__builtin_return_address`) 与密文前 40 字节；
   - `kcp_client_send_packet` 导出桩（cave+0x20）→ 记录 live `client` 指针；
   - 发送触发：文件 `/data/local/tmp/pp_send_hex` 存在 → 读取 hex → `kcp_packet_create(bytes,len)` → `kcp_client_send_packet(g_client,pkt)`。

安装要点：把 `libkcpnet.so` 导出 thunk 的 4 字节 `b` 指令改为跳到 cave stub（`ldr x16,#8; br x16; .quad hook`），`mprotect` 对应页为 RWX；需在 `libkcpnet.so` 已加载后触发（首次触发若报 `libkcpnet not loaded`，需删触发文件等待 >1.5s 再创建，因为 `g_kcptap_done` 置位后不会再重试）。

---

## 2. 传输层：UDP 5341 / KCP 变种

### 2.1 流量画像

`tcpdump` 过滤 UDP 5341；对端地址在会话间/过程中会变（观测到 `47.117.100.197:5341`、`47.117.103.95:5341`）。其余 443 TCP 为 TLS 登录/网关/上报/资源，非实时同步。

### 2.2 握手（20 字节明文包）

首次建连示例（旧会话）：

```
C→S  000000ff 00000000 00000000 499602d2 ffffffff
S→C  00000145 0002f483 ea4c2d84 499602d2 14514545
```

- 服务端回包第 8..11 字节 `ea4c2d84` 即随后帧的 **conv**（小端读 `84 2d 4c ea`）。
- 帧头前 4 字节是**每会话不同的 token**（旧 `83f40200`，pid 2937 `a3f70200`，pid 15906 `f2f60200`，pid 25755 `82fc0200`），不是固定魔数；解析时取该会话任一数据帧的前 4 字节。

### 2.3 KCP 帧头（32 字节，小端），一个 UDP 可串多帧

| off | size | 字段 | 说明 |
|---|---|---|---|
| 0x00 | 4 | token | 每会话；会话内所有帧相同 |
| 0x04 | 4 | conv u32 LE | |
| 0x08 | 1 | cmd | `0x51`=数据（有载荷），`0x52`=ACK/控制（无载荷） |
| 0x09 | 2 | wnd u16 LE | |
| 0x0b | 1 | frg | 数据帧常见 1 |
| 0x0c | 4 | ts u32 LE | |
| 0x10 | 4 | sn u32 LE | 发送序号；ACK 帧的 sn = 被确认帧的 sn |
| 0x14 | 4 | una u32 LE | |
| 0x18 | 4 | len u32 LE | 载荷长度 |
| 0x1c | 4 | reserved | 恒 0 |
| 0x20 | len | payload | 见 §3 |

### 2.4 载荷形态

- 常规小消息：一条 KCP 数据帧（≤1168 字节）装一条完整业务消息。
- **大消息被切成多条 KCP 消息**（每条 ≤1168）：首块开头是明文帧头（含总长度），后续块是续数据；**XOR 密钥流偏移跨块连续**，不能每块从 0 开始。
- 载荷业务加密 = 流密码复用；新会话/新进程 key 不同，均需从进程静态字段取（§4）。

---

## 3. 应用层明文格式

### 3.1 明文帧结构（对单帧完整消息）

```
45 67 | seq u16 BE | headLen u16 BE | payloadLen u32 BE | PacketHead (headLen B) | payload (payloadLen B) | 89 AB
```

- `10 + headLen + payloadLen + 2 == len(plain)`；**尾部 `89 ab` 是固定结束标记，不是校验**（全量 51/51、52/52 帧验证；无 CRC/MAC/签名）。
- 半字节流字段来源：反汇编 `F0DEC.A1348E229CCFC584` 显示 `buf[2:4]=rev(field@0x2c)`（seq）、`buf[4:6]=rev(field@0x2e)`（headLen）、`buf[6:10]=rev(field@0x28)`（payloadLen），随后依次拷 head、payload 两块，最后附 `89 ab`。
- `seq`：多为 c2s 请求→s2c 回执 `+1`；也有推送使用自己的 seq（如 `0x2307`、`0x139e`、`0x0964`）。
- `PacketHead` 字段（实测）：`f2` 可选（如 341/342、100/102、153、155、347…，随会话/类型）、`f3`（会话内递增或回显）、`f6`（毫秒时间戳）。回执通常原样回显请求的 PacketHead。
- `payload`：业务 protobuf；**消息类型由 payload 顶层字段号/形状区分**（如 f2/f3/f6/f11/f1 等）。

### 3.2 单帧完整消息的 payload 形状表（pid 15906 会话）

| 方向 | seq | headLen | payload 顶层 | 备注 |
|---|---|---|---|---|
| c2s/s2c | 0x0005 / 0x0006 | 10 | c2s: `f2=token`；s2c: `f3=token, f4=status(3/4/5)` | 心跳/echo |
| c2s/s2c | 0x2857 / 0x2858 | 12–13 | c2s: `f1=实体ID, f2=6, f3={f1=2,f2=1,f3=UID}, f11=<27/37B 浮点块>`；s2c: `f2=<同上结构>` | 实体状态同步（f11 含 fixed32 浮点） |
| c2s/s2c | 0x2861 / 0x2862 | 11 | c2s: `f1=实体ID, f2={f1=1,f3=UID}, f3={f1=type(3/5), f2=configId(90000125/195000162), f7, f8}`；s2c: `f2=<同结构 echo>` | 实体登记/描述 |
| c2s/s2c | 0x11ed / 0x11ee | 12–13 | c2s: `f6={... f2=实体ID, f3=40024, f8="NPCBubble_40024_1_1", f10=...}`；s2c: `f2=<同上>` | NPC 气泡交互 |
| c2s/s2c | 0x0a90 / 0x0a91 | 7 | c2s: `f1=T_client(ms)`；s2c: `f2=T_client, f3=serverMs` | 查服务器时间 |
| c2s | 0x03e2 | 13 | `f1=实体ID` | 查实体 |
| s2c | 0x2307 | 13 | `f1={f1=2,f2=1,f3=UID}, f2={f1=实体ID,f2=UID}, f3=<varint UID 字节>, f4=UID` ×3 | 实体归属记录 |
| s2c | 0x03e3 | 13 | 有效: `f2={f1=实体ID}`；无效: `f1=301(错误码), f2={f1=实体ID}` | 收尾/错误 |
| c2s/s2c | 0x0965 / 0x0964 / 0x0966 | 10 | c2s: `f1={f1=UID,f2={f1=2^49,f2={f1=2^49+0xa0,f101=...}}}`；s2c 0x0964: `f1=UID,f2=<同>`；0x0966 空 | 本人玩家信息上报/回执 |
| s2c | 0x139e | 11 | `f3={f1=UID, f2={f1=实体ID,f2=UID} ×8}` | 玩家名下实体清单推送 |
| c2s/s2c | 0x067b / 0x067c | 10 | 空 payload | 开背包时出现（×2 回执） |
| s2c | 0x0066 | 9 | 见 §7.2 | 大消息：下发会话主密钥 |
| 其它 | 0x2859/0x285a、0x2861/0x2862、0x0395/0x0396/0x0397、0x0643… | | | 进场景阶段新出现 |

---

## 4. 加密层：重复密钥 XOR + 两把 4096B 密钥

### 4.1 算法（`libil2cpp.so` vma `0xcbed0ec` 函数，`F0DEC.E4CC7B4606EA5E5D(MemoryStream)` 内调用）

```
for i in 0..len-1:  data[i] ^= key[i % keylen]      # keylen = 4096
```

- 密文在 `libkcpnet.kcp_packet_create(Byte[] data, Int32 len)` 被交给 native 之前已是密文（`kcptap` 抓到的 data 与线上载荷一致）。
- 反汇编 `0xcbed0ec`：从静态 `System.Byte[]` 取 4096 字节密钥，逐字节 XOR 并取模循环。
- 该函数按**静态开关字节**选密钥槽：`vma 0x1c7e9244` 标志 ==0 选 `0x1c7beca0`，否则选 `0x1c7beca8`（两者都是 `System.Byte[]` 指针，`length@+0x18=0x1000`，数据 `@+0x20`）。
- 读取方法：libil2cpp 某个 r-xp 映射起点 `S` → `bias = S - 0x81df000`；`slot = bias + 0x1c7beca0`；从 `/proc/<pid>/mem` 读 8 字节指针 `obj`；读 `obj+0x18` 长 4096；读 `obj+0x20` 即 key。
- 进程内地址布局高度确定（zygote 继承）：不同 pid 的 byte[] 对象常在同一地址，但**内容每进程不同**。

### 4.2 已取出的密钥（字节开头 / 文件）

| pid | 用途 | 开头 | 文件 |
|---|---|---|---|
| 2937 | 会话 key（重装后第一局） | `30 53 6b 59 2b e4 82 f2 e6 77 2a 0f a2 de ff ce …` | `work/net/xor_key_2937.bin` |
| 15906 | 会话 key | （未打印前缀，见文件） | `work/net/xor_key_15906.bin` |
| 25755 | 会话主密钥 K0（slot0） | `de 2f 60 96 0c 37 1b e8 c3 68 48 67 63 14 81 b6 …` | `work/net/xor_key_25755.bin` |
| 25755 | 启动/下发密钥 K1（slot1） | `4d 52 39 a2 e1 3b 11 e9 68 f9 f2 0f f9 15 0c 1e …` | `work/net/xor_key_25755_slot1.bin` |

### 4.3 两把钥匙的发现（pid 25755 进场景抓包）

- `K1` 能解开启动首包（c2s sn=0）与服务器首条大消息 `s2c sn=0..4`（seq `0x0066`，5577 字节，5 块，连续 keystream）。
- 该消息 payload 顶层：`f3=UID`、`f4="v2_cf9b5ba688a4e56cbbc31996bea046afbf6f8d46"`、`f7="476465749"`、`f24="180.165.62.192"`、**`f25`=5464 字符 base64**；base64 解码得到 4096 字节 = `de2f6096…` = `K0`（即 slot0）。→ **服务器在 seq 0x0066 里下发了本会话主密钥 K0**。
- 之后 431 帧可用 `K0` 解出 `4567` 魔数（含多块首帧）；`K1` 仅启动期少量帧使用。

---

## 5. 工具链（`work/net/`）

| 文件 | 作用 |
|---|---|
| `flowstat.py` | 极简 pcap → IP/TCP/UDP 流统计（无第三方依赖） |
| `parse_kcp.py`、`pbpeek.py`、`ks_analysis.py` | 早期 KCP 帧解析/载荷试探/统计 |
| `protopp.py` | **编解码库**：`parse_frames`/`build_frame`、`xor_stream`、`pb_decode`(递归)、`parse_plain`/`build_plain`、`decode(captured_hex,key)`、`encode(plain_obj,ctx)`、`send(encoded_bytes,session)`；CLI `selftest` |
| `test_protopp.py` | **7 项验收测试**（解码首帧、全量密文回环、kcptap 样本、build_frame、send UDP 回环/dry-run 等）全过 |
| `decrypt_kcp.py` | 早期对 game2.pcap 的解密脚本（magic/token `a3f70200`、key 2937） |
| `ppctl.py` | **`query_entity(entity_id)` 封装**：构明文→加密→adb 写 `pp_send_hex`→抓包→解密解析→JSON；CLI `python ppctl.py entity <id>` |
| `entq_*`、`timeq_*`、`tamperA/B_*`、`pinfo_*`、`replay1_*` | 各次注入实验的明文/密文 hex |
| `snapshot_entity_pairs.txt` | 从快照 `s2c_sn8` f17 提取的 41 条 `实体ID UID` |
| `bigmsgs/` | 重组出的大消息 `.bin` 与解压后 `.dec.bin`（`s2c_sn8_len4622.dec.bin` 等） |
| `maps*.txt`、`netdiag*_out.txt` | 运行时 maps / 类方法字段导出证据 |

pcap 清单：`game.pcap`（旧会话，TCP/UDP 全景）、`game2.pcap`（pid 2937）、`game3..game6.pcap`（pid 15906 稳态）、`game7.pcap`（开背包）、`game8.pcap`（时间查询注入）、`game9..game11.pcap`、`game12/13.pcap`（0x0965 测试）、`game_id529/id533.pcap`、`enter.pcap`（pid 25755 进场景全过程）、`ppctl_last.pcap`。

构建/验证命令：

```powershell
$py = 'C:\Users\1\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\python.exe'
& $py work\net\test_protopp.py
& $py work\net\protopp.py selftest
```

---

## 6. 进程内注入与单字段篡改（全部实测）

注入通道：`pp_kcptap` 安装 hook → `pp_send_hex` 写密文 hex → 游戏泵（UI 线程，每 1000ms 检查）读文件 → `kcp_packet_create` → `kcp_client_send_packet`；`ret=0`。日志例：

```
kcptap: installed thunk=… real=… cave=… hook=…
kcptap: captured client=0xb400007e09a00000 pkt=…
kcptap: send trigger / send file bytes=26 client=… / send packet_create -> … / send_packet ret=0
```

| 实验 | 发送（c2s） | 服务端响应（解密后） | 结论 |
|---|---|---|---|
| 原样重放心跳（26B，seq 0x0005，旧 ts） | sn=333 密文与注入完全一致 | `s2c sn=685 seq 0x0006`：head 同（f3=194, f6=旧ts）；payload `f3=139826(回显 f2), f4=5` | 服务器接受注入并回执；连接继续、游戏在线 |
| A：payload `f2` 139826→139827 | sn=721 | `s2c sn=1097`：payload `f3=139827, f4=5` | 改业务值被解析并回显；无签名 |
| B：PacketHead `f6` ts +1000ms（比当前旧 229s） | sn=821 | `s2c sn=1207`：head f6=改后值；payload `f3=139826` | 时间戳无新鲜度校验、照原样回显 |

→ 应用层无签名/MAC/变长校验；结构约束仅为：`45 67`、长度自洽、protobuf 合法、`89 ab`、外层 XOR。

---

## 7. 幂等查询专题

### 7.1 查服务器时间（`0x0a90 → 0x0a91`）

- 请求：`seq 0x0a90`，head 仅 `f6=T`，payload 仅 `f1=T`（毫秒）；26 字节。
- 回执：payload `f2=T`（回显），`f3=服务器当前毫秒`。
- 注入自造 `T=1234567890123`（2009 年）→ `s2c sn=1944 seq 0x0a91 head f6=1234567890123 payload f2=1234567890123, f3=1798186808263`。服务器不校验新鲜度，f3 即服务器时间。
- 文件：`timeq_plain.txt` / `timeq_hex.txt` / `game8.pcap`。

### 7.2 查实体归属（`0x03e2 → 0x2307 ×3 + 0x03e3`）

请求模板：`seq 0x03e2`，head `f2=153, f3=277, f6=1798186340593`（13B），payload `f1=实体ID`（10B）。
回包：
- `0x2307`（×3，内容同）：`f1={f1=2,f2=1,f3=UID}`（对多个有效实体恒定，像归属/账号描述）、`f2={f1=实体ID,f2=UID}`、`f3` len4 = packed varint `[UID]`、`f4=UID`；无更深嵌套、无位置/属性。
- `0x03e3`：有效 `f2={f1=实体ID}`；无效 `f1=301` + `f2={f1=实体ID}`。

实测（game10/11、id529/id533）：…573、…529、…533 有效 → `0x2307`×3+收尾；…574 无效 → 仅 `0x03e3 f1=301`。
封装：`ppctl.py entity <id>` 全自动（注入 sn、回执 sn 见 `ppctl_last.pcap`；有效例 injected_sn=3045 → responses 3589–3592；无效 injected_sn=3086 → 3637 retcode 301）。

### 7.3 玩家信息候选（`0x0965 → 0x0964 + 0x0966`）

- c2s payload：`f1={f1=106530645(UID), f2={f1=2^49, f2={f1=2^49+0xa0, f101=…}}}`；自然周期出现。
- **测试 1（只改内层 UID 106530645→106530646）**：c2s sn=3172，game12.pcap → 服务器回 `s2c sn=3727 seq 0x0964`，payload UID 仍为 **106530645**（会话真实 UID），随后 `s2c sn=3728 seq 0x0966` 空 ack。→ 服务器以会话身份覆盖，**不能借它查别人**。
- **测试 2（只改标志位 f2.f1 的 varint 2^49→2^49+1）**：c2s sn=3258，game13.pcap → **无 0x0964 数据**，仅 `s2c sn=3823 seq 0x0966` 空 ack，后续正常。→ 标志位经服务端校验。
- 结论：`0x0965` 是“本人玩家信息/状态上报”，`0x0964` 为服务器核定后的回执；是幂等的“查自己”通道，非任意 UID 查询。

### 7.4 背包

点开背包（`game7.pcap`，2.49 MB）：UDP 5341 只新增空 payload 的 `c2s seq 0x067b → s2c 0x067c ×2`；同时出现新的 TLS 流 `192.168.103.155 → 47.117.132.1:443`（12 包 / 12 KB）。KCP 上无物品列表 → 背包走 HTTPS 或客户端缓存/推送，不在当前 KCP 路径。

---

## 8. 进场景快照（`enter.pcap`，pid 25755）

- token `82fc0200`，conv `5f34caae`；`enter.pcap` 766 KB，UDP 5341 数据报 515 个；按 `(dir,sn)` 去重后 **659 条数据帧**；用 K0 直接解析：388 条严格符合单帧信封（431 条能见 4567 魔数）；多块消息需重组。
- **多块消息重组**：按 sn 顺序；首块开头 `4567 …` 给出总长 `tot=10+hl+pl+2`；连续累加后续块、XOR 偏移连续，直到 tot 且末两字节 `89 ab`。s2c 重组出 **19 条多块消息**（另有 273 条单帧完整）；c2s 2 条（sn=108：40 块/46005 B；sn=151：2 块/2132 B）。
- 其中 **7 条 payload 以 `ZSTD`+zstd 帧头 (`28 b5 2f fd`) 开头**，用 `zstandard` 解压：

| 文件 | 消息 seq | 明文总长 | 解压后 | 顶层形状 |
|---|---|---|---|---|
| `s2c_sn8_len4622.dec.bin` | 0x10cd | 4622 | 19636 | f1(19630B), f2=1 |
| `s2c_sn48_len5593.dec.bin` | 0x0662 | 5593 | 14986 | 重复 f1（7B…6426B） |
| `s2c_sn83_len3235.dec.bin` | 0x07e1 | 3235 | 6212 | 重复 f5 六条 |
| `s2c_sn98_len6089.dec.bin` | 0x0dad | 6089 | 16993 | 大量 f1(15B) |
| `s2c_sn127_len9566.dec.bin` | 0x23f1 | 9566 | 37768 | 大量 f1(5B) |
| `s2c_sn136_len1608.dec.bin` | 0x23f5 | 1608 | 4455 | f1(4452B) |
| `s2c_sn352_len6220.dec.bin` | 0x1389 | 6220 | 20838 | f1(20819B), f2(13B) |

- 未压缩多块（protobuf 直出）12 条：sn=24(1186)、26(1730)、54(13899)、67(2248)、88(1769)、108(4853)、140(1290)、166(3633)、**176(173024，149 块)**、333(1672)、348(1220)、410(2753)。sn=176 顶层 `f1` 巨大（~173006B），开头 `9e 65 34 01 00 01 00 00…` 疑为另一种打包/压缩，未解。

### 8.1 快照 `s2c_sn8`（seq 0x10cd）结构

解压 19636B → `top={f1:19630B, f2:1}`；`f1=pb_decode → {1:<10B>, 2:<26B>, 3:<4640B>, 4:<14944B>}`。

- `1`: `{f1=UID, f2=…}`
- `2`: `{f1=UID, f2={f1=UID, f2=<"bin"+8B?>}}`
- `3`（4640B，场景组件）：字段 f10–f23；其中
  - `f17`（697B packed）：`0a 0f 08 <varint 实体ID> 10 <varint UID>` × **41 条** → **41 个实体 ID，全部 `0x2032cc3aa80000xx` 段，UID 全部 106530645**。已存 `snapshot_entity_pairs.txt`。
  - `f14`：多条 `{f1=3,f2=…}` 类型映射；`f18/f19/f20`：列表/嵌套表（含 UID、实体 ID、配置 id 等）；`f23`：嵌套表。
- `4`（14944B）：顶层重复 f2(~41 条, 值 1/3)、f5、f13、f14、f18… → 疑为每实体详情表，**尚未与实体 ID/类型对上**。

### 8.2 已知实体侧写（来自稳态抓包，pid 15906 会话）

- `0x2857` 周期状态同步：7 个实体 ID（…0041/0011/0039/004d/0009/0015/003d）；`0x2858` 回包里对应 `f2={f1=实体ID, f2=9, f3={f1=2,f2=1,f3=UID}, f11=<含 fixed32 浮点/坐标的块>}`。进场景时另有 7 个有效 ID（…0099, …0085, …0005 …）出现在快照 f17。
- `0x139e` 推送（sn=415，167B）：`f3={f1=UID, f2={f1=实体ID,f2=UID}×8}`，含 7 个 0x2857 实体 + 1 个异类 ID `d4ba98cb8180808010`。
- `0x2861/0x2862` 实体登记：`f3={f1=type(3/5), f2=configId(90000125/195000162), f8={…}}` → 说明**实体类型与配置 ID 在协议里可读**，可用于识别生物类别。

---

## 9. 错误 / 教训

1. 一开始把 `89 ab` 当成校验；实为固定结束标记。按“去掉尾部 2 字节再解 protobuf”才正确。
2. 误以为明文 body 是单一 protobuf；实际是 `PacketHead` + `payload` 两块，由 `headLen/payloadLen` 分隔。
3. 误以为 token/魔数固定 `83f40200`；每会话不同（由握手决定），`protopp` 解析需传该会话 token。
4. logcat 输出过多会被 chatty 丢弃 → 诊断结果改写文件（app `files/pp_netdiag_out.txt`）。
5. 触发文件状态机：`g_*_done` 置位后必须让触发文件不存在 ≥1 个泵周期（约 2s）才会复位；`kcptap` 首次在 libkcpnet 加载前触发会失败且不重试。
6. 只改 `XOR key` 不够：多块大消息必须**连续密钥流**跨块累加偏移。
7. 大 payload 的 `ZSTD` 头（`5a 53 54 44`）+ zstd 魔数 `28 b5 2f fd`；`tar.exe` 不识别裸流，装 `zstandard` 解压。
8. 不要从 PC 另开 socket 发 KCP：会话绑定游戏 socket/源端口；要用进程内 live client（`pp_send_hex`）。

---

## 10. 当前对“最终目标”的完成度

| 目标环节 | 状态 |
|---|---|
| 抓取/解密实时同步 | ✅（UDP 5341 + K1/K0 + 连续 XOR；zstd 快照可解压） |
| 构造合法包并注入 live 会话 | ✅（心跳原样重放、篡改 payload、时间戳、时间查询、实体查询、玩家信息均被服务端处理） |
| 幂等查询 | ✅ 服务器时间、实体归属（`query_entity`）；✅ 本人玩家信息（不可查他人） |
| 全场景生物信息 | 🟡 已拿到场景快照结构 + 41 个实体 ID/UID 清单、实体登记（type+configId）与状态同步（含位置浮点）格式；**尚未把 41 条记录映射为鱼/虫/海鲜等具体生物，也未确认是否存在更多非 f17 实体** |
| 协议层捕捉 | ❌ 未开始：尚未抓到/构造捕捉请求；仓库已知的进程内请求名可作候选（`InsectNet.GasSendCatchByNetReq`、`SeaHunting.SendSeaHuntingSucceededMsg`、`Request_PlayAttackReq`、`Request_CatchInsectReq` 等） |

### 下一步（按优先级）

1. **解 `s2c_sn8` 的 `f4`（14944B）与 `f3` 的 f14/f18/f19/f20/f23**，把每个实体 ID 映射到 `{type, configId, 坐标/朝向, 其他状态}`；同时解析 `s2c_sn352`、`sn48`、`sn98`、`sn127`、`sn136` 等 zstd 快照（可能为后续增量/其他系统表）。
2. **识别生物类型**：用 `0x2861/0x2862` 的 `type/configId` 与场景观察（鱼、虫、海鲜、NPC）对照；配置 ID 很可能是客户端本地表（如 40024 为 NPC 气泡、40024_1_1），需从内存/配置资源取名称映射。
3. **拿捕捉请求样例**：在游戏内手动捕捉一次（通过悬浮窗或触屏），同时用 tcpdump + kcptap（可重装含 hook 的同一 APK 后触发）抓取新的 c2s 消息类型，解密出 payload（目标实体 ID、工具/动作参数）。
4. **照 `query_entity` 模式做 `capture_creature(entity_id)`**：改目标 ID、调整 seq/head，注入并对比回执与实体消失/背包变化（服务端权威校验仍需实测）。
5. 待办大块：`s2c sn=176`（173 KB）未解、`c2s sn=108`（46 KB）未解、背包走 TLS 未解。

---

## 11. 关键文件索引（工作目录 `D:\dev\projects\petit-pro\`）

```
src/native/wrapper.c                  # 注入框架 + netdiag/netdiag2/kcptap（本轮新增）
work/net/REPORT.md                    # 第 1–12 节逐轮记录（本文件是其总编）
docs/PROTOCOL-REVERSAL-REPORT.md      # 本报告
work/net/protopp.py                   # 编解码库（decode/encode/send）
work/net/test_protopp.py              # 7 项验收测试
work/net/ppctl.py                     # query_entity(entity_id) 全自动封装
work/net/xor_key_2937.bin             # 会话 key（pid 2937）
work/net/xor_key_15906.bin            # 会话 key（pid 15906）
work/net/xor_key_25755.bin            # K0（pid 25755）
work/net/xor_key_25755_slot1.bin      # K1（pid 25755）
work/net/enter.pcap                   # 进场景全量抓包（pid 25755）
work/net/bigmsgs/                     # 重组大消息 + .dec.bin（zstd 解压）
work/net/snapshot_entity_pairs.txt    # 快照 f17 的 41 条 (实体ID,UID)
work/net/game*.pcap, game2..13, game_id*.pcap, ppctl_last.pcap
work/net/entq_*、timeq_*、tamper*、pinfo_*、replay1_*
```
