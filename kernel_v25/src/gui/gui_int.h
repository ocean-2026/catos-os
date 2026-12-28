#ifndef CATOS_GUI_INT_H
#define CATOS_GUI_INT_H

/*
 * gui_int.h -- GUI 子系统内部跨模块声明（不对外暴露）。
 */
#include "gui/block.h"

/* PF:CALL 探针（规格-B，临时诊断，用完即摘）：间接调用目标区间断言。
 * 区间外只打槽名/块 id/值/返回地址，不 abort、不改原调用；宏自身不产生
 * 新的间接调用。合法内核代码指针 ∈ [0x1000000u, (uint32_t)_bss_end)。 */
extern void ser_write(const char *s);
extern void ser_hex(const char *tag, uint32_t v);
extern char _bss_end[];
#define PF_CHK_CALL(slot, fn, blk_id) do {                              \
    uint32_t _pf_fn = (uint32_t)(uintptr_t)(fn);                        \
    if (_pf_fn && (_pf_fn < 0x1000000u ||                              \
                   _pf_fn >= (uint32_t)_bss_end)) {                    \
        ser_write("PF:CALL slot=" slot " id=");                         \
        ser_hex("", (uint32_t)(blk_id));                                \
        ser_write(" fn=");  ser_hex("", _pf_fn);                       \
        ser_write(" ret=");  ser_hex("", (uint32_t)__builtin_return_address(0)); \
        ser_write("\n");                                                \
    }                                                                   \
} while (0)

/* btable.c */
block    *btable_get(block_id id);
block    *btable_alloc(blk_kind kind);
block    *btable_alloc_at(blk_kind kind, block_id id);
void      btable_free(block *b);
void      btable_reset(void);
uint32_t  btable_live(void);
uint32_t  btable_capacity(void);

/* tree.c */
block    *gui_root_block(void);
void      tree_attach(block *parent, block *child);
void      tree_detach(block *b);
void      tree_free_subtree(block *b);
uint32_t  tree_count_nodes(void);
uint32_t  tree_count_subtree(block *b);
void      tree_reset(void);
void      tree_reset_keep_ce(void);

/* compose.c */
void      gui_presence_sweep(void);
void      gui_theme_set(enum gui_token t);
void      gui_repaint_all(void);   /* B12: 整树标脏重绘（mark_all_paint 对外包装） */
/* v2.92 个性化主题风格（0 原本 / 1 小清新 / 2 上游）：切换令牌 + 落盘 + 重绘。 */
void      gui_skin_apply(int skin, int persist);
/* 设置窗开着时：记录新风格，帧末安全重建设置窗（窗控按钮/圆角随档切换）。 */
void      gui_settings_on_skin_change(int skin);
void      gui_mark_dirty(block_id id);
void      gui_mark_dirty_union(block *b, int x, int y, int w, int h);
int32_t   layer_max_z(uint16_t layer);
void      gui_raise_to_front(block_id id);
/* z 合法来源 (c)：新建实例挂树后调一次，取本层最大 z + 1，只赋这一个块。 */
void      ui_z_front(block *b);
/* 路径二只读导出：探针开关，1 时在 sort_paint 后转储绘制顺序表（不改绘制逻辑）。 */
void      gui_probe_order_dump(int on);
/* 路径三只读导出：本帧合并后提交的 damage 矩形集合（纯读，不改合并/提交）。
 * *n 返回总条数；out 最多填 cap 条；返回总条数。 */
struct gui_dmg_rect { int x, y, w, h; };
int       gui_damage_export(int *n, struct gui_dmg_rect *out, int cap);
/* damage 转储开关（默认关，探针显式打开）：1 时帧提交后打 DMG 串口行。 */
void      gui_probe_dmg_dump(int on);
/* A7.4 帧日志开关（默认关，`gui framelog on` 打开）：每帧输出 FRAME 行。 */
void      gui_frame_log(int on);
/* 多实例级联摆放：第 idx 个实例级联偏移 dx/dy；越右缘夹紧、越下缘回卷左上角。 */
void      ui_cascade_place(block *b, int idx, int w, int h, int gap);
void      stat_set_layout_nodes(uint32_t n);
void      stat_add_layout_nodes(uint32_t n);
void      stat_note_frame(uint64_t cycles, uint32_t damage_rects,
                          uint32_t damage_area);
