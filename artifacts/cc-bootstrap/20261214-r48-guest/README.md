# R48 最终树客态三件取证（2026-12-14，`p58/1212`）

## 验的是哪棵树
- 树：**136 KiB（OB_MAX 139,264）+ N1 折叠 + combo 压缩 966 + 回收刀 −3,100 + stdalign**。
- HEAD：`dfc28e72`(stdalign) → `1abbd896`(回收 −3,100) → `e662cea5`(combo966) → `4ae1bd92`(池 revert)。
- 宿主实测：code **134,445** / data **89,694** / image **227,483**；code slack **4,819**（139,264−134,445）。

## 客态两阶段（fresh ISO，单隙 12 min，02:42 取窗 / 02:45 RELEASED rc=0）
- stage 1：`/bin/cc.ce /SRC/CC.C /BIN/CC2.CE` → code 134,445 / data 89,694 / image 224,163，**exit(0)**。
- stage 2：`/BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE` → code 134,445 / data 89,694 / image 224,163，**exit(0)**。
- 读回：CC2.CE / CC3.CE 各 **224,163 B**，md5 `149fce1530a016499cadd073cad89932`。

## 客态三件（全绿）
| 项 | 值 | 判定 |
|---|---|---|
| judge rc（fp_judge） | **rc=0 PASS**：size=224,163，entry=0，bss=0，api_off=224,139，image_size=224,143 | ✅ |
| 客态 CC2==CC3 sha256 | `93454353548937652cc7ef75c1ed56a79314381c37f814d2364e1bcde424aab3`（两向相等） | ✅ |
| payload MATCH | ISO_BLOB_SHA256 `9e11c72073b981699f0b911d4c226ba3ec59386180a5e308c3238ea0b0a57b81`，offset 10,725,376 / size 1,924,204，**RESULT=MATCH** | ✅ |

## 配套 ISO 三件（最终树，compose 前已 `stat` 记旧时间戳防旧 blob）
| 项 | 值 |
|---|---|
| catos.iso sha256 | `063aab625525ae2db5f243f5de62eec11d4fcf3bb7035016344ab1e3d8f85c35` |
| catos.iso mtime / size | 2026-12-14 02:42:08 (+0800) / 12,691,456 B |
| ISO 内 `/bin/cc.ce` md5 | `f017809b8f91963fed78e3f176f1a113` |
| cc.ce size / iso 偏移 | 67,400 B / 12,129,088；kernel.bin 偏移 1,403,712 |

## 证据文件
- `cc2.ce` / `cc3.ce`：客态读回两阶段产物（224,163 B）。
- `bootstrap-screen.txt`：两阶段屏面文本。
- `serial.txt`：串口日志。
- judge 输出：A/B sha256 一致，字节级一致。

## 宿主门禁（落地刀时已过，四门全绿）
- 固定点 PASS；差分 72 yes / 0 NO；套件 **286 PASS / 14 FAIL**；布局 strict rc=0。

## 口径与余量
- **B5 不 PASS**；未收：typedef 数组 149、float、stdnoreturn、252/253。
- 镜像 slack 34,661（262,144−227,483）；heap slack 555,712；DATA_MAX 131,072。
- 06:00 前全本地，禁 push/sync；待补推提交 `1abbd896`/`dfc28e72` 及此前一串。
