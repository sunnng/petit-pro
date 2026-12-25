# Petit Planet 网络协议侦察报告（第一轮）

## 0. 结论

- 传输层已抓到并解出帧格式：**主游戏流量是 UDP 上的 KCP 变种**（不是 TCP），服务器 `47.117.100.197:5341`。
- KCP 之上的应用载荷是**加密的**：逐消息复位、同会话固定密钥流的流密码（XOR 型）。**尚未拿到密钥流/算法入口**，因此还没解出 protobuf，也没能构造被服务器接受的新包。
- 之前设想的「VPN → TCP 代理 → 改包」对这套流量不成立：实时同步走 UDP/KCP，TCP 代理看不到它。

## 1. 抓包

环境：Android 16 / PLQ110，adb 有 root（`su -c` 可用），`/system/bin/tcpdump 4.99.4`。

```
adb shell su -c "tcpdump -i any -s 0 -U -w /data/local/tmp/pp_cap.pcap"
# 启动游戏 → 接受协议 → 下载 309MB 资源 → 标题「开始游戏」→ 进入场景挂机 33s
adb pull /data/local/tmp/pp_cap.pcap work/net/game.pcap      # 3,981,996 bytes
```

`game.pcap` 为 33 秒落地后的场景流量（3298 帧）。

## 2. 流量分类（work/net/flowstat.py）

| 流 | 性质 |
|---|---|
| UDP `192.168.103.155:49780 ↔ 47.117.100.197:5341` | **游戏实时协议**，221 上行 / 其余下行，517 KB / 33s |
| TCP `…:443 → 47.123.2.227 / 61.170.80.x / 122.228.74.x` | TLS（登录/网关/上报） |
| TCP 下载大文件 | 资源（下载阶段；抓包时已剔除） |
| UDP 1900/5353/2200 等 | 局域网 SSDP/mDNS |

## 3. UDP 5341 协议

### 3.1 握手（各 20 字节，明文）

```
C→S  000000ff 00000000 00000000 499602d2 ffffffff
S→C  00000145 0002f483 ea4c2d84 499602d2 14514545
```

`ea4c2d84` 即随后 KCP 帧头的 `conv`（小端读取 `84 2d 4c ea`）；`0002f483` 成为每帧魔数（小端 `83 f4 02 00`）。

### 3.2 KCP 帧（32 字节头 + 载荷；一个 UDP 报文里可串接多个帧）

| off | size | 含义（观测） |
|---|---|---|
| 0x00 | 4 | magic `83 f4 02 00`（LE 值 0x0002f483） |
| 0x04 | 4 | conv，会话 `ea4c2d84` LE |
| 0x08 | 1 | cmd：`0x51`=数据，`0x52`=ACK/控制（永远无载荷） |
| 0x09 | 2 | wnd（LE） |
| 0x0b | 1 | frg，数据帧均为 1 |
| 0x0c | 4 | ts（递增、非单调） |
| 0x10 | 4 | sn（发送序号，LE） |
| 0x14 | 4 | una（对端已收序号） |
| 0x18 | 4 | len（本帧载荷字节数） |
| 0x1c | 4 | 恒 0 |
| 0x20 | len | 应用载荷（密文） |

解析结果（`parse_kcp.py`）：上行 686 帧（168 数据帧 / 54,081 字节），下行 858 帧（690 数据帧 / 413,927 字节），零解析失步。示例：

```
c2s sn=0 len=85  083539c7e13211e968b9ea0ec9c1eaf6...
c2s sn=1 len=523 a06dec01d50c5bedc7bf2ba9ea95304f...
c2s sn=2 len=21  a06dc0efd50c5bedc6492ba8eadd354f4977ca2f6f
c2s sn=3 len=26  a06de6f6d5025bedc64e03093ec3070da2d55c422c656dac651d
```

### 3.3 应用载荷是密文（关键证据）

