# 交付索引（CatOS GUI 稳定性重构 v2.82 · 最终）

## 成品

| 项 | 值 |
|---|---|
| 镜像 | `artifacts/delivery/catos-v2.82.iso`（12,382,208B） |
| ISO sha256 | `818ff02a576f8a81ee5934028663d6b3…`（全 64 位见下） |
| 内嵌载荷 sha256 | `22a61bbd39e77652cbad8aa13b70a4ce0b48dd3e6ecc1f5cc873aacfe8ca87af` |
| 载荷布局 | `ISO_BLOB_OFFSET=10725376`、`SIZE=1655012`、`verify_iso_payload` → `RESULT=MATCH` |
| 源码基线 | `df8591e`（images 根高 +60，功能审 BLOCK-1 收口） |
| 版本常量 | `CATOS_VERSION "2.82"` 未改（`uname -a` = `CatOS i386 v2.82`） |
| 源码包 | `catos-gui-refactor-v2.82-bundle.zip`（1708 项 / 13.4MB，**不含 ISO**、不含 `artifacts/gate/*` 原始 `.log`） |

整镜像 sha256（完整）：

```
818ff02a576f8a81ee5934028663d6b3880cf1f80617eaf052f206046e222a63
```
以 `sha256sum artifacts/delivery/catos-v2.82.iso` 现算为准（与 `kernel_v25/catos-v2.82.iso` 逐字节一致）。

## 门禁（同一载荷 `22a61bbd`）

- `artifacts/gate/20261130-2232`：**带构建**，`logs verified = 14/14`、`RESULT = GREEN`
- 跑法：VM 间歇整机重启 → `--subset` 分片（单片 ≤4 门）、跨片复用同一 `--out`、末次 `--finalize` 三方一致（14 个名字齐全 + 每份首行 sha == 镜像载荷 + `verify_iso_payload` 的 `ISO_BLOB_SHA256`）
- 分片口径写死在 `docs/gui-contracts/P5-门禁预算-预支记录.md` §4.8；`PARTIAL` / `ABORTED` 永不构成通过结论

## 双审闭环

| 轮 | 范围 | 结论 | 产物 |
|---|---|---|---|
| 功能审（全量） | 六刀 P0–P5 | 0 阻塞（N1–N6 非阻塞 + S1–S5 建议） | `artifacts/review/functional-review.md` |
| 功能审（增量） | `e213985..e6bedcd` | **BLOCK-1**：images 根高溢出 4px → 已修（`df8591e`） | `functional-review-incremental.md` |
| 功能审（收口） | 仅 `df8591e` | **PASS**（BLOCK-1 消除，同构窗口无第二处漏补，仅 settings 历史 8px 偏差记 N5） | `functional-review-final.md` |
| 审美 R1 | 全套 UI | REVISE（4 条 P1）→ 已整改 `b06e262` | `aesthetic-review-1.md` |
| 审美 R2 | 全套 UI | REVISE（4 条 P1）→ 已整改 `cd858f8` | `aesthetic-review-2.md` |
| 审美 R3 | 全套 UI | REVISE（唯一阻塞 P1-1 浏览器无标题条/关闭钮）→ 已整改 | `aesthetic-review-3.md` |
| 审美 R4 | 只判 P1-1 闭合 + Start 品牌字形 | **PASS** | `aesthetic-review-4.md` |

R4 逐条：`browser.c:938-955` 标题条（`ROLE_BAR`、标签 `Browser`、`SPACE_BETWEEN`）帧上 accent 贯通 y56–75；`browser.c:948-953` 20×16 `b_button「x」` 钮盒 x660–679，回调 `br_click_close` → `br_close_inst`，Esc 降为次路径；`ICON_GLYPH[8]` 与 `start-closeup.png` 6× 逐格 `diff=0`，仅记 P2 观察 O-B1（内部 2 格单侧缺口，1:1 不可辨）。

## 运行帧

`artifacts/final-shots-r4/`：12 帧（03/06/10/11/12/13/14/15/16/17/18/19）+ `start-closeup.png`（6×）+ `INDEX.md`。