void      stat_note_double_commit(void);
void      gui_force_next_frame(void);

/* paint.c */
void      paint_begin_frame(void);
void      paint_node(block *b);
void      paint_node_body(block *b);
void      paint_node_clipped(block *b);
void      paint_node_body_clipped(block *b);
void      paint_clip_push_rect(int x, int y, int w, int h);
void      paint_clip_push_window(int x, int y, int w, int h);
void      paint_clip_pop_window(void);
/* A7.4 帧日志：本帧写入像素数 + 合成裁剪口记录（只读统计）。 */
void      paint_px_reset(void);
uint32_t  paint_px_count(void);
void      paint_clip_record_reset(void);
uint32_t  paint_clip_record_count(void);
int       paint_clip_record_get(int i, int *x, int *y, int *w, int *h);
/* v2.83 需求 8 探针：逐角解析结果（-1 = 贴边方角）。 */
int       gui_corner_resolve(block *b, int corner);
void      gui_fill_rect(int x, int y, int w, int h, uint32_t rgb);
void      gui_fill_vgrad(int x, int y, int w, int h, uint32_t top, uint32_t bot);
void      gui_draw_text(int x, int y, const char *txt, uint32_t fg, uint8_t scale);
int       gui_desk_key_enter(void);
void      gui_draw_text_utf8(int x, int y, const char *txt, uint32_t fg, uint8_t scale);
int       gui_text_width_utf8(const char *txt);
void      gui_blit24(const uint8_t *src, int x, int y, int w, int h);
void      gui_blit24_stride(const uint8_t *src, int x, int y, int w, int h,
                            int stride);
/* v2.83 A7.3 最近邻缩放铺满 + 指针逆映射（fit 档位见 block.h FIT_*）。 */
void      gui_blit24_scaled(int dx, int dy, int dw, int dh, const uint8_t *src,
                            int sw, int sh, int mode);
void      gui_fit_inv_map(block *b, int lx, int ly, int *sx, int *sy);
int       cv_dirty_rect(block *b, int *rx, int *ry, int *rw, int *rh);
void      cv_dirty_clear(block *b);

/* input.c 组件键盘钩子 */
void      gui_set_key_hook(int (*fn)(int code, void *ud), void *ud);
void     *gui_key_hook_owner(void);
/* input.c 组件滚轮钩子（自绘组件：终端 / 记事本；返回 1 表示消费该 notch）。 */
void      gui_set_wheel_hook(int (*fn)(int dz, void *ud), void *ud);

/* layout.c */
void      layout_run(void);
void      layout_popover(block *b);
/* R2 生效区唯一出处：paint/input 只读；返回自身内容框与祖先链生效裁剪的交集。 */
void      gui_eff_clip(const block *b, int *x, int *y, int *w, int *h);
/* R1.1 声明几何 setter：事件/组件路径改几何的唯一入口。只写声明属性并标脏，
 * 不直接落绝对 x/y/w/h；绝对几何由下一帧 layout_run 落。
 * gui_set_pos 写 pos_x/pos_y（drag_bounds 约束单次在此应用）；
 * gui_set_geom 写声明尺寸 req_w/req_h。 */
void      gui_set_pos(block *b, int x, int y);
void      gui_set_geom(block *b, int w, int h);

/* ---- cap2 跨模块接线（签名冻结；实现分散在各自 .c，任何模块只许 append） ---- */
/* textlayout.c：文本度量 / 折行 / 省略 / 字号 / 伪粗 / 等宽数字 */
int       txt_font_h(uint8_t font_size, uint8_t scale);
/* B12: 度量环形缓存整表失效（语言切换后译文宽度/行高不可复用旧条目）。 */
void      txt_cache_reset(void);

