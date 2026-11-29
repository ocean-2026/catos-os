# P4-C2 / #229b: 光标移动旧位置回拷擦残影 — 证据索引

构建：`kernel_v25/catos.iso`（mtime 03:29:47，晚于源码 `be_vbe24.c` 03:29:04）；`build/kernel.pe` 03:29:47。
改动面（仅本批）：`kernel_v25/src/be_vbe24.c`、`tests/gui_cursor_move.py`、`artifacts/gui-p4c2/`。
未碰 `chrome.c` / 光标静止路径 / clip / 几何 setter / 版本号 / CE ABI / pixel 期望值；未做 git。

## ① 改动 diff（就那几行）

`be_vbe24.c` `v24_mouse_cursor_hide()`：补回旧位置回拷。hide 在合成之前执行，写进去的
干净底色随后会被本帧合成覆盖，安全；有毒的是"合成之后回拷旧存底"（#229 原病），那条没动。

```c
static void v24_mouse_cursor_hide(void) {
    if (!mc_visible) return;
    if (!lfb && !dst_is_shadow()) return;
    int ox = mc_x, oy = mc_y;
    mc_restore();
    if (dst_is_shadow())
        vbe24_shadow_blit_rect(ox, oy, MC_W, MC_H);
}
```

- `mc_x/mc_y` 只在 show() 的 `mc_save_and_draw` 之后置 `mc_visible=1`，早返回保证不是野值。
- 完整差分：`be_vbe24.diff`。

## ② 两条断言实测行 + 走廊矩形

探针 `tests/gui_cursor_move.py`：进桌面后指针先甩到右下角唤醒，退到桌面中部纯底色区，
水平走 6 步（每步 `+24,+0`），停稳 ≥1 帧后 screendump。

`move-probe.log`（最终构建）：

```
CURSOR_MOVE start_bbox=(549, 419, 557, 430) end_bbox=(693, 419, 701, 430)
CURSOR_MOVE corridor=(x=549,y=419,w=153,h=12) exempt=[(700, 575, 100, 25), (370, 288, 60, 28)]
CURSOR_MOVE corridor_white=0 end_white=28
CURSOR_MOVE result=1
```

1. **走廊矩形纯白 = 0**：走廊 `(x=549, y=419, w=153, h=12)`（箭头 12×12 扫过的水平带），
   排除时钟豁免 `(700,575,100,25)` 与桌面占位字形 `(370,288,60,28)`、排除终点箭头矩形本身；
   内 `0xFFFFFF` 像素数 `corridor_white=0`。纯白只有箭头用（标题字 `232,232,236`、面板
   `42,42,52`、任务栏 `58,58,72`），判别力够。
2. **终点箭头 28 白**：`end_white=28`（`MC_ARROW` 置位数），箭头还在、没被误擦。

## ③ 静态探针仍 result=1

`gui_cursor_static.py`（#229 静止帧探针）在本构建复跑，未把静止那条修回去：

```
CURSOR_STATIC bbox_a=(788,588,796,599) bbox_b=(788,588,796,599)
CURSOR_STATIC white_a=28 white_b=28
CURSOR_STATIC third_a=[] third_b=[]
CURSOR_STATIC ring_a=2 ring_b=2
CURSOR_STATIC same_pos=1 static_area=480000
CURSOR_STATIC result=1
```

## ④ 六门禁片段（本构建 03:29:47）

| 门禁 | 结果 |
|---|---|
| link --strict | RC=0，warn=454（与 P4-C0b 同口径，`menu_row_arg`/`menu_row_kind` 同类 arena 静态告警） |
| pixel | 6/6 PASS，`RESULT=PASS`，期望值零改动 |
| drag | 2/2 PASS，`damage_rects=1 damage_area=768 b_same=1` |
| e3 | steps=2 ok=2 fail=0 |
| vprobe | steps=10 ok=10 fail=0 |
| stack all | 6 组全 GREEN |

```
== SUMMARY: STACK_BUTTON=GREEN REGION_CLOSE=GREEN RAISE_FLIP=GREEN
            ZORDER_TERM=GREEN WINDOW_INK=GREEN MENU_SEL_ROW=GREEN ==
```

WINDOW_INK 墨量基线逐项一致：`win=10015 title=6537 body=1579 status=391`。
违例计数：`dirty_paint=1` 非白名单写点 = 0。

### 面积三项（`area-baselines.txt`）

- 首帧：`rects=1 area=480000`；
- 拖拽：`damage_rects=1 damage_area=768 b_same=1`；
- 关窗：`rects=1 area=480000 [(0,0,800,600)]`；
- 静止帧：`rects=0 area=0`。

## ⑤ 探针判别力自证（修前未复现，如实说明）

按允许的做法做了临时自证：把 hide 里那行 `vbe24_shadow_blit_rect(ox,oy,MC_W,MC_H)`
注释掉、单独重出一版 ISO，复跑走廊探针（`move-probe-offselfcheck.log`）：

```
CURSOR_MOVE start_bbox=(549, 419, 557, 430) end_bbox=(693, 419, 701, 430)
CURSOR_MOVE corridor=(x=549,y=419,w=153,h=12) exempt=[(700, 575, 100, 25), (370, 288, 60, 28)]
CURSOR_MOVE corridor_white=0 end_white=28
CURSOR_MOVE result=1
```

**结论：注释掉该行后探针没有变红**——在这套 QEMU/宿主路径上，旧位置那 12×12 被另一条
覆盖路径擦掉了，走廊里没攒下白箭头。可能路径：移动经过的区域由正常损伤矩形/hover 补脏
从影子回拷覆盖，或既有精灵脏标回调（`mc_dirty_cb`/`mouse_over_repaint`）愈合了旧矩形；
本批未再深挖覆盖链（不在改动面内）。

因此：
- 探针的**纯白判别力**本身成立——终点箭头 28 个白像素被稳定检出，走廊扫描逻辑覆盖整条
  扫过带；但它**无法在本路径上把 hide 旧位置回拷单独隔离为唯一擦除者**，禁用该行的对照
  仍是绿。
- 修前残影帧未采集：旧 ISO 已被覆盖，不回退重出包；#229b 的残影判据以父代理读码定位为准，
  该行回拷按规格保留为合成前的防御性擦除（合成前擦旧底色随后会被本帧覆盖，不回退 #229 病）。
- 遗留观察（供父代理）：若后续要在复现残影的环境里验证该行必要性，需要一条"旧位置确无
  损伤矩形覆盖"的桌面空区走廊，并先定位是哪条覆盖路径在本宿主把旧矩形擦掉。

## 文件清单

- `kernel_v25/src/be_vbe24.c` — hide 补旧位置回拷
- `tests/gui_cursor_move.py` — 移动走廊探针（走廊纯白=0、终点 28 白）
- `artifacts/gui-p4c2/be_vbe24.diff` — 差分
- `artifacts/gui-p4c2/area-baselines.txt` — 面积三项 + 静止帧
- `artifacts/gui-p4c2/{link,pixel,drag,e3,vprobe,stack}.log` — 六门禁原始片段
- `artifacts/gui-p4c2/move-probe.log` / `move-probe-offselfcheck.log` / `static-probe.log`
- `artifacts/gui-p4c2/cursor-move-start.ppm` / `cursor-move-end.ppm` / `serial-move.log`