- 直接按 protobuf 线格式解析全部失败（`badwire`）；高熵。
- 同一方向的连续消息在相同位置大量字节相同，只有少数位置变化，例如 sn7..13（同长度 57/62 的移动同步）：
  ```
  a06dc407d50e5bedc66e23a8c22de83c7235210cf0b24e186c76d5eb64b22011
  a06dc407d50e5bedc66b23afc22ce83c7235210cf0b252186c76d5eb64b22011
  a06dc407d50e5bedc66b23aec223e83c7235210cf0b20a186c76d5eb64b22011
  ```
- 跨消息同位置字节相等率 ≈ 50%，且长度不按 16 字节对齐（21/23/26/57/62/523…）→ 流密码，且每条消息复位到**同一密钥流**（同会话）。
- 周期测试（lag 1…1024）相等率均 ≈ 1/256 → 不是短周期重复密钥。
- 候选假说：RC4 / AES-CTR(固定 nonce) / MT19937 流（见下）。都用同样会话/固定种子重置时与观测一致。

## 4. 运行时侦察（不需要 Frida；走 root + 自研 wrapper 诊断）

给 `src/native/wrapper.c` 增加了两段只读诊断（触发文件 `/data/local/tmp/pp_netdiag`、`/data/local/tmp/pp_netdiag_m`，方法表输出到
`/data/user/0/com.miHoYo.Planet/files/pp_netdiag_out.txt`，类列表 `/data/local/tmp/pp_netdiag_classes` 一行一个类名）。
据此在 Android 16 / 该版本游戏上确认：

- `Kcp.KcpNative`（20 个 P/Invoke）：`kcp_client_create/connect/send_packet/try_deque_event/…`，`kcp_packet_create(Byte[], Int32)`、`kcp_packet_create(Byte*, Int32)`。
- `Kcp.Packet`：仅包一层 `KcpPacket*`（`Initialize(Byte[], Int64)`、`CopyTo`、`Length`）——不是密码层。
- `miHoYo.HYG.Network.NetHandler`（64 方法）：`PackAndSend(IProtoMessage, bool, uint)`、`Send(int, byte[], Action)`、`SendRpc`、`ProcessNetPacket`、`CheckRectCode`、`SendData`。
- `miHoYo.HYG.Network.NetManager`（157 方法 / 84 字段）：`SendPacket(F0DEC767047ED33D, string)`、`OnReceivePacket(F0DEC…)`、`OnReceivePacketStruct(BD61…)`、`NetworkTick`、`ConnectGameServer(ClientType, string, ushort, int)`；字段 `_client : A194B13FC5822776`。
- `F0DEC767047ED33D`（收发包对象，28 方法）：含 `Proto.PacketHead` 字段(@0x20)、`Byte[]` 缓冲(@0x10/@0x18)、大内联缓冲（字段偏移到 0x5b28）。关键方法：
  - `B3FADD7765552CCC(ref Byte[] buf, ref Int32 off, Google.Protobuf.IMessage msg, Boolean)` → 序列化 protobuf 进缓冲
  - `ADDAA4491A69AC03(Int32, Byte[], out F0DEC…, Boolean)`、`B4770E924BF877E8(Span<Byte>, out F0DEC…, out Int32)` → 解析入口
  - `F4C7D7C65BE13458()`、`A1348E229CCFC584(Byte[])`、`EC66431F33D0D48E(Int32, Byte[], Int32)`
- `BD61BA4E647DFE93`（收包结构，19 方法 / 13 字段）：`Kcp.Packet`、`PacketHead`、多组 ushort/uint。
- `MoleMole.MTEncrypt`：字段 `ax: UInt64[]`(312)、`idx/mx/nx`，方法 `init(UInt64 seed)`、`next(): UInt64`、`Check(UInt64)` —— 标准 **MT19937-64** 结构，疑为网络流/随机源，但尚未证实用于载荷加密。
- `Kcp.KcpNative`、`NetManager` 方法体（经 `/proc/<pid>/maps` + `il2cpp_method` 结构 q2 槽 → libil2cpp.so 偏移）已可反汇编；`F0DEC` 方法体内未见 `eor` 类 XOR 循环，说明加密不在 F0DEC 的序列化里，而在更下游（`A194…`/发送包装层）。