/* B12: 各内核内置组件语言同步钩子（命令路径调用；paint 回调只读已写好的缓冲）。 */
void      term_lang_sync(void);
void      fm_lang_sync(void);
void      br_lang_sync(void);
void      np_lang_sync(void);
void      st_lang_sync(void);
void      sak_lang_sync(void);
int       txt_measure_w(const char *s, uint8_t font_size, uint8_t scale,
                        uint8_t tabular);
int       txt_wrapped_h(const char *s, uint8_t font_size, uint8_t scale,
                        uint8_t tabular, int max_w, uint8_t wrap_lines,
                        uint8_t ellipsis, uint8_t line_h_px);
void      txt_draw_block(block *b, uint32_t fg);
/* v3：按钮左图标 + 右文字；l_inset/r_inset 为文字区左右留白 px。 */
void      txt_draw_block_lr(block *b, uint32_t fg, int l_inset, int r_inset);
/* v2.83: 标签 `&X` 加速键字母（小写）；无则 0。 */
int       txt_accel_char(const char *s);
/* 旧像素口径原语（paint.c 导出）：8px/字、scale 1|2、超宽 "..." 截断 */
int       gui_text_trim(const char *txt, int max_w, uint8_t scale,
                        char *out, int outsz);

/* icons.c：内置单色图标（16/32 两档） + tint 令牌着色 */
void      icon_draw(block *b, uint32_t fg, uint32_t accent);
int       icon_glyph_run(block *b, uint8_t idx, uint32_t color, int x0, int y0, int scale);
uint8_t   icon_for_entry(const char *name, int is_dir);   /* v2.83 共用条目图标映射 */

/* sb.c：标准滚动条（track + thumb + 滚轮 + 拖 thumb） */
int       sb_visible(block *b);
void      sb_paint(block *b);
void      sb_trace_set(int on);
void      sb_trace_diag(block *b, const char *path);
int       sb_wheel(block *b, int dy);
/* phase: 0=press 1=drag 2=release；返回 1 表示事件被滚动条吃掉 */
int       sb_mouse(block *b, int x, int y, uint8_t phase);

/* anim.c：固定缓动枚举 + 16ms tick 预生成偏移表 + 可中断 */
void      anim_tick(uint16_t dt_ms);
void      anim_apply(block *b);
void      anim_kick(block *b);
void      anim_kick_ex(block *b, uint16_t delay_ms);
void      anim_kick_walk(block *root);
int       anim_slot_free(void);
void      anim_cancel(block_id id);
void      anim_reduced(int on);
int       anim_busy(void);
/* settings.c：设置页卡片（视口直接子块）探针，供 anim-settings 演示/取证 */
int       st_anim_cards(void);
int       st_anim_card_alpha(int i);

/* popover.c：锚定 -> 收缩 -> 钳制(8px) -> 翻转 -> 超 max_h 内部滚动 */
void      pop_layout(block *b);
int       pop_dismiss_at(int x, int y);
int       pop_esc(void);
int       pop_key(int code);          /* v2.83 浮层 ↑↓/Enter/字母直达，1=消费 */

/* paint.c：elevation 九宫阴影（预生成 9-slice，右下光源） */
void      sh_paint(block *b, uint8_t elevation);
/* 子树乘法继承后的有效不透明度（返回 1..255） */
uint8_t   blk_alpha_of(block *b);
/* 该像素的有效覆盖率 0..255：会话 alpha(ordered16 棋盘量化) × 圆角覆盖率 ×
 * 命中区域；alpha==未声明且无圆角时返回 255（旧路径零开销）。 */
uint8_t   blk_cov(block *b, int x, int y);
/* 以覆盖率合成一个像素（内部走 blend_px；cov>=255 直接写）。文本/图标共用。 */
void      blk_px_blend(int x, int y, uint32_t color, int cov);

/* cap2 探针族：`gui cap2-<case>`；cap2probe.c 分派到三个包的实现 */
int       cap2_probe_cmd(const char *arg);
int       cap2_probe_render(const char *arg);
int       cap2_probe_text(const char *arg);
int       cap2_probe_interact(const char *arg);
int       cap2_probe_ce(const char *arg);

