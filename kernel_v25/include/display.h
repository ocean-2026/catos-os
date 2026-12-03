#ifndef CATOS_DISPLAY_H
#define CATOS_DISPLAY_H
/*
 * display.h -- v2.83 R16：屏幕几何的单一来源。
 *
 * P0：行为保持 800×600（数值与 gfx24.h 的 GFX24_W/H 完全相同），只是把散落在
 * be_vbe / be_vbe24 / GUI 工作区里的字面量收敛到这里。
 * P1：disp_w()/disp_h() 将返回运行时探测到的模式（1024×768 → 800×600 → 640×480）。
 */
#include <stdint.h>

#define DISP_W        800
#define DISP_H        600
#define DISP_TASKBAR  32                 /* 任务栏高度 */
#define DISP_WORK_H   (DISP_H - DISP_TASKBAR)   /* 568：工作区高度 */
#define DISP_FONT_W   8
#define DISP_FONT_H   16
#define DISP_COLS     (DISP_W / DISP_FONT_W)    /* 文本 100 列 */
#define DISP_ROWS     (DISP_H / DISP_FONT_H)    /* 文本 37 行 */

/* 运行时几何（P0 恒等于上面的编译期值；P1 由显示探测改写）。
 * 一律 static inline：不进独立目标文件，避免改变内核镜像布局。 */
static int g_disp_w_ = DISP_W;
static int g_disp_h_ = DISP_H;

static inline int disp_w(void) { return g_disp_w_; }
static inline int disp_h(void) { return g_disp_h_; }
static inline int disp_work_h(void) { return g_disp_h_ - DISP_TASKBAR; }
static inline int disp_cols(void) { return g_disp_w_ / DISP_FONT_W; }
static inline int disp_rows(void) { return g_disp_h_ / DISP_FONT_H; }
static inline int disp_is_portrait(void) { return g_disp_h_ > g_disp_w_; }
static inline void disp_set_mode(int w, int h) { g_disp_w_ = w; g_disp_h_ = h; }

#endif
