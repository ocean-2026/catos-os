# handoff — v2.96.0（agent-use-computer bridge M1）

## 已交付
- 版本 2.96.0；ISO `kernel_v25/catos.iso` 13,996,032 B sha256 `8f059ec4e7a4c944ffacdd227e8220013bd46ebafa45c5b8fa7bad9c7a3dfc1d`。
- 协议：`docs/developer/93-设计规格/gui/agent-bridge-protocol-v2.96.md`。
- 证据：`artifacts/review/v296-agent/`（report.md 46/46 PASS、serial.log、cap-*.png、window-list-*.json、audit.json、qemu-screendump-final.png）。
- 回归：`artifacts/review/v295-taskmgr/` PASS 7/7；`artifacts/review/v296-integ/reg-v295-gui.log`。
- 详细报告：`artifacts/review/v296-integ/REPORT.md`。

## 外部如何接入
```bash
qemu-system-i386 -m 256 -cdrom catos-v2.96.0.iso -vga vmware \
  -chardev socket,id=ser0,path=/tmp/catos.sock,server=on,wait=off -serial chardev:ser0
# 启动后先落到文本 shell，再进入常驻桌面（例如输入 `gui shot-settings 1 0 classic`）
# 宿主连 /tmp/catos.sock，写一行 JSON：
#   {"id":1,"method":"screen.capture","params":{"x":0,"y":0,"w":320,"h":200}}
# 读回以 "@@RPC " 开头的行：json.loads(line[6:])
```
探针实现参考 `tests/v296_agent_bridge_probe.py` 的 `Ser` 类（协议 §1）。

## 代码结构与扩展点
- 请求解析：`agentd.c:ag_val/ag_int/ag_str`（扁平对象；params 内字段为扁平常量）。
- 新方法：在 `ag_dispatch()` 白名单加分支，`ag_reply_head(id)` → 写完整 result 对象 → `ag_end()`；审计 `ag_audit_add()`。
- 新鼠标动作：`ag_do_mouse()` 加 `ag_seq(act, ...)` 分支；新键名：`ag_key_by_name()`。
- 屏幕格式：`ag_do_capture()` 可加 `rgb`/`subsample` 等（注意 115200 串口带宽）。
- M1 未做：多客户端并发、响应分片、非 ASCII 键入、PNG 直出、`double` 双击语义断言（仅入环）、UTF-8 title 客户端按 UTF-8 解码。

## 并行线（v2.96 集成用，各自分支，未并入本 commit）
- HTTP+HTTPS 收口：子代理 `s_000dJhQHs0j`，`/home/user/wt/httpfix`（`fix/http-closure`）+ `/home/user/wt/links-port`（`abb20adb`）。
- Clang（Northstar 目标）：`s_000dJhQHsqn`，`/home/user/wt/clang`（`exp/clang-eval`）。
- cc 通用化（Northstar 目标）：`s_000dJhQH6i6`，`/home/user/wt/cc-chrome`（`exp/cc-chrome`）。
- Northstar 调研/移植清单 + CatOS 平台缺口登记：`s_000dJhQjZNJ`，`/home/user/wt/northstar`（`research/northstar`）。
- Rust 工具链（正面支持 Rust）：`s_000dJhQYrZG`，`/home/user/wt/rust`（`exp/rust-target`）。
各线产出以各自 handoff 为准；v2.96 main 本轮只含 agent bridge 改动（与 v2.95 基线兼容）。