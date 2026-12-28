#ifndef CATOS_GUI_GUI_H
#define CATOS_GUI_GUI_H

/*
 * gui.h -- 块化声明式 GUI 对外接口（内核态，规格 §2 / §9 / §11）。
 *
 * 块树、布局、脏标记、合成全部在 kernel_v25 内核态完成；不引入独立
 * Shell 进程、不引入显示服务进程、不做 IPC；v1 只有 A 档同树隔离。
 *
 * 内容协议 v1（规格 §7）：BLK_SURFACE 为 24bpp 不透明位图，1:1 blit、
 * 越界裁剪、不缩放不做 alpha，供给方只有内核内模块。CE 接入槽位
 *   gui_surface_attach(w,h) -> ptr
 *   gui_surface_dirty(rect)
 * 留到 v2，v1 不实现，结构体与注释预留。
 */
#include <stdint.h>
#include "block.h"

/* ---- 生命周期 ---- */
void      gui_begin(void);                 /* 进入图形块桌面（保存文本侧状态由渲染层负责） */
void      gui_end(void);                   /* 干净退回文本控制台 */
void      gui_reset(void);                 /* 清空块表重建（含根），孤儿数 0 */
void      gui_theme_sync_scheme(const char *scheme);  /* v2.82 R1 P0-1: shell scheme -> gui token, live repaint */
void      gui_skin_apply(int skin, int persist);      /* v2.92: 个性化主题风格 0 原本 / 1 小清新 / 2 上游 */
void      gui_lang_sync(void);            /* B12: shell `lang en|zh` -> live GUI text refresh + repaint */

/* ---- 声明式建块 API ---- */
block_id  b_column (block_id parent, const blk_spec *s);
block_id  b_row    (block_id parent, const blk_spec *s);
block_id  b_stack  (block_id parent, const blk_spec *s);
block_id  b_free   (block_id parent, const blk_spec *s);
block_id  b_text   (block_id parent, const blk_spec *s, const char *txt);
block_id  b_rect   (block_id parent, const blk_spec *s);
block_id  b_image  (block_id parent, const blk_spec *s, const uint8_t *pix, int w, int h);
block_id  b_surface(block_id parent, const blk_spec *s);
block_id  b_divider(block_id parent, const blk_spec *s);
block_id  b_icon   (block_id parent, const blk_spec *s, uint8_t ic);  /* v2.82 R3: 内置图标块（16 档位图，≥24px 2× 放大） */
block_id  b_space  (block_id parent, int w, int h);
block_id  b_button(block_id parent, const blk_spec *s, const char *txt);
block_id  b_input (block_id parent, const blk_spec *s,
                    void (*on_submit)(block_id id, const char *text));
void      b_set_props(block_id id, const blk_spec *s);
void      b_remove(block_id id);           /* 两阶段销毁 */

/* ---- 帧与投影 ---- */
void      gui_frame(void);                 /* 一帧：measure→layout→paint→flush */

/* rAF 等价物：合成帧回调注册表（browser-gap-1211）。
 * gui_frame_cb_add 返回槽位（≥0），失败 -1；remove 按 usr 注销（usr=0 清全部）。
 * stats 导出某槽 frames/drops；回调签名 (usr, frame_no, dt_ms)。 */
int       gui_frame_cb_add(void (*cb)(void *, uint32_t, uint32_t), void *usr);
void      gui_frame_cb_remove(void *usr);
void      gui_frame_cb_reset(void);
void      gui_frame_cb_stats(int slot, uint32_t *frames, uint32_t *drops);
void      gui_commit_desc(const blk_desc *d, int n);  /* 按 id diff 提交 */
void      gui_rebuild(const blk_desc *d, int n);      /* 全量重建 */

/* ---- 输入泵（shell 主循环调用） ---- */
void      gui_pump_input(void);
int       gui_should_exit(void);
/* install-firstboot-1211: 请求退出当前 GUI 会话（idle 循环随即退回文本 Shell）。 */
void      gui_request_exit(void);

/* ---- 探针计数（规格 §9，真实计数，不许写死） ---- */
uint32_t  stat_frames(void);
uint32_t  stat_layout_nodes(void);
uint32_t  stat_blocks_live(void);
uint32_t  stat_blocks_leaked(void);
uint32_t  stat_double_commit(void);
uint32_t  stat_damage_rects(void);
uint32_t  stat_damage_area(void);
uint64_t  stat_frame_cycles(void);
uint32_t  stat_last_frame_us(void);

/* 第 2a 轮：帧性能观测（只测量，不优化）。op ∈ on|off|reset；无参 = dump。 */
void      gui_perf_set(const char *op);
void      gui_perf_dump(void);

/* ---- 自检探针（串口 GUI: 前缀行） ---- */
uint32_t  gui_tree_hash(void);
void      gui_probe_idempotent(void);
void      gui_probe_leak(void);

