/* ce_rec_gen.h —— CE 记录/绘图描述结构唯一来源（P5 §4.4）
 *
 * 起因：`ce.h`（内核侧）与 `ce_abi.h`（应用侧）各自手抄同一批结构体，
 * 改一处忘另一处只有运行时错位才发现。现在只在此文件定义一次，
 * 两侧均 `#include` 它。四段用同一组 guard，保证同一 TU 双向包含不重定义。
 * 约束：本文件内容即 CE ABI，只允许 append-only。
 */
#ifndef CATOS_CE_REC_GEN_H
#define CATOS_CE_REC_GEN_H

#include <stdint.h>

#ifndef CATOS_GFX_TYPES_H
#define CATOS_GFX_TYPES_H
typedef struct {
    int32_t  x, y, w, h;
    uint32_t rgb;               /* 0x00RRGGBB */
} gfx_rect_t;
typedef struct {
    const uint8_t *src;         /* w*h*3 tightly packed RGB24 bytes */
    int32_t  x, y, w, h;
} gfx_blit_t;
#endif

#ifndef CATOS_CV_TYPES_H
#define CATOS_CV_TYPES_H
typedef struct {
    int32_t  res;               /* >=0 kernel resource handle; <0 on failure */
    int32_t  w, h, stride;      /* stride = w*3 RGB24 bytes per row          */
    void    *buf;                /* app-arena mmap buffer (ring3 writable)    */
} ce_canvas_t;

typedef struct {
    int32_t  res;
    int32_t  x, y, w, h;         /* dirty sub-rectangle inside the canvas    */
} cv_present_t;
#endif

#ifndef CATOS_DECL_TYPES_H
#define CATOS_DECL_TYPES_H
typedef struct {
    int32_t  id;
    int32_t  parent;
    uint8_t  kind;
    uint8_t  pad0;
    uint16_t layer;
    int32_t  req_w, req_h;
    int32_t  text_off;
    int32_t  pix_off;
    int32_t  pix_w, pix_h;
    int32_t  res;
} ce_blk_rec_t;
typedef struct {
    int16_t  type;
    int16_t  code;
    int32_t  id;
    int32_t  x, y;
    int32_t  w, h;
} ce_blk_event_t;

/* cap2：声明记录扩展（append-only；前 40B 与 ce_blk_rec_t 完全一致）。
 * 旧应用仍按 40B 记录提交；应用以 rec2 提交时先探测能力（decl_caps），
 * 内核按 base 之后的扩展段取新字段。缺省全 0 = 旧行为。 */
typedef struct {
    ce_blk_rec_t base;      /* 40B，语义不变 */
    uint8_t  cap_ver;       /* 1 = rec2；其它由内核拒绝 */
    uint8_t  alpha;         /* 0=未声明(≡255)；1..255 */
    uint8_t  alpha_mode;    /* 0=ordered16 1=none */
    uint8_t  elevation;     /* 0..5 */
    uint8_t  corner_tl, corner_tr, corner_br, corner_bl; /* 0..63/128=pill/255=auto */
    uint8_t  wrap_lines;    /* 0/1..6/255 */
    uint8_t  ellipsis;      /* 0/1/2 */
    uint8_t  font_size;     /* 0/1/2/3/4 */
    uint8_t  font_bold;
    uint8_t  font_tabular;
    uint8_t  line_h;
    uint8_t  anim_ease;     /* 0..7 */
    uint8_t  anim_mask;     /* bit0..5 */
    uint8_t  scrollbar;     /* 0/1/2 */
    uint8_t  scroll_axis;   /* 0/1/2/3 */
    uint8_t  border_sides;  /* bit0 l..bit3 b */
    uint8_t  icon;
    uint8_t  tint_role;
    uint16_t anim_ms;
    uint16_t pop_max_h;
    uint32_t anchor_id;
    uint8_t  pop_prefer;
    uint8_t  corner_shape;
    uint8_t  pad_[2];
    /* v3 按钮图片（append-only；-1/0 = 未声明 ≡ 旧行为）。 */
    int32_t  img_off;
    uint8_t  icon_sz;
    uint8_t  pad2_[3];
} ce_blk_rec2_t;
#define CE_BLK_REC2_VER 1

/* cap2：事件结构 append-only 扩展（前 20B 与 ce_blk_event_t 一致）。 */
typedef struct {
    int16_t  type;
    int16_t  code;
    int32_t  id;
    int32_t  x, y;
    int32_t  w, h;
    int32_t  target_id;
    uint8_t  ev_kind;       /* 0=click 1=focus 2=blur 3=input 4=wheel 5=key 6=dismiss */
    uint8_t  mods;
    int16_t  wheel_dx, wheel_dy;
    uint8_t  utext[24];     /* UTF-8，NUL 结尾 */
    uint32_t seq;
} ce_blk_event2_t;
#endif

#ifndef CATOS_CV_ERR_H
#define CATOS_CV_ERR_H
#define E_EPERM            (-1)   /* command drawing gated off for CE       */
#define E_CANVAS_KIND      (-30)  /* bad canvas object / kind                */
#define E_CANVAS_QUOTA     (-31)  /* per-task / size / rate quota exceeded   */
#define E_CANVAS_BOUNDS    (-32)  /* rect or dimensions out of range         */
#define E_PIX_FIELD        (-33)  /* commit record carries inline pixel field*/
#define E_CANVAS_BADH      (-34)  /* unknown / foreign resource handle       */
#endif

#endif /* CATOS_CE_REC_GEN_H */
