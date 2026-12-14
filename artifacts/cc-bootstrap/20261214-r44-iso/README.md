# R44 ISO 重建同源证明（2026-12-14 00:55–00:56，`p58/1212`）

## 背景
R43 pool 客态三件所用 ISO / kernel.bin 仍是 **2026-12-13 23:38:54 的旧物**（kernel.bin sha256 `2d817b61…`），早于 pool/combo 代码落地。本笔重建并给出同源证明。

## 同源双构建
连续两次 `sh build.sh iso`（build1 00:55:05 起、build2 00:55:59 起，均 rc=0）：

| 产物 | build1 sha256 | build2 sha256 | 一致 |
|---|---|---|---|
| `build/kernel.bin` | `d74c66df26704c423342251acfa6860885a613c6a085ce58018de5660404cef7` | `d74c66df26704c423342251acfa6860885a613c6a085ce58018de5660404cef7` | ✓ |
| `catos.iso` | `605e6f04679cbddd857a0157a39aef6ff859c063f06ffd7bb2cd6c26e2103ada` | `605e6f04679cbddd857a0157a39aef6ff859c063f06ffd7bb2cd6c26e2103ada` | ✓ |

## ISO 三件指纹
- `catos.iso` sha256：`605e6f04679cbddd857a0157a39aef6ff859c063f06ffd7bb2cd6c26e2103ada`
- `catos.iso` mtime：**2026-12-14 00:56:46**（size 12,691,456 B，落在本次运行之后）
- ISO 内 `/bin/cc.ce` md5：**`3f7647a68f15f25d914ce0b2ee700f9b`**（66,856 B；iso 内偏移 12,129,088；与 `extapp/bin/cc.ce` 逐字节一致）

## Payload 核验（新，非旧 `2d817b61…`）
- `python3 tools/verify_iso_payload.py catos.iso kernel.bin` → `RESULT=MATCH`
- ISO_BLOB_SHA256：`d74c66df26704c423342251acfa6860885a613c6a085ce58018de5660404cef7`
- ISO_BLOB_OFFSET=10,725,376，SIZE=1,924,204（旧载荷 1,924,236）
- 旧 `2d817b61…` 已不在；payload 确认为新构建产物。

## 宿主门（fresh，combo 树 code 136,726 / image 226,371）
- 布局 `--strict` rc=0（`_bss_end 0x01a2dbe8`，低于 arena 窗口）。
- 固定点 CC2==CC3，size 226,371，sha256 `22ce043f8f37e9c03c642d10f26e8cced400130765fc72a8386a0863b9739419`，PASS。
- 差分 72 yes / 0 NO；d48/d59/d62/d65 零回归。
- 套件双跑 286/14，FAIL 集合不变：145 146 147 149 171 222 250 251 252 253 254 255 256 258。

## 待排：两隙客态（分开记，pool 不背书 combo）
窗位按纪律优先让给 #PF 线 `1f6436b4`；本线两隙待父代理排窗后补跑，当前 **ENV-NOTRUN**。
- **combo 隙**（code 136,726 / image 226,371，当前 fresh ISO）：driver → judge rc、客态 CC2==CC3 sha256、payload 三件。
- **pool 隙**（135,060 树）：需先取 `6d7a7afb` 的 cc.c 重建 pool 树 ISO 再跑；若不可重建，注明以新树重跑替代并说明差异。R43 旧客态三件所用 ISO 是 23:38 旧物，不作 pool 干净证据。
- 客态三件归属只算各自笔；pool 通过不给 combo 背书。

## 口径
- 这是「池可抬 + combo 预算可行」，**不是 B5 PASS**。
- 未收：typedef 数组 149；float / stdalign / stdnoreturn 三红；252/253 后置。
- 06:00 前只本地 commit，未 push；不碰 main、禁强推。
