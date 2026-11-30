# P5 证据索引（kind 单表 + CE 记录单一来源）

| 文件 | 内容 |
|---|---|
| `serial-kinds.log` | `gui registry` 探针串口，含 `KINDS:ok n=5 miss=0` |
| `red-proof.txt` | 注掉 `[INST_KIND_IM]` 后红态输出（`missing k=5` / `n=4 miss=1` / `RESULT=FAIL`）与还原后绿态 |
| `../gate/<ts>/kinds.log` | 门禁内 kinds 段：`RESULT=PASS` |
| `../gate/<ts>/ce.log` | 门禁内 CE 单一来源段：8 个 typedef 各 counts=1，`RESULT=PASS` |

判据摘要：
- 表完整性：`miss==0` 且 `n==INST_KIND_MAX-1(5)`，串口 `KINDS:missing` 零命中；
- 无第二处 switch：`grep -n "case INST_KIND_" kernel_v25/src/gui/*.c` 除 `registry.c` 表自身外 0 命中；
- 唯一来源：`ce_rec_gen.h` 定义 8 个共享 typedef，`ce.h`/`ce_abi.h` 只 include 不再自定义。