## 5. 未完成 / 下一步

1. **确定密文生成点**：对 `Kcp.KcpNative.kcp_packet_create(Byte[]…, Int32)`、`kcp_client_send_packet` 做进程内 inline hook 或调用追踪，对比「F0DEC 序列化输出」与「KCP 线上载荷」；差在哪一层，密码就在哪一层。
2. **取密钥**：若是流密码（RC4/CTR/MT19937），找到承接会话密钥的字段（如 `_client` 对应的 A194 类、或其静态字段）；或直接用游戏自己的 `ADDAA4491A69AC03 / B3FADD…` 做加解密 oracle。
3. **构造**：拿到明文格式（`PacketHead` + protobuf）后，可续用进程内 `NetHandleExtension.Request_*` 让服务器认可；纯离线伪造需要同时复刻会话载荷加密与 sn/una 状态。

## 6. 文件

```
work/net/game.pcap          33s 场景流量抓包
work/net/flowstat.py        pcap → IP/TCP/UDP 流统计（无第三方依赖）
work/net/parse_kcp.py       UDP 5341 → KCP 帧头/载荷解析
work/net/pbpeek.py          载荷 protobuf 试探（证实非明文）
work/net/ks_analysis.py     载荷统计（同位置相等率、autocorrelation、字节分布）
work/net/netdiag*_out.txt   运行时类/方法/字段导出
work/net/libs/              从真机拉下的 libkcpnet/libHoYoNetworkSDK/libMHYComboCrypto/libil2cpp
```

## 7. 第二轮：已定位并取出业务层密钥流（XOR 流）

### 7.1 线上格式补充

- 每帧头 4 字节是**每会话不同的 token**（旧会话 `83 f4 02 00`，新会话 `a3 f7 02 00`），
  不是固定魔数；其余帧头布局不变。抓包解析时用该会话首个数据帧的前 4 字节。
- 握手 20 字节包给出该 token 与 conv。

### 7.2 进程内 hook 结果（kcptap）

`src/native/wrapper.c` 新增 `kcptap`：把 `libkcpnet.so` 导出桩 `kcp_packet_create` 的
`b` 指令改指向本库 stub（`mprotect` RWX 成功），记录传给 native 的 data/len/返回地址，再转发。

```
kcptap: installed thunk=0x7c6657cfe0 real=0x7c6657a9dc cave=0x7c6657d068
kcptap: create#0 len=110 lr=0x7cc2aca614 data=75347ab42bef82f2e6203a4cbab1cf29...
```

`lr` 落在 `Kcp.Packet.Initialize(Byte[], Int64)`（vma 0x1049d534）；其调用方
vma 0xcc67578：先调 `F0DEC.E4CC7B4606EA5E5D(MemoryStream)`（vma 0xc58b650）填缓冲，
再取 MemoryStream 的 buffer/len 进 `Kcp.Packet.Initialize`。

### 7.3 加密函数（vma 0xcbed0ec）

`F0DEC.E4CC7B4606EA5E5D` 填完缓冲后调用 `0xcbed0ec(data, len)`：典型**重复密钥 XOR**
```
for i in 0..len-1: data[i] ^= key[i % keylen]
```
密钥是静态 `System.Byte[]`，vma `0x1c7be000+0xca0`（开关字节 `0x1c7e9244` 为 0 时）；
本次进程（pid 2937）里对象在 `0x7000b22a00`，`length@+0x18 = 4096`，数据 `@+0x20`。
已 dump：`work/net/xor_key_2937.bin`（4096 B，开头 `30 53 6b 59 2b e4 82 f2 e6 77 2a 0f ...`）。

### 7.4 验证

`decrypt_kcp.py`（密钥 `xor_key_2937.bin`，magic `a3f70200`）解 `game2.pcap` 51 条唯一数据帧：

```
c2s sn=667 len=77  plain=4567 2857 000d 0000 0034 10d50218d20430f9ecaae1aa34...
s2c sn=1041 len=79 plain=4567 2858 000d 0000 0036 10d50218d20430f9ecaae1aa34...
c2s sn=669 len=112 plain=4567 11ed 000d 0000 0057 10d60218d40430e8f0aae1aa34...
```

