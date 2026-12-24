# L3 自宿主证据（2026-12-24）

M4-4 自宿主闭环产物与哈希。所有产物由 `tests/l3_selfhost_test.py` 可重复生成；
本目录留存一份快照供核对。

## 闭环（宿主 `tests/ce_sim.py` 模拟机，同一 CE01 ABI / 同一套 API 槽位）

1. 宿主 cc（`kernel_v25/extapp/cc.c` + `tests/host_shim.c`，gcc 编为 cc_host）
   编译 `tools/l3/cc/as.c` → `as.cc-built.ce`；编译 `tools/l3/cc/packce.c` →
   `packce.cc-built.ce`。
2. gcc 链：`tools/l3/as386.c` 汇编 `samples/l3hello.s` → `image.gcc.bin`；
   `tools/l3/packce.c` 打包 → `final.gcc-chain.ce`。
3. cc 链：`as.cc-built.ce` 在模拟机汇编同一 `.s` → `image.cc-built.bin`；
   `packce.cc-built.ce` 打包 → `final.cc-chain.ce`。
4. `final.cc-chain.ce` 在模拟机运行，rc=0，输出三行 banner（见 `guest-run.log`）。

## 字节一致性（SHA-256）

| 产物 | 字节 | SHA-256 |
|---|---|---|
| `image.gcc.bin` / `image.cc-built.bin` | 156 | `9f9d91afbbdaaee88d95606b39534230e42ccf46f65f191a8b228e59c53ef068` |
| `final.gcc-chain.ce` / `final.cc-chain.ce` | 176 | `00372603cd007c887b95d620bba8e491ce15a4e72c473e33d6c657acd96dd37a` |

## 自举工具镜像（cc 编译产物）

| 文件 | 字节 | 说明 |
|---|---|---|
| `as.cc-built.ce` | 47 217 | cc 编译的子集汇编器（镜像 47 217 B） |
| `packce.cc-built.ce` | 3 508 | cc 编译的子集打包器 |

## 复现命令

```
python3 tests/l3_selfhost_test.py
```

预期：`== L3 self-host test: 18 PASS, 0 FAIL ==`。

## 遗留

- 链接器 `ldce` 本轮未做 cc 自宿主移植（宿主 gcc 工具）；见缺口清单文档。
- 真实 QEMU 客态实测未在本轮执行；本轮为模拟机 ABI 级验证。
