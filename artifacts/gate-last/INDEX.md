# 全量门禁一次跑通的结论（2026-11-30 09:44–09:58）

`sh tools/gate_all.sh --no-build`，跑在 `kernel_v25/catos.iso`（09:37 构建）上。

```
booted payload sha256 = 174195402d959867bca8fef28fe5ce3086dbd23340909240523188a798a3701e   (build/kernel.bin)
PE (objcopy 前)       = 40ce0056885ade8c7ae5111f037aec33a031ecc08cb9d7a3815510757e9bce28   (build/kernel.pe)
core sha256           = 6624a7767594870461869378d3af6da5fd5b666022ebc6af9d05b1ec72f6aa25   (catos.iso)
ISO_BLOB_OFFSET=10725376 SIZE=1650828   RESULT=MATCH
logs verified = 12
RESULT = GREEN
```

- 12 份日志：e3 / vprobe / pixel / drag / dedup / stack-stack / stack-region / stack-flip /
  stack-ztwo / stack-window / stack-menu / link，每份首行是上面的 booted payload sha。
- 六组 stack 各自 SUMMARY 为本组 GREEN、其余 SKIP（编排器双断言：rc=0 且本组摘要 GREEN）。
- 原始日志与 sha 台账：`artifacts/gate/20261130-094440/`（日志按 `.gitignore` 不入库，
  `SUMMARY.txt` 与 `sha.txt` 以 `git add -f` 入库）。