明文 = **10 字节帧头**（`45 67` | 请求号 u16，响应=请求+1 | 长度 u16 | 0x?? …）+ **protobuf**
（从第 10 字节起：`10 d5 02 18 d2 04 30 <时间戳varint> 08 <大id> 10 06 1a 09 …`）。
kcptap 截到的 `75 34 7a b4 2b ef 82 f2 e6 20 3a 4c …` XOR key 得 `45 67 11 ed 00 0b 00 00 00 57 …`，
与线上解出的同前缀明文一致，确认：**KCP 载荷 = 明文帧 XOR 4096 字节循环密钥**。

### 7.5 构造发包现在具备的条件

- 加密/解密：XOR 4096 字节密钥（同进程会话有效；换会话需重新从内存取，密钥会随进程变化，需再确认是否每会话重新生成）。
- 帧格式：10 字节头 + protobuf；命令号/请求号规则可从明文与 `F0DEC.B3FADD7765552CCC`/`ADDAA4491A69AC03` 对照进一步还原。
- 发送路径二选一：① 代理侧 KCP 双端终结 + 用密钥重加密后塞入会话 B；② 进程内直接调 `NetHandleExtension.Request_*`（自动带上下文、自动加密）。

## 8. 第一步离线结论（校验与字段表）

### 8.1 没有变长校验：尾部是固定 `89 AB`

- game2.pcap 的 51 条唯一明文帧（52 次含重传）末尾两字节**全部是 `89 ab`**，是结束标记，不是 CRC/sum。
- 帧内也没有独立校验字段；KCP 帧头 reserved=0。**改包只需重算长度字段并保留 `89 ab`**（服务端是否另有校验待真机验证）。

### 8.2 明文完整布局（51/51 严格满足）

```
45 67 | seq u16 BE | headLen u16 BE | payloadLen u32 BE | PacketHead (headLen B) | payload protobuf (payloadLen B) | 89 AB
```

`headLen`/`payloadLen` 来自 `F0DEC.A1348E229CCFC584` 序列化：`buf[2:4]=rev(field@0x2c)`（seq）、
`buf[4:6]=rev(field@0x2e)`（headLen）、`buf[6:10]=rev(field@0x28)`（payloadLen），
随后依次拷贝 head 与 payload 两块缓冲，最后附 `89 ab`。`10+headLen+payloadLen+2 == len(plain)` 全部成立。

### 8.3 PacketHead（head 块）字段

| 字段 | wire | 观测值 / 含义 |
|---|---|---|
| 2 | varint | 只在部分消息出现：341, 342 …（递增，像子类型/路由号） |
| 3 | varint | 594, 595, 596, 613 …（消息序号，s2c 原样回显） |
| 6 | varint | 1798184810105 … 毫秒时间戳，c2s/s2c 同一请求相同 |

### 8.4 payload 顶层形状（本轮 51 帧里出现的 10 种）

| 方向 | headLen | 示例 payload（顶层字段） |
|---|---|---|
| c2s | 13 | f1=大数ID, f2=6, f3=[9B 子消息], f11=[27B 子消息] |
| s2c | 13 | f2=[52B] |
| c2s | 10 | f2=319297 |
| s2c | 10 | f3=319297, f4=5 |
| c2s | 13 | f6=[85B] |
| c2s | 7（仅 f6=ts） | f1=ts |
| s2c | 7 | f2=ts, f3=ts+381 |
| c2s | 10 | f1=[37B 子消息] |
| s2c | 10 | f1=106530645（UID）, f2=[30B] |
| s2c | 10 | 空 payload（纯回执），如 sn=1062 |

`protopp.parse_plain` 已按新布局返回 `head/payload/head_fields/payload_fields`，7 项测试仍全过，
并对 game2.pcap 的 52 次数据帧全部严格解析成功。

## 9. 第二步 + 第三步 3.1：进程内注入与首条原样重放（真机通过）

