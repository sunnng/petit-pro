# PC 端 PetitPlanet-Iris 功能实现梳理（手机端移植参考）

> 参照源码：`reference/pc/`（上游 `thunderpub/PetitPlanet-Iris` `main`，4 commits；本地快照含调试日志等少量差异）。
> 目标读者：维护 `src/native/wrapper.c` + `src/java/naiwa/**` 的安卓端开发者。
> 本文只做**实现梳理与移植建议**，不复制 PC 端 Windows 专用代码（DXGI/MinHook/SendInput/WndProc）。

## 文档索引

| 文档 | 内容 |
| --- | --- |
| [00-FEATURE-INVENTORY.md](00-FEATURE-INVENTORY.md) | **全量功能清单（决策版）**：按编号列出每个可独立选择的功能点、平台依赖、安卓现状、前置与工作量 |
| [01-ARCHITECTURE.md](01-ARCHITECTURE.md) | 注入与运行链、渲染/输入、线程模型、主线程命令队列、IL2CPP 绑定方式、固定 RVA 校验、菜单与配置项、PC↔安卓架构映射 |
| [02-GENERAL-ESP.md](02-GENERAL-ESP.md) | 通用页（脱困、FPS 解锁、时间倍率、坐标传送、菜单热键、无视负荷上限）；实体透视 ESP；卡牌 ESP |
| [03-AUTOMATION.md](03-AUTOMATION.md) | 自动化页：范围自动化 / 近距离互动、9 类采集目标的路由与判定、自动切工具、自动进食、自动丢备用背包、自动烹饪、钓鱼辅助/秒钓（含持久化键但无 UI 的部分）、对话辅助 |
| [04-MISC-APPEARANCE.md](04-MISC-APPEARANCE.md) | 杂项页：建造镜头无限拉远、零重力/飞行；外观页：本地装扮、装扮套组、UID 显示 |
| [05-MOBILE-PORT-GUIDE.md](05-MOBILE-PORT-GUIDE.md) | 功能对照矩阵（PC 能力 vs 安卓现状）、可移植性分级、推荐落地顺序、安卓端已知限制与踩坑提醒 |

## 一句话结论

- PC 端是 **Windows 进程内 DLL**：`GMStart.exe` 注入 → Hook DXGI + WndProc 做 ImGui 面板/ESP 绘制与热键 → 在 Unity 主线程用 `WH_GETMESSAGE` 派发 `RuntimeTick()` → 通过 `il2cpp` 元数据 API 动态找类/方法/字段 + **离线固定 RVA/SHA-256 表**定位原生方法 → 大量模块用 MinHook 挂托管回调/节点方法（秒钓、自动丢物回包、自动烹饪回包、重力、建造镜头、UID、卡牌 ESP）。
- 功能分 5 个菜单页：**通用 / 透视 / 自动化 / 杂项 / 外观**。上游 README 写的「钓鱼」页在当前源码的菜单里**不存在**；钓鱼辅助与秒钓只保留代码和 INI 配置键 `fishing_enabled / instant_catch / bite_delay`（启动时读取），自动化页仅提示"钓鱼辅助开启时自动化暂停"。
- 安卓端目前已落地的能力：ESP（7 类标签）、飞行悬停、时间倍率、坐标传送、自动拾取（掉落/采集物）、自动钓鱼/捕虫/赶海（靠近直达）、自动丢备用背包（原生里有实现但未在功能列表暴露）。PC 里还有大量**纯托管调用即可移植**的能力没上手机：自动切工具/自动进食、范围自动化（花/作物/露水/树/矿石/水）、卡牌 ESP、装扮、固定传送点/返回、自动烹饪、脱困、负荷上限、UID 等。
- 安卓端与 PC 最大的结构差异：**没有 MinHook（Android 16 XOM 导致 `mprotect RWX` 失败）**、**没有 SendInput**、**没有 DXGI/ImGui**（用系统悬浮窗 + Java Canvas）。因此所有依赖"挂钩游戏方法/伪造按键"的 PC 方案都要改写为：轮询托管状态 + 调游戏自己的托管/网络方法 + 悬浮窗 UI（详见 05）。
