#ifndef GUI_LNK_H
#define GUI_LNK_H
/*
 * lnk.h -- v2.83 R15：`.lnk` 快捷方式（方案 A）。
 * 一个 .lnk 就是普通文本文件，内容只有一行目标绝对路径（/Apps/editor.ce）。
 * 不引入新 FS 类型、不动 fsck；只解析首行，跟随最多 4 层防环。
 */
#include <stdint.h>

#define LNK_MAX_DEPTH 4

/* 返回码 */
#define LNK_OK        0
#define LNK_NOT_LNK  -1    /* 扩展名不是 .lnk */
#define LNK_MISSING  -2    /* 文件不存在 / 不可读 */
#define LNK_BAD_PATH -3    /* 首行不是以 / 开头的绝对路径 */
#define LNK_TOO_DEEP -4    /* 链超过 LNK_MAX_DEPTH */
#define LNK_DANGLING -5    /* 目标不存在 */

int  lnk_is_path(const char *name);                 /* 扩展名 .lnk（大小写不敏感） */
int  lnk_target(const char *path, char *out, int cap);
int  lnk_resolve(const char *path, char *out, int cap, int *depth_out);
/* 按目标类型分派（目录→filemgr、txt→notepad、bmp/ppm→images、.ce/.sh→run）。0=已分派 */
int  lnk_is_installer(const char *target);       /* 基名 install/installer/catos-install */
int  lnk_dispatch(const char *target);
const char *lnk_err_name(int rc);

#endif
