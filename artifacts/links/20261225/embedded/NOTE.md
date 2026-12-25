# 内置镜像客态复测 —— 待补

目标：在集成了 `gen_builtin.py` 内嵌改动的内核 ISO 上，不依赖测试盘注入，
验证内置 `/bin/links-musl.elf` 可直接 `-dump /TEST.HTML`（或从盘根读）。

## 现状
- 构建已完成（l3 测试合并内核 + 内嵌 links）：`kernel_v25/catos.iso` 13,688,832 B，
  `kernel.bin` 2,921,780 B（+812 KiB），`check_link_layout` OK。
- 客态探针启动时 QEMU 租约被 `l3-selfhost` 占用，`qemu_lease.sh acquire` 阻塞，
  本目录 screen.txt / serial.txt 尚未产生。
- 注意：工作树源码已回退到基线 297d8e1c（l3 测试合并改动未提交）；磁盘上的
  catos.iso 是 l3 + 内嵌构建产物。若 ISO 被清，需重新 apply l3 补丁后重建，跑完再回退。

## 复跑命令（租约释放后）
```
export PATH=/home/user/bin:$PATH
cd /home/user/wt/links-port
sh tools/qemu_lease.sh acquire links-port 15
python3 tests/links_probe.py --iso kernel_v25/catos.iso \
  --out artifacts/links/20261225/embedded \
  --elf kernel_v25/extapp/bin/links-musl.elf \
  --disk-name links-musl.elf --port 4811
sh tools/qemu_lease.sh release links-port
```

## 期望关键行（参照 l3 statfix 证据）
- 屏幕：标题 `Links Probe Heading`、段落、实体 `& < > "`、本地链接、两列表格。
- 串口：`[CE] spawn pid=1 //bin/links-musl.elf` → `[CE] exited pid=1 code=0 name=links-musl`。