### 9.1 wrapper 新增能力

- `kcptap_install` 同时 hook `kcp_client_send_packet` 导出桩（第二个 stub 放在 cave+0x20）：
  入口 `x0` 即 live client，记录为 `g_kcp_client`（本次 `0xb400007e09a00000`）。
- 触发 `/data/local/tmp/pp_send_hex`（hex 字符串）：读入 → 解码二进制 → `g_real_pktcreate(data,len)`
  → `g_real_send_packet(g_kcp_client, pkt)`；日志 `kcptap: send trigger / send file bytes / send packet_create -> / send_packet ret=0`。
- 重新打包安装后（Android 进程地址布局确定，静态 key 数组对象仍在 `0x7000b22a00`），
  新会话 key 已 dump 为 `work/net/xor_key_15906.bin`（与上一进程内容不同，4096B，确认每次登录换 key）。

### 9.2 本会话参数（pid 15906）

| 项 | 值 |
|---|---|
| 帧头 token | `f2 f6 02 00` |
| conv | `0x09935227` |
| key | `xor_key_15906.bin` |
| client 指针 | `0xb400007e09a00000` |

### 9.3 重放实验

从 16:11 抓到的 `game3.pcap` 取一条周期心跳（26 字节明文，`seq=0x0005, headLen=10`）：

```
plain :45670005000a0000000418c201308b9886e2aa3410b2c40889ab
cipher:db73b25abeb8ed54c0cdb553fc1fc7e942422825d6305cc24e2e
```

把 cipher 写入 `pp_send_hex` 触发注入，`kcptap: send_packet ret=0`。
抓包 `game4.pcap` 中：

- 出站 `c2s sn=333` 的载荷与注入 cipher **完全一致**（由游戏 live KCP 自动分配 sn 并发出）。
- 随后收到服务端响应 `s2c sn=685`：
  `45670006000a0000000618c201308b9886e2aa3418b2c408200589ab`
  —— PacketHead `f3=0x01c2`、`f6=时间戳` 与请求一致，payload `f3=139826(echo 请求 f2), f4=5`，
  与正常心跳的请求→响应形状完全相同。**服务器接受了这条注入并回了对应回执。**
- 注入后 `sn=334…338` 等正常帧继续收发，游戏仍在线（66ms，场景内）。

### 9.4 下一步

单字段篡改：在心跳上改 `f6` 时间戳或 payload 的 varint 值（保持 `headLen/payloadLen/89ab` 正确），
重算 XOR 后以同样方式注入，看回执是继续 echo 新值（说明无签名字段校验）还是返回错误码；
然后再进入业务层消息（如 headLen=13 的交互类 payload）。

## 10. 第三步 3.2：单字段篡改（两次都被接受并回显）

基准包 = 9.3 的 26 字节心跳（`seq=0x0005`，head `f3=194(0xc2)`、`f6=1798186306571`，payload `f2=139826`）。
每次只改一个字段、长度不变、重新 XOR 加密后经 `pp_send_hex` 注入。

### 10.1 篡改 A：payload f2 139826 → 139827

```
plain : 4567 0005 000a 00000004 18c201 308b9886e2aa34 10b3c408 89ab
cipher: db73b25abeb8ed54c0cdb553fc1fc7e942422825d6315cc24e2e
```

| 方向 | sn | PacketHead | payload |
|---|---|---|---|
| c2s 注入 | 721 | f3=194, f6=1798186306571 | f2=**139827** |
| s2c 回执 | 1097 | f3=194, f6=1798186306571 | f3=**139827**, f4=5 |

服务器照常回执并回显被改后的值；前后正常心跳 `sn=720/722`、`s2c 1096/1098` 收发正常。

### 10.2 篡改 B：PacketHead f6 1798186306571 → 1798186307571（+1000ms，且比当前时间旧约 229s）

```
plain : 4567 0005 000a 00000004 18c201 30f39f86e2aa34 10b2c408 89ab
cipher: db73b25abeb8ed54c0cdb553fc1fbfee42422825d6305cc24e2e
```