/* ---- 组件层（内核内块子树，无进程 / IPC / 显示服务） ---- */
/* 记事本 */
void      gui_notepad_open(const char *path);
/* 2026-12-07 探针：造脏数据弹保存询问框（pixel 门 dlg 组用）。 */
void      gui_notepad_probe_dlg(void);
void      gui_notepad_close(void);
void      gui_notepad_request_close(void);
/* notepad 只读探针（T-06-15 保存弹窗残留 / T-06-17 最小化） */
int       np_probe_open(void);
void      np_probe_vis(int *vis, int *mined);
void      np_probe_root(int r[4]);
void      np_dlg_probe(int *open_, int *attached, int r[4]);
void      np_dlg_save_rect(int r[4]);
int       gui_notepad_active(void);
int       gui_notepad_lines(void);
int       gui_notepad_scroll_top(void);
int       gui_notepad_col(void);
int       gui_notepad_row(void);
int       gui_notepad_pos(void);
int       gui_notepad_dirty(void);
int       gui_notepad_dialog_open(void);
int       gui_notepad_full(void);
int       gui_notepad_len(void);
const char *gui_notepad_text(void);
const char *gui_notepad_path(void);
block_id  gui_notepad_root(void);
void      gui_notepad_focus(void);

/* 画布兼容层 */
block_id  b_canvas(block_id parent, const blk_spec *s, int w, int h);
uint8_t  *gui_canvas_buffer(block_id id);
void      cv_pixel(block_id id, int x, int y, uint32_t rgb);
void      cv_hline(block_id id, int x0, int x1, int y, uint32_t rgb);
void      cv_vline(block_id id, int x, int y0, int y1, uint32_t rgb);
void      cv_fill_rect(block_id id, int x, int y, int w, int h, uint32_t rgb);
void      cv_dirty(block_id id, int x, int y, int w, int h);
void      cv_blit24(block_id id, const uint8_t *src, int x, int y,
                    int w, int h, int src_stride);
void      gui_canvas_demo(void);
void      gui_canvas_close_all(void);
int       gui_canvas_active(void);
/* T-2026-12-05-05：演示画布每帧推进（桌面空闲环调用，给方块移动提供帧驱动）。 */
void      gui_canvas_frame_tick(void);
int       gui_canvas_w(void);
int       gui_canvas_h(void);

/* 资源管理器 */
void      gui_filemgr_open(const char *path);
void      gui_filemgr_close(void);
int       gui_filemgr_is_open(void);
int       gui_filemgr_count(void);
/* 2026-12-09 UI-G2：资源管理器取证探针（view 0=图标 1=列表；sort -1 保持） */
void      gui_fm_probe_set(int slot, int view, int sort_key, int sort_asc);
void      gui_fm_probe_sidebar(int slot, int collapsed);
int       gui_fm_probe_menu(int slot);
void      gui_fm_probe_info(int slot);
int       gui_fm_probe_rect(int slot, int which, int *x, int *y, int *w, int *h);
int       gui_fm_probe_view(int slot);
int       gui_fm_probe_sortkey(int slot);
int       gui_fm_probe_asc(int slot);
/* 多实例隔离探针口径（内部，不进 CE ABI） */
const char *gui_fm_cwd_inst(int slot);
int       gui_fm_count_inst(int slot);
int       gui_fm_sel_inst(int slot);
void      gui_fm_select(int slot, int i);

/* 图片查看器 */
void      gui_images_open(const char *path);
void      gui_images_close(void);
int       gui_images_active(void);
int       gui_images_ok(void);
int       gui_images_w(void);
int       gui_images_h(void);
const char *gui_images_name(void);
const char *gui_images_reason(void);

/* Quick Look 独立入口 v1（按路径直接开只读预览窗，复用 notepad/images 外壳） */
void      gui_preview_open(const char *path);
void      gui_preview_close_all(void);
int       gui_preview_active(void);

/* ---- 浏览器 v0（块子树，自写瘦流式 tokenizer；多实例池） ---- */
void      gui_browser_open(const char *url);
void      gui_browser_close(void);
void      gui_browser_probe_sample(void);
void      gui_browser_probe_anim(void);
void      gui_browser_anim_stats(int slot, uint32_t *frames, uint32_t *drops,
                                  int *ax, int *ay, int *aw, int *ah,
                                  const char **counter);
int       gui_browser_active(void);
int       gui_browser_ok(void);
int       gui_browser_bytes(void);
int       gui_browser_nodes(void);
int       gui_browser_blocks(void);

/* 任务管理器 v1（apps-overnight） */
void      gui_taskmgr_open(const char *path);
void      gui_taskmgr_close_all(void);
int       gui_taskmgr_active(void);
void      tm_probe_rects(int *x, int *y, int *w, int *h);
int  (*gui_tm_key_fn(void))(int code, void *ud);

