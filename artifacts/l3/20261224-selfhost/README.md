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

## 真实 QEMU 客态实测（2026-12-24，catos.iso 12 918 784 B）

`tests/l3_selfhost_guest_probe.py` 启动真实 CatOS ISO，`format` 播种内置 blob，
在客态 shell 内跑完整 cc 自宿主链：

```
run /bin/l3as.ce    /bin/L3HELLO.S /bin/L3PROBE.BIN
run /bin/l3packce.ce /bin/L3PROBE.BIN /bin/L3PROBE.CE 0 152
run /bin/L3PROBE.CE
```

串口证据（`guest/guest_serial.txt`）：

- `[CE] exited pid=1 code=0 name=l3as`
- `[CE] exited pid=1 code=0 name=l3packce`
- `[CE] exited pid=1 code=0 name=L3PROBE`

产物 CE 输出三行 banner（`guest/guest_screen.txt`，`.ppm` 帧已 gitignore）：

```
L3 bootstrap prototype OK
as386 + packce produced this CE01 flat image
loaded by CatOS task_spawn_ce
```

客态链无 `#PF` / `#GP` / `panic` / `Oops`（日志中 `fault` 仅为 MOUSE 配置行误匹配）。

## 复现命令

宿主模拟机闭环：

```
python3 tests/l3_selfhost_test.py
```

预期：`== L3 self-host test: 18 PASS, 0 FAIL ==`。

真实 QEMU 客态（先取租约，结束立即释放）：

```
sh tools/qemu_lease.sh acquire l3-selfhost 15
python3 tests/l3_selfhost_guest_probe.py kernel_v25/catos.iso --serial artifacts/l3/20261224-selfhost/guest/guest_serial.txt
sh tools/qemu_lease.sh release l3-selfhost
```

## 遗留

- 链接器 `ldce` 本轮未做 cc 自宿主移植（宿主 gcc 工具）；见缺口清单文档。
- 客态探针仅在 stage 1/2 判“返回 prompt”，未单独断言 as/packce 自身 stdout 数字；
  最终判据为产物 CE 的 banner + exit 0（已满足）。