/* CE 事件回传：由输入/组件路径调用，decl.c 负责入队与结构拼装（cap2）。
 * 旧 decl_post_* 语义不变；新事件种类走这三个入口。 */
void      decl_post_wheel(struct block *b, int dx, int dy);
void      decl_post_input(struct block *b, const char *utf8);
void      decl_post_dismiss(struct block *b);
void      decl_dump_ce_rects(void);

/* blkgen.c: built-in page built from a .blk.json fixture (full-fidelity) */
int       blkgen_build(void);

/* input.c（探针注入钩子，复用真实命中/拖拽路径） */
void      gui_inject_press(int x, int y);
void      gui_inject_move(int x, int y);
void      gui_inject_release(void);
void      gui_inject_rpress(int x, int y);   /* v2.83 探针：右键命中链 */
void      gui_inject_release_at(int x, int y);   /* v2.83 探针：指定松开坐标重算命中 */
void      gui_inject_hover(int x, int y);
void      gui_inject_press_block(block_id id);
void      gui_inject_hover_block(block_id id);
void      gui_inject_key(int code);

/* v2.88 bootui.c：开机动画 + 登录界面（无参 gui/desktop 流程与探针） */
int       gui_boot_login_flow(void);
void      gui_probe_bootanim(const char *mode);
void      gui_probe_login(const char *mode);
int       gui_anim_pref_on(void);
int       gui_session_uid(void);
uint32_t  gui_session_caps(void);
int       gui_session_login(const char *name);
const char *gui_boot_flow_reason(void);
void      gui_inject_wheel(int x, int y, int dz);
block_id  gui_hit_test(int x, int y);
int       gui_interaction_at(int x, int y, block_id *out, uint8_t *rdir);
void      gui_probe_cursor_walk(void);
#define GUI_IT_NONE   0
#define GUI_IT_MOVE   1
#define GUI_IT_RESIZE 2
block    *gui_hover_target(void);
/* 2026-12-09 UI-G2：最近鼠标坐标（自绘组件 hover 判定；只读）。 */
void      gui_cursor_get(int *x, int *y);
int       gui_cursor_shape_get(void);   /* v2.96: CURSOR_* 当前形状（agentd 用） */
/* v2.96: 内置 computer-use bridge（agentd.c）：桌面单拍轮询串口 JSON-RPC。 */
void      agent_poll(void);
/* v2.96: agentd 的 app.launch 复用 CLI CUA 开窗表（cua.c）。 */
int       cua_launch_app(const char *name, const char *path);
block    *gui_press_target(void);
void      gui_focus_raise(block_id id);
void      gui_modal_inert(block_id overlay_id);

/* v2.80 hotfix: 进桌面时的状态归零（输入态 / chrome 静态句柄） */
void      gui_input_reset(void);

/* chrome.c: 桌面骨架构建（demo 桌面壳：任务栏/侧栏/样本图标）。
 * 原为内部函数，CLI CUA（cua.c）引导进桌面时复用同一份构建。 */
void      gui_demo_build(void);
/* chrome.c: 桌面单拍（输入泵 + 帧门控 + 组件 tick + cua_pump）。
 * 供 cua.c 的服务循环复用，避免把 gui_idle_step 的静态实现复制一份。 */
void      gui_cua_step(void);void      gui_chrome_reset(void);

/* chrome.c 开始菜单状态 */
void      gui_menu_open(void);
void      gui_menu_close(void);
int       gui_menu_is_open(void);
int       gui_menu_accel(int code);   /* v2.83 Alt+字母：开菜单 / 直达匹配，1=已消费 */
int       gui_menu_tab(int backward); /* v2.93 Tab/Shift+Tab：菜单条目循环，1=已消费 */
int       gui_tab_step(int backward);  /* v2.93 Tab 统一入口：菜单/浮层/窗口焦点链 */
int       gui_tab_focus_root(block_id root, int backward);
block_id  gui_focus_id(void);

