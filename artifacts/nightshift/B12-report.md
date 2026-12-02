# B12 运行时语言切换同步 — 实施报告

日期：2026-12-02　分支：main　基线 HEAD：`1c5ce03`
方案：`artifacts/nightshift/B12-方案.md`

## 1. 落地范围（M1 + M2）

### 命令挂接（shell.c `cmd_lang`）
- `lang_set()` 返回 0（已持久化）与 -2（只读盘 session-only，内存态已切）之后均调
  `gui_lang_sync()`；树未建时内部 no-op。会话内可见，不只改磁盘状态。

### 同步骨架（chrome.c / compose.c / gui_int.h / gui.h）
- `gui_lang_sync()`：无树 no-op → `txt_cache_reset()` → 各组件钩子 → `tb_rebuild()`
  → `gui_repaint_all()`（整树 `mark_all_paint` 包装）→ `gui_force_next_frame()`，
  绕过双提交门控强制下一帧提交。
- `txt_cache_reset()`：`textlayout.c` 8 项度量环形缓存整表失效（指针键，en/zh
  宽度不同，不清表会驻留到环形淘汰）。
- `gui_repaint_all()`：compose.c 内 `mark_all_paint` 对外包装。

### 组件常驻文案刷新（命令路径，paint 回调不分配）
| 组件 | 钩子 | 刷新内容 |
|---|---|---|
| 终端 term.c | `term_lang_sync()` | 标题缓冲（实例号保留）+ 状态行 `t_update_status`；行环/cwd/滚动保留 |
| 文件管理器 filemgr.c | `fm_lang_sync()` | 标题缓冲 + `fm_refresh()` 重算状态行；条目名（业务数据）不译 |
| 浏览器 browser.c | `br_lang_sync()` | 标题缓冲 + 标题块 + Back/Fwd/Refresh/Stop 按钮 + `br_compose_status`；URL/正文/历史保留 |
| 记事本 notepad.c | `np_lang_sync()` | 标题缓冲 + `np_update_status`；编辑缓冲/行列/滚动保留 |
| 设置 settings.c | `st_lang_sync()` | 标题 + 分类 + `st_refresh_options()` 选项名 |
| SAK sak.c | `sak_lang_sync()` | 打开中才重写标题 + 四动作行；行索引/动作码不动 |
| 开始菜单 chrome.c | `menu_lang_sync()` | 7 动作行（动作码映射回 en/zh 对）+ 示例行；Raise 行随注册表标题 |
| 任务栏 chrome.c | `tb_rebuild()` | 注册表标题缓冲重写后重建按钮投影 |

## 2. 验收证据

探针：`tests/b12_lang_sync_probe.py`（`gui b12` kernel 自检 + 主机侧双向断言）
转储归档：`artifacts/b12-lang-sync/`（`b12-zh-text.txt` / `b12-en-text.txt` / 串行日志）

本次自检结果（M2 构建）：**5/5 PASS**
- `zh=1` / `en=1`：两方向重绘帧差分均 ≤1（`stat_frames()`）
- `double_commit=0`：无双提交早退
- `result=1`：自检 verdict
- 双向残留断言：zh 帧见「终端 1 / 文件 1 / 设置 / 外观 / 应用自定义 / 舒缓轻柔 / 就绪」，
  无 Terminal/Files/Settings 旧词；en 帧反向对齐。

zh 转储实测标签（业务条目已过滤）：
```
终端 1  文件 1  设置  外观  应用自定义  舒缓轻柔  就绪
```

## 3. 门禁状态

- M1 骨架 ISO（载荷 sha `c82c8291…c36784c`）：`ce / e3 / vprobe / pixel / drag / dedup`
  六门 GREEN；kinds / 六个 stack 组 / link 因 VM ~10 分钟周期重启在首轮中断，未跑完。
- M2 构建：探针 5/5；载荷已手算核对：`verify_iso_payload` RESULT=MATCH，
  ISO 内嵌载荷 sha == kernel.bin sha == `d41b1fd01595ff8fc54cc09381ae1a7440902167deb24e7bb0f27a2f4fbcbbe2`
  （SIZE=1689044，OFFSET=10725376）。**全量 14 门回归尚未在 M2 载荷上复跑**，
  不得据此标绿。需补跑：`gate_all.sh --subset kinds …` 分片 + `--finalize`。

## 4. 边界与已知缺口（不得假装已覆盖）

1. **CE 窗口不跟随切换**：CE 文案来自 PE 内嵌字面量，不经内核文案层；当前 ABI 无
   UI 语言查询槽、无切换通知回调。已运行的 CE 窗口本批不重译（方案 §4，后续 ABI 缺口）。
2. **FM 工具栏 Refresh 按钮**：zh 转储仍见英文 `Refresh`（按钮块 id 未挂刷新钩子），
   下批补挂。
3. **桌面演示件**：`CatOS Sample` / `demo content area` / `Empty` 为演示家具块，
   本次未接刷新钩子；真实桌面条目名走注册表/业务数据口径。
4. 浏览器错误页块为一次性构建，切换语言不重建（下次导航/出错时按当前语言生成）。

## 5. 硬约束遵守

- 未碰 ABI 槽、未改门禁清单、未改版本号；未 push；未同步 `D:\CatOs`。
- 文案重写只在命令路径；paint 回调只读常驻缓冲，不分配、不重解析；8 KiB 栈限内
  （同步钩子无深层递归，菜单/SAK 为固定小循环）。

## 6. 待办回填建议

- 补跑 M2 载荷全量门禁并核对 14 份日志首行 sha == ISO 内嵌载荷 sha（手算，不只转述脚本）。
- 补 FM Refresh 按钮、桌面演示件文案钩子。
- CE 语言槽位（ABI 缺口）另立议题。
