# scratch-archive（2026-12-13 R30 归档）

## 分类口径

- **可重建构建产物**（`.CE`/`.ce` 镜像、`host/` 构建副本、cc_host 二进制、中间日志缓存）：不入库，`.gitignore` 覆盖，工作树已删；由 `tools/verify_bootstrap.sh --host` 一条命令重生。
- **证据文本**（固定点判定文本、stage 日志、串口/屏行、determinism 日志）：移本目录留存，纯文本无大二进制。

## 内容

| 子目录 | 来源 | 性质 |
|---|---|---|
| `fp-b2m/` `fp-b3m/` `fp-d62m/` | 根级 `.fp-b2m/` `.fp-b3m/` `.fp-d62m/` 旧 R16 扫描 scratch | 固定点判定文本 + stage 日志（旧 code 版本，已被现行 `artifacts/...-fp` 固定点取代；留档备查） |
| `run24/` | `artifacts/cc-bootstrap/20261213-guest-fixture/run24/` | det1/det2 determinism 串口与日志（run24b 结论不继承，本目录仅旧 run24 留档） |

## 去留结论

- `.fp-b2m/`（1.2M）、`.fp-b3m/`（1.2M）、`.fp-d62m/`（1.2M）：二进制/host 副本已删，文本证据归档；根级 `.fp-*m/` 已入 `.gitignore`。
- `run24/`（44K 纯文本）：整体归档；原 `guest-fixture/run24/` 已删。
- 未触碰 `run/`、`run24b/`（其 `.ce` 二进制由既有 `.gitignore` 规则忽略，结论不继承）。