/* inputbox.c BLK_INPUT 单行输入框（v1 单实例） */
void      ib_attach(block_id id, void (*on_submit)(block_id id, const char *text));
void      ib_set_change(void (*cb)(block_id id, const char *text));
void      ib_set_placeholder(const char *ph);
void      ib_activate(block_id id);
void      ib_reset(void);
void      ib_reset_if_owner(int tid);
int       ib_is_active(void);
void      ib_get_state(int *len, int *pos);
int       ib_key(int code, void *ud);
void      ib_render(block_id id);

/* paint.c 边框绘制（settings.c / shadows.c 复用；此前仅 shadows.c 本地 extern） */
void      gui_draw_border(int x, int y, int w, int h, uint32_t color, uint8_t bw);

/* titlebar.c 统一窗口标题栏（v2.83）：[-][□][x] 三钮 + 跟随宽度 + 拖动由
 * 窗口根的 DRAG_TITLE 承担（本 helper 不再各窗手写标题条）。 */
typedef struct {
    block_id bar, text, bmin, bfull, bclose;
} gui_tbar_t;

void      gui_tbar_build(block_id root, const blk_spec *bar_proto,
                         const char *text,
                         void (*on_close)(block_id, int32_t, int32_t),
                         void *usr, int with_min, gui_tbar_t *out);
/* 圆角几何复用入口（paint.c）：短边连续裁剪 + 解析式抗锯齿填充。
 * 资源管理器改造（T-06-20/-21/-22）的 radius:pill 12x12、20px 高搜索框
 * 等 2r==短边 的临界几何一律走这里，不许各写一份圆角画法。 */
int       gui_radius_fit(int r_req, int w, int h);
void      gui_fill_round_rect(int x, int y, int w, int h, int r, uint32_t color);

/* v2.90 圆角轮廓复用：块体实际四角半径（与 body_fill/body_border 同一判定，
 * 顺序 TL,TR,BL,BR；0=方角），及圆角矩形有符号距离×2（输入为 2 倍坐标，
 * 返回 2×像素距离，负值=形状内）。阴影 / 接触环按同一圆角几何绘制。 */
void      gui_block_radii(block *b, int r[4]);
int       gui_round_sdf2(int px2, int py2, int w2, int h2,
                         int rtl2, int rtr2, int rbl2, int rbr2);

/* v2.90 输入光标（caret）全局闪烁相位：visible=当前相位是否可见；poke=按键
 * 后重置为可见并重新计时；targets_mark=相位翻转时给带光标的控件打脏位。 */
int       gui_caret_visible(void);
void      gui_caret_poke(void);
/* v2.91: login password field caret target (phase flip repaints it). */
void      bu_login_caret_mark(void);
void      gui_caret_targets_mark(void);
void      gui_lang_sync(void);
/* 各组件在相位翻转时标脏自己的光标宿主（未激活/未打开时为 no-op）。 */
void      ib_caret_mark(void);
void      np_caret_mark(void);
void      term_caret_mark(void);
void      fm_caret_mark(void);

/* 只建右侧三色圆点组（自绘标题条的组件共用同一几何/配色） */
block_id  gui_tbar_dots(block_id bar, const blk_spec *bar_proto, int32_t bar_h,
                        void (*on_close)(block_id, int32_t, int32_t), void *usr,
                        int with_min, gui_tbar_t *out);
/* T-2026-12-13-07：帧尾只读打印标题条对齐/圆点组落点（TBAR:align）。 */
void      gui_tbar_probe_frame(void);
/* v2.92：上游风味下，给自建标题条（设置窗）补一个 16x16 经典方块窗控钮。
 * kind 取 0=关闭 / 1=最小化 / 2=最大化（与 gui_tbar_dots 的 DOT_KIND_* 同值）。 */
block_id  gui_tbar_classic_button(block_id bar, uint16_t layer, int kind,
                                  void (*cb)(block_id, int32_t, int32_t));
int       gui_tbar_key(int code);        /* F10 最小化 / F11 全屏（聚焦实例） */
void      gui_work_area(int *w, int *h); /* 桌面可用区（扣任务栏） */