- 前 11 帧取自品牌批镜像 `e6bedcd`（21:07–22:22，含 22:12 重启后补拍的 17/18/19）
- `13-images.png` 于 22:52 在 `df8591e` 载荷上单场景重拍，用于证明 BLOCK-1 已消
- 早期帧目录 `final-shots/`、`final-shots-r2/`、`final-shots-r3/` 全部作废

## 证据目录命名纪律

- 无 `SUMMARY.txt` 或 `RESULT` 非 GREEN 的目录一律 `-aborted`，不得冒充一次通过：`144301-aborted`、`145108-aborted`、`153053-aborted`、`172209-aborted`、`172454-aborted`、`173723-aborted`、`174703-aborted`、`1845-aborted`、`1918-aborted`、`2010-aborted`
- 有效证据：`161858`（早期全绿，payload `bb3adf22`）、`1758` / `1848` / `1923` / `2042` / `2232`（本轮分片）

---

# v2.83 指针钳位 P0 修复（2026-12-04，bug 专项）

## 成品

| 项 | 值 |
|---|---|
| 镜像 | `/home/user/work/catos-os/catos-v2.83.iso`（12,517,376 B） |
| ISO sha256 | `f7a322462d03c231a9c5cf3fb5cf446f8e6eebcf9b7bb5b4d23be90f651fd23c` |
| 门禁载荷（kernel.bin）sha256 | `5dfa8413a74e85e9cd0f58a61bf3b6ec15dc9d3da3a260a6074131dd25b9853b` |
| kernel.pe sha256 | `b9b0c5849b51cb29e88f52c53ab6adcba5381a872aa1a132075169ce2afe0e7f` |
| 版本常量 | `CATOS_VERSION "2.83"` 未改；ABI（`mouse.h`）零改动 |
| 修复提交 | `d8291fc` `fix(mouse): 指针钳位上限随运行期表面分辨率同步` |
| 文档提交 | `e186946` `docs(mouse): 登记 v2.83 指针钳位缺陷 T-2026-12-04-04` |

> 非确定性说明（T-2026-12-04-02）：内核构建存在非确定性，ISO 内嵌 blob 与门禁
> 载荷 sha 天然可能不同源；本次实测 ISO 内嵌 blob == 门禁 kernel.bin
> `5dfa8413…b9853b`，未为此改源码。

## 门禁

- 目录：`artifacts/gate/20261204-200514/`
- 结论：**14/14 GREEN**，`RESULT = GREEN`；`check_link_layout.py --strict` RC=0（仅既有 arena-window warn，无 fatal）。
- 门禁跑在修复工作树上，对应源码提交 `d8291fc`（见该目录 `SUMMARY.txt` 收口补记）。

## 审计

- 报告：`artifacts/v283/mouse-clamp/audit-20261204-203740.md`
- 结论：**可交付**，无阻塞级缺陷；独立 QEMU 复验交付 ISO 可引导，指针极限落点 (1023,767)，1024→800 切换后 (639,399) 在界内，探针 RC=0。

## 已知遗留（不阻断本次推送/同步）

| 编号 | 级别 | 说明 |
|---|---|---|
| L1 | 低 | `mouse_clamp()`（任务态）与 IRQ12 顶半段 `assemble_packet()` 存在良性竞态：双上限非原子更新 + 落点读-改-写，至多单包沿单轴错配钳位 / 丢一拍位移；无坐标数组索引、无内存安全问题，下一包即收敛，后端精灵逐像素裁剪兜底。建议后续在模式切换期间屏蔽 IRQ12 或先回拉位置再更新上限。 |
| M1 | 中 | prefix 修复前对照未留存 ISO / kernel.bin / kernel.pe 的 sha，前后两次构建无法凭留存产物 sha 对照；仅留行为日志与截图旁证。 |
| L3 | 低 | 800×600 after 构建未留存内核产物 sha（仅临时 /tmp 整镜像 sha 旁证）；该场景期望 (799,599) 与旧常量同值，只能守卫「无越界」，不能反向探测上限被意外放宽。 |

## 证据

- 证据包：`artifacts/v283/mouse-clamp/`（前后截图、探针日志、串口、门禁摘要、本审计报告）
- 探针：`tests/mouse_clamp_v283_probe.py`（固定端口 4723，登记于 `docs/developer/93-设计规格/test-build/regression-ports.md`）
