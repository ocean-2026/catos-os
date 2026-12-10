/*
 * preview.c -- Quick Look 独立入口 v1（apps-overnight 线）。
 *
 * 按路径直接弹只读预览窗，不依赖文件管理器内部选中态：
 *   - 图片扩展名（bmp/ppm/png/jpg/jpeg/gif）→ 复用图片查看器 gui_images_open；
 *   - 其余文本类（txt/md/c/h/...）      → 复用记事本外壳 gui_notepad_open。
 *
 * v1 限制（写进待办总表）：
 *   - 文本预览复用记事本缓冲，尚未做"锁定只读、禁止编辑/保存"的独立只读层；
 *   - 目录摘要预览、图片等比独立缩放、Space 双击联动留给 v2；
 *   - filemgr 内 Space 触发需选中文件名 getter，由 filemgr 线补完后再接。
 *
 * 串口打点：PREVIEW:open kind=img|txt path=... 供真机探针回验。
 */
#include "gui/gui.h"
#include "fs.h"
#include "serial_log.h"
#include <stddef.h>

static int prev_eq_ci(const char *a, const char *b) {
    while (*a && *b) {
        char x = *a++, y = *b++;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y) return 0;
    }
    return *a == 0 && *b == 0;
}

static int prev_image_ext(const char *p) {
    const char *dot = 0;
    for (const char *q = p; *q; q++) if (*q == '.') dot = q;
    if (!dot) return 0;
    const char *e = dot + 1;
    static const char *const exts[] = {
        "bmp", "ppm", "png", "jpg", "jpeg", "gif", "bmp32", 0
    };
    for (int i = 0; exts[i]; i++) {
        if (prev_eq_ci(e, exts[i])) return 1;
    }
    return 0;
}

void gui_preview_open(const char *path) {
    if (!path || !*path) return;
    int is_img = prev_image_ext(path);
    ser_write("PREVIEW:open kind=");
    ser_write(is_img ? "img" : "txt");
    ser_write(" path=");
    ser_write(path);
    ser_write("\n");
    if (is_img) gui_images_open(path);
    else        gui_notepad_open(path);
}

void gui_preview_close_all(void) {
    gui_images_close();
    gui_notepad_close();
}

int gui_preview_active(void) {
    return gui_images_active() || gui_notepad_active();
}