/* settings.c 外观设置组件 + 风格档位（app / calm） */
void      gui_settings_open(void);
void      gui_settings_close(void);
int       gui_settings_active(void);
void      st_layout_rects(int i, int *x, int *y, int *w, int *h);
void      st_probe_rects(int i, int *x, int *y, int *w, int *h);
/* T-2026-12-06-03：images 根/视口/状态行几何导出（0=root 1=vp 2=status） */
void      im_probe_rects(int i, int *x, int *y, int *w, int *h);
/* T-2026-12-06-04：browser root/content/status 几何导出 */
void      br_probe_rects(int i, int *x, int *y, int *w, int *h);
int       gui_style_calm(void);
int       gui_pref_iconsize(void);
int       gui_pref_fontsize(void);
void      gui_desktop_icons_rebuild(void);
void      gui_style_set(int calm);
void      gui_style_load(void);
void      gui_probe_settings_accent(int idx);   /* I2: headless accent swatch probe */
void      gui_probe_settings_mouse(int speed, int style); /* GM-1204: headless mouse cfg probe */
void      gui_probe_settings_ui(void);       /* B: readback persisted appearance values */
void      gui_probe_settings_b(int grp, int i); /* B: apply group option then readback */
void      gui_probe_settings_page(int n, int expand); /* 取证：切到指定页/展开高级 */
void      gui_settings_select_page(int n, int expand); /* 持久桌面内切页（截图链路） */
void      gui_probe_settings_scroll(void); /* 取证：视口滚轮/拖动回读 scroll_y */
void      gui_probe_settings_search(const char *q);   /* 取证：侧栏搜索过滤态 */

/* registry.c 通用实例登记表（04-C2 / P4-a）。描述符表 16 实例走堆，不进 .bss。 */
/* registry 容量唯一常量：GUI 多实例策略，按实例 id 管理、不按 tid 索引，与 MAX_TASKS 解耦；
 * 任务栏投影容量与之对齐，避免 n<cap 静默截断 */
#define GUI_REG_CAP 16

typedef enum {
    INST_KIND_TERM = 1, INST_KIND_FM = 2,
    INST_KIND_BR   = 3, INST_KIND_NP = 4, INST_KIND_IM = 5,
    INST_KIND_SET  = 6,                 /* I2: Settings 模态面板（不上任务栏） */
    INST_KIND_TM   = 7,                 /* 任务管理器（不上任务栏，仅注册表焦点/置前） */
    INST_KIND_MAX                       /* 哨兵：合法 kind < INST_KIND_MAX */
} inst_kind;


/* ---- P5：kind 元数据唯一权威表（04-C2.5）----
 * 一个 kind 的"显示名 / 任务栏显示位 / 键盘钩子 / 滚轮钩子"只在这张表里写一次。
 * 表用 designated initializer 填 [INST_KIND_X] = {...}：漏写不会编译报错（C 自动补零），
 * 所以必须配 kinds_selfcheck() 的运行时自检（缺 name 即红）。
 * 钩子以"访问器函数指针"形式存表，避免静态初始化无法调用函数。 */
typedef int (*gui_hook_fn)(int, void *);
typedef gui_hook_fn (*gui_hook_acc)(void);

enum { TB_KIND_TERM = 1, TB_KIND_FM = 2, TB_KIND_BR = 3, TB_KIND_NP = 4, TB_KIND_IM = 5 };

typedef struct {
    const char   *name;     /* 任务栏/探针显示名；0 = 该 kind 未登记（自检即红） */
    int           tb_kind;  /* 任务栏显示位（TB_KIND_*）；0 = 不上任务栏 */
    gui_hook_acc  key;      /* 0 = 不支持键盘 */
    gui_hook_acc  wheel;    /* 0 = 不支持滚轮 */
} k_kind_row;

extern const k_kind_row k_inst_kinds[INST_KIND_MAX];
void kinds_selfcheck(void);

typedef struct {
    uint32_t    inst_id;      /* registry 内唯一，0 = 无效 */
    inst_kind   kind;
    block_id    root;         /* 实例根块 id（btable 可查） */
    const char *title;        /* 任务栏 / 探针展示标题 */
    uint8_t     active;       /* 1 = 当前 focus 实例；全表至多一条 active=1 */
    uint8_t     owner;        /* 0 = 内核；>0 = CE pid（镜像根块 owner） */
    void       *focus_ud;     /* 组件私有上下文，交单键盘钩子路由 */
} inst_rec_t;

