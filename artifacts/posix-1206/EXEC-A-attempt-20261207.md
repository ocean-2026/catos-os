# exec 原位加载 · RCA 方向 A 试验记录（2026-12-07 01:35–01:45）

## 改动内容（已回退，源码不留）
1. `task_t` 新增 `frame_pa`：exec 的入口 ISR 帧放在**专用保存页**（frame_alloc），
   不再写入正在被 syscall C 链占用的 kstack 顶部区域（RCA C1 正面处理）。
2. `ce_load_into(..., int in_place)`：in_place 时不清 kstack、帧基址改用 frame_pa+16。
3. `task_exec_into_current` 改为 **影子装载 + 提交/回滚**：
   - 先 `task_t shadow = *cur`，在 shadow 上建新空间、装新镜像；
   - 装载失败：销毁 shadow 空间、释放保存页，**当前进程零改动继续跑旧镜像**；
   - 装载成功：`task_cleanup(old)` → `*t = shadow`，保留 parent/pgid/uid/gid/caps；
   - 新镜像页全部新分配，旧镜像页在提交前从不被写，故无需页级 COW 即满足
     “失败可回滚”。
4. `task_cleanup` 释放 `frame_pa`（避免每任务最多泄漏一页）。

## 实测判据与结果
- 构建：`build.sh iso` rc=0；verify_iso_payload RESULT=MATCH。
- 探针：`tests/posix_probe.py`（QEMU 窗口 posix，5 分钟片）：
  `FAIL missing marker: T0-exit0 PASS`、`T1-exit7 PASS`、`SUMMARY 3/3`；
  即 T0/T1 FAIL，与 RCA 4.3 的失败形态一致（进入新镜像即挂），未改善。
- **判定：REGRESS，源码已整体回退**（`git checkout -- task.c task.h`），
  随后重建 ISO 并复核载荷 sha 回到 `3b5b27be...`（14/14 门禁所验载荷）。

## 结论（不粉饰）
- 单纯把入口帧挪出活动栈区 + 影子装载，**不足以**解决 exec 进入新镜像的
  失败；故障点仍在“新镜像首次 ring3 执行”路径，而不是帧内存被覆盖或
  装载失败不可回滚这两点（这两点本轮已被消除，但探针仍红）。
- 下一步应抓取失败时的 #PF 现场（eip/cr2/段寄存器、新空间 PT 内容、vsyscall
  页映射）再定位；在没有该现场前不再重复改帧/栈布局。