/* 首启 GUI 安装向导（install-firstboot-1211） */
void      gui_instwiz_open(void);
void      gui_instwiz_close_all(void);
int       gui_instwiz_active(void);
/* 与 IB:installed= 同一判据：1 = 未安装（/etc/install.ok 不存在） */
int       instwiz_not_installed(void);

/* 内置计算器（T-2026-12-10-22） */
void      gui_calc_open(void);
void      gui_calc_close_all(void);
int       gui_calc_active(void);

/* 多实例池 / 任务栏按钮查询口径（内部，不进 CE ABI） */
void      gui_br_focus(int slot);
int       gui_br_count(void);
int       gui_br_active_idx(void);
uint32_t  gui_br_inst_id(int slot);
void     *gui_br_focus_ud(int slot);
block_id  gui_br_root(int slot);
const char *gui_br_url(int slot);
int       gui_br_hist_len(int slot);
/* 书签 / 浏览记录（内存有界，探针口径，不进 CE ABI）。 */
int       gui_br_bm_count(int slot);
int       gui_br_bm_add(int slot, const char *url);
int       gui_br_bm_del(int slot, const char *url);
const char *gui_br_bm_get(int slot, int i);
int       gui_br_hist2_count(int slot);
const char *gui_br_hist2_get(int slot, int i);
int       gui_br_list_mode(int slot);
void      gui_br_list_open(int slot, int mode);
const char *gui_br_addr(int slot);
block_id  gui_br_addr_blk(int slot);
void      gui_br_type(int slot, const char *s);
void      gui_br_submit(int slot);
void      gui_br_open_sample(const char *url);
void      gui_br_back(int slot);
void      gui_br_fwd(int slot);
void      gui_br_reload(int slot);

/* ---- v2.81 隔离式画布通道（应用唯一合法像素出口） ----
 * gui_cvchan_probe(): `gui cvchan` 自检一轮（建画布/写棋盘/present/销毁）。
 * gui_cvchan_frame_tick(): 每帧重置单帧 present 次数配额。 */
int       gui_cvchan_probe(void);
void      gui_cvchan_frame_tick(void);

/* ---- SAK 安全模式（系统覆盖层，pid=0） ---- */
void      gui_sak_poll(void);          /* 空闲节拍轮询 SAK 请求 */
int       gui_sak_active(void);         /* 安全模式是否占用输入 */
int       gui_sak_esc(void);            /* Esc 由 SAK 面板消费则返回 1 */
void      gui_sak_reset(void);         /* 进桌面归零 SAK 静态态 */
int       gui_sak_probe(void);         /* `gui sak` 自检 */

/* ---- 多会话块内终端 ---- */
void      gui_term_open(void);
void      gui_term_close_active(void);
void      gui_term_reset(void);
int       gui_term_count(void);
int       gui_term_active_idx(void);
void     *gui_term_focus_ud(int idx);
const char *gui_term_cwd(int i);
const char *gui_term_last_line(int i);
int       gui_term_lines(int i);
int       gui_term_scroll_top(int i);
int       gui_term_follow(int i);
const char *gui_term_line(int i, int idx);
void      gui_term_run(int i, const char *cmd);
/* 多实例隔离探针口径（内部，不进 CE ABI） */
void      gui_term_focus(int i);
void      gui_term_close_inst(int i);
void      gui_term_type(int i, const char *s);
const char *gui_term_line_buf(int i);
int       gui_term_hist_n(int i);
block_id  gui_term_root(int i);

/* ---- shell 命令入口 ---- */
void      gui_shell_cmd(const char *arg);

/* ---- 命令行注入（CLI CUA）：docs/developer/93-设计规格/gui/cli-cua.md ----
 * `gui open/click/key/dump/shot/...` 把键鼠事件从命令行注入块桌面；同一套
 * 命令经 sshd 的 exec/repl 通道可用（都走 cmd_gui → cua_cmd）。
 *   cua_is_verb(): 首词是否命中注入动词表；0 = 不命中，交回 gui_shell_cmd。
 *   cua_cmd():     执行一条注入命令；返回 0 或失败码（写进 shell 的 $?）。
 *   cua_pump():    桌面服务循环每拍调用，执行排队命令（chrome.c 已接）。 */
int       cua_is_verb(const char *arg);
int       cua_cmd(const char *arg);
void      cua_pump(void);
int       cua_desktop_up(void);
void      cua_usage(void);

/* ---- v2 预留槽位（规格 §7，仅声明、v1 不实现；供给方为内核内模块） ----
 * gui_surface_attach(w,h) -> 指向 24bpp 不透明位图槽的指针；
 * gui_surface_dirty(x,y,w,h) 标记槽位脏区。v1 留空桩，链接期不提供定义。 */
void     *gui_surface_attach(int w, int h);
void      gui_surface_dirty(int x, int y, int w, int h);

#endif /* CATOS_GUI_GUI_H */
