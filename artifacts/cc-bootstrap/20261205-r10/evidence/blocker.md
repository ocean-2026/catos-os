# R10 卡点记录

## 1. 本刀目标缺陷（已修复，宿主验证通过）

**初判假设被证伪**：R9 卡点 `line 1912 expression expected [token: punct /]`
一度被怀疑是“二元除法入口没递归进表达式”。token dump 加 `sp != NULL` 守卫后还原
出错邻接序列为 `( cur ( ) -> kind == TK_ID ) { ] * /`，其中 `/` 实为块注释闭合
`*/` 被当作词法吐出，**不是除法运算符**。

**根因**：`#define` 宏解析把行尾跟随的块注释一并存进替换体 `repl[]`；展开时注释
文本被拼回使用点，在单行内形成 `/* ... /* ... */ ... */` 的错位注释，把后续源码
吞进注释区，下一个合法 `/` 被错当成出错 token。

**触发点（预处理后源，对应原文 line 1914 一带）**：
`/* enum constant as an array size: g_sym[1024          /* locals never recycle
their slots */] */` —— 其中 `1024` 与第二段注释来自 line 811 的
`#define SYM_MAX 1024 /* locals never recycle their slots */`，尾部注释被宏体带入。

**修复**（`extapp/cc.c` define 处理段）：拷贝宏体后、存入 `m->repl` 前，剥离块注释
（`/* */` 跳过）与行注释（`//` 截断），并裁掉尾部空白。解释该修复的注释文字内不写
字面 `/*`，避免提前闭合 C 块注释。

**宿主验证**：探针越过原 line 1912/1914；`cc_host` 把 `cc.c` 解析到完成并产出
`cc_host.out.ce`（image 205,231 B），`probe_rc=0`，VERDICT: parsed to completion。

## 2. 下一卡点（固定点未达成，交下一刀）

- **现象**：stage1 客人 `/bin/cc.ce /SRC/CC.C /BIN/CC2.CE` 已解析到完成、
  `build_image` 成功并打印 `image 205231 bytes`，随后**没有** `OK ->`，也没有
  `cc: write failed on ...` / `cc: short write` 报错；回读 `/BIN/CC2.CE` 缺失。
- **FAT 取证**：stage 盘 BIN 目录只有预置样例（HELLO/CALC/CC.CE 等），**无
  CC2.CE / CC3.CE 新条目**。
- **连带现象**：stage2 键入的 `/BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE` 未被 shell
  接收（屏幕回显仍是上一条 `cc.ce` 命令），说明客人在 stage1 的 image 组装之后、
  产物落盘阶段挂起/故障，未回到提示符。
- **归类**：⑥ **客盘 FAT 新建文件写入 / CE 产物落盘路径**（`save_image` →
  `api->file_write` 新建文件）。**不属于**本刀目标的表达式/除法/词法注释缺口；
  本刀范围内的解析缺口已打通。
- **尚待诊断**：`file_write` 对“目录中尚不存在的新文件”建目录条目/簇链路径是否
  残缺；是否在首块 20 B 头写入即挂起；与既有“覆写预置 .ce”路径的差异。
- **复现命令**：
  `/opt/python3.12/bin/python3 tests/cc_bootstrap_driver.py --iso kernel_v25/catos.iso
  --src kernel_v25/extapp/cc.c --out <out>/stage --port <port> --stage-wait 20`

## 3. 固定点状态

- cc2：**MISSING**（未落盘）；cc3：**MISSING**。
- `cc2 == cc3`：**否**（未达成，非字节不一致，而是第二阶段产物未生成）。
- 屏幕留档：`stage/bootstrap-screen.txt`。