| 方向 | sn | PacketHead | payload |
|---|---|---|---|
| c2s 注入 | 821 | f3=194, f6=**1798186307571** | f2=139826 |
| s2c 回执 | 1207 | f3=194, f6=**1798186307571** | f3=139826, f4=5 |

服务器回执里的时间戳就是我们改后的值，没有时间新鲜度校验，也没有拒收；正常心跳 `sn=820/822` 继续。

### 10.3 结论

- 应用层**无签名 / 无 MAC / 无变长校验**：payload 与 PacketHead 任意改值都会被解析并回显；结构约束只有
  `45 67` 头、`headLen/payloadLen` 自洽、protobuf 合法、`89 ab` 结尾，以及外层 4096B XOR 密钥。
- 请求→回执映射（对这条 26B 心跳）：回执 PacketHead = 请求 PacketHead（f3、f6 原样）；回执 `seq = 请求 seq + 1`；
  回执 payload `f3 = 请求 payload f2`，`f4` 为服务端小整数（观测 4/5）。
- 因此“构造任意业务请求”在协议层已无障碍，剩下的是业务 payload 的语义（各 message 的字段含义/前置状态）。

## 11. 四类幂等查询的落点与实测

### 11.1 查服务器时间（已实测）

- 请求 `seq=0x0a90`，headLen=7/payloadLen=7：head `f6=T_client`，payload `f1=T_client`（毫秒）。
- 回执 `seq=0x0a91`：payload `f2=T_client`（回显）+ `f3=服务器当前毫秒时间`。
- 注入自造请求 `head f6=1234567890123 / payload f1=1234567890123`（2009 年）：
  `s2c sn=1944 seq=0x0a91 payload=[(2, 1234567890123), (3, 1798186808263)]`。无新鲜度校验，f3 即服务器时间。

### 11.2 查场景实体信息（`seq=0x03e2`，两次探针确认服务端真实查找）

请求模板（game5 sn=337）：

```
plain: 4567 03e2 000d 0000000a | head: 10 9901 18 9502 30 f1a188e2aa34 (f2=153,f3=277,f6=1798186340593)
                              | payload: 08 b98080c0aa87b39920  (f1 = 实体 ID 2320141310347968569)
```

**探针 1（有效实体）**：把 payload f1 改为当前 `0x2857` 周期同步里在用的实体 ID `2320141310347968573` 重新加密注入
（`entq_plain.txt` / `entq_hex.txt`，c2s sn=2182，game10.pcap）→ 服务端回：

```
s2c sn=2649..2651, seq=0x2307 ×3, payload = 0a09{0802 1001 18d58ee632} 120f{08bd80...20 10d58ee632} 1a04d58ee632 20d58ee632
        （f1={f1=2,f2=1,f3=UID}，f2={f1=实体ID,f2=UID}，f3/f4=UID）
s2c sn=2652, seq=0x03e3, payload = 120a{08bd80...20}  （f2={f1=实体ID} 收尾）
```

**探针 2（不存在的实体）**：payload f1 = 相邻未占用 ID `2320141310347968574`（`entq_bad_hex.txt`，c2s sn=2243，game11.pcap）→ 服务端**不再回 0x2307 实体数据**，只回

```
s2c sn=2716, seq=0x03e3, payload = 08 ad 02 120a 08be80...20   → f1=301（业务错误码，未找到类）, f2={f1=实体ID}
```

→ `0x03e2` 是服务端真正按 ID 查找的实体查询；有效 ID 返回实体数据并回显，无效 ID 返回 retcode 301。
这是第一条“改查询参数 → 服务端返回真实业务数据/错误码”的幂等可观测样板。

### 11.3 查玩家信息候选 `seq=0x0965`

payload `f1={f1=106530645(UID), f2={一串 2 的幂 varint 标志}}`；同 head 回推 `s2c 0x0964`
`f1=106530645, f2={f1=0x2000000000000, f2={...}}`，随后 `s2c 0x0966` 空 payload；周期性出现。语义待改字段验证。

### 11.4 查背包