uint32_t  inst_register(inst_kind kind, block_id root, const char *title,
                        void *focus_ud, uint8_t owner);
void      inst_unregister(uint32_t inst_id);
int       inst_iterate(inst_rec_t *out, int cap);
const inst_rec_t *inst_active(void);
int       inst_set_active(uint32_t inst_id);
/* 2026-12-10：按窗口根块反查实例 id（输入层点窗聚焦用）。未登记返回 0。 */
uint32_t  inst_id_of_root(uint32_t root);
/* 关闭移交：返回在跑记录里 z 最大（最靠前）的实例 id；平手取后登记者；空表返回 0。 */
uint32_t  inst_focus_topmost(void);
void      registry_selftest(void);

/* 04-C3.1 focus 唯一入口：切换全局 focus 实例（registry active 位 + 单键/滚轮钩子 +
 * 置前 + 标题脏位）。inst_id==0 = 清空焦点（卸钩子、全表 active 清 0）。除本入口外，
 * 业务路径不得直接写全局钩子或私有 active（04-C3.3 F-1/F-2）。 */
int       gui_focus_set(uint32_t inst_id);

/* ---- A.1211 渲染底座 / B.1211 液态玻璃（内部模块，不进 CE ABI） ------------ */
/* render_surf.c */
void      surf_session_reset(void);
void      surf_set(int on);
int       surf_enabled(void);
uint8_t  *surf_acquire(block_id id, int w, int h, uint32_t *pitch);
void      surf_invalidate(block_id id);
void      surf_mark_valid(block_id id);
int       surf_is_valid(block_id id, int w, int h);
uint32_t  stat_surf_reuse(void);
void      surf_note_event(void);
uint32_t  surf_frame_commit_events(void);
void      surf_frame_counters_reset(void);
void      surf_note_surf(void);
void      surf_note_deg(void);
void      surf_note_occl_window(void);
void      surf_note_bg_miss(void);
void      surf_note_present_retrace(void);
void      surf_note_present_fallback(void);
void      surf_note_drop_frame(void);
void      surf_note_idle_frame(void);
void      bgcache_init(void);
void      bgcache_invalidate(void);
int       bgcache_valid(void);
void      bgcache_snapshot(const uint8_t *back, uint32_t pitch);
void      bgcache_restore(uint8_t *back, uint32_t pitch, int x, int y, int w, int h);
void      surf_stage_record(int stage, uint32_t us);
void      surf_stage_reset(void);
void      surf_report(void);
uint32_t  surf_surf_win(void);
uint32_t  surf_deg_win(void);
uint32_t  surf_alloc_fail(void);
uint32_t  surf_pool_bytes(void);
uint32_t  surf_budget_bytes(void);
/* T-2026-12-12-07 可观测化：池金丝雀扫描 + 每帧水位行。 */
void      surf_canary_scan(void);
void      surf_frame_stat_line(void);
/* 设置窗路径打点（open/close/resize/scroll）+ 崩溃环窗口上下文。 */
void      gui_settings_frame_tick(void);
/* glass.c */
void      glass_session_reset(void);
void      glass_set(int on);
int       glass_enabled(void);
int       glass_capture(block *root);
void      glass_apply(block *root);
void      glass_report(void);
/* render-1211 A/B 取证只读访问器：不改动任何玻璃算法。 */
void      glass_probe_target(block_id id);
int       glass_probe_target_matched(void);
uint32_t  glass_probe_capture(int x, int y);  /* g_a 原始采样背景（局部坐标） */
uint32_t  glass_probe_blur(int x, int y);     /* g_c 两趟模糊后背景（局部坐标） */
int       glass_probe_keep(int x, int y);     /* 保留区命中（屏幕坐标） */
void      glass_probe_size(uint32_t *w, uint32_t *h);
void      glass_probe_hl_in(uint32_t *bg, int *dot, int *band, uint32_t *base);

#endif /* CATOS_GUI_INT_H */