点开背包（game7.pcap，2.49MB）只多出空 payload 的 `c2s seq=0x067b → s2c seq=0x067c`（×2）以及一条新的 TLS 流
`192.168.103.155 → 47.117.132.1:443`（12 包/12KB）；KCP 上没有物品列表。背包大概率走 HTTPS 拉取或客户端缓存 + 推送。

## 12. 0x03e2 返回字段拆解 + query_entity 封装；0x0965 参数篡改验证

### 12.1 0x2307 回包（有效实体）逐层拆解

payload 顶层：

| 字段 | wire | 值 / 结构 | 多次探针是否变化 |
|---|---|---|---|
| 1 | len | `{f1=2, f2=1, f3=106530645}` | 对 …573 / …529 / …533 三个有效实体**完全不变** |
| 2 | len | `{f1=<实体ID>, f2=106530645}` | 只有 f1 随查询对象变 |
| 3 | len4 bytes `d5 8e e6 32` | 按 varint 读 = `[106530645]`（packed repeated 或原始 varint 字节） | 不变 |
| 4 | varint | `106530645`（UID） | 不变 |

另：`0x03e3` 收尾包对有效实体是 `f2={f1=<实体ID>}`（无 f1）；对无效实体是 `f1=301`（retcode）+ `f2={f1=<实体ID>}`。
`0x2307` 会连发 3 次、内容相同。除 f2.f1 外没有随实体变化的字段（无位置/属性），即该回包是“实体身份/归属”记录：
f1 像是账号/归属描述（type=2、state=1、UID），f3/f4 是 UID 的重复编码。

### 12.2 `query_entity(entity_id)` 封装（work/net/ppctl.py）

`ppctl.py entity <id>`：构明文 → XOR 加密 → adb 写 `/data/local/tmp/pp_send_hex` 触发注入 → 抓包 → 解密并解析回包，
返回 JSON：`{ok, entity_id, retcode, responses[...], entity{f1,f2,f3_packed,f4}, injected_sn}`。

实测：

- 有效 `2320141310347968573` → `ok=true, retcode=null`，3×0x2307 + 0x03e3，`entity={f1:{1:2,2:1,3:106530645}, f2:{1:…573,2:106530645}, f3_packed:[106530645], f4:106530645}`；
- 无效 `2320141310347968574` → `ok=false, retcode=301`，仅 1×0x03e3；
- 另两个有效 ID …529 / …533 回包结构相同，仅 f2.f1 替换。

### 12.3 0x0965 玩家信息候选：改 UID / 改标志位

模板（game7 sn=1307）head `18 b1 09 30 bd fe 9f e2 aa 34`（f3=1201, f6=1798186729277），
payload `0a25 08 d58ee632 121e 08 8080808080808001 1213 08 a081808080808001 aa0607 0a05 25 224b3e46`。
结构的可读部分：外层 f1={f1=UID 106530645, f2={f1=2^49, f2={f1=2^49+0xa0, f101=…opaque bytes…}}}。

**测试 1：只改内层 UID 106530645→106530646**（`pinfo_uid_hex.txt`，注入 c2s sn=3172，game12.pcap）
→ 服务端回 `s2c sn=3727 seq=0x0964`，payload UID 仍是 **106530645**（会话真实 UID），随后 `s2c sn=3728 seq=0x0966` 空 ack。
即服务器忽略伪造 UID，用会话身份覆盖；**不能借它查别人**。

**测试 2：只改标志位 f2.f1 的 varint 2^49→2^49+1**（`pinfo_flag_hex.txt`，注入 c2s sn=3258，game13.pcap）
→ 服务端**不再回 0x0964 数据**，只回 `s2c sn=3823 seq=0x0966` 空 ack；之后正常流量不受影响。

结论：`0x0965` 是“本人玩家信息/状态上报”，0x0964 是服务器按会话身份核定后的回执（带真实 UID 与已核验的标志），
不是可任意查他人 UID 的查询接口；但仍是幂等的“查自己玩家信息”通道（有效载荷时返回本人 UID + 标志）。
