/*
 * tokens.c -- 三套令牌取值（规格 §6）。
 *
 * v1 无 radius / elevation / 动画：字段置 0，绘制路径不产生任何
 * 圆角、阴影或过渡效果。
 */
#include "gui/tokens.h"

static const struct style tok_dark = {
    .fg = 0xE8E8ECu, .bg = 0x1E1E26u, .accent = 0x4C8DFFu,
    .panel = 0x2A2A34u, .bar = 0x3A3A48u, .border = 0x555A66u, .line = 0x555A66u,
    .scale = 1, .pad = 0, .border_w = 1,
    .radius = 0, .elevation = 0, .anim_ms = 0,
    .radius4 = { 8, 8, 8, 8 },
    .shadow = { 0, 28, 44, 64, 88, 120 },
    .spacing = 8,
    .font_small = 8, .font_body = 16, .font_title = 24, .font_display = 32,
    .line_h = 18, .radius_hc_zero = 0, .border_w_hc = 2,
    .muted = 0x9A9AA8u, .hover_bg = 0x32323Eu, .sel_bg = 0x4C8DFFu, .sel_fg = 0xF5F8FFu,
    .sidebar_bg = 0x23232Cu, .toolbar_bg = 0x30303Bu, .status_bg = 0x26262Fu, .preview_bg = 0x23232Cu,
    .icon_dir = 0x5B9DFFu, .icon_file = 0xBFBFCCu, .icon_image = 0x39C6B0u,
    .dot_close = 0xE5484Du, .dot_min = 0xF5B400u, .dot_full = 0x30B34Cu
};
static const struct style tok_light = {
    .fg = 0x181820u, .bg = 0xECECF1u, .accent = 0x2563D8u,
    .panel = 0xDDDDE6u, .bar = 0xC8C8D6u, .border = 0x8A8F9Eu, .line = 0x8A8F9Eu,
    .scale = 1, .pad = 0, .border_w = 1,
    .radius = 0, .elevation = 0, .anim_ms = 0,
    .radius4 = { 8, 8, 8, 8 },
    .shadow = { 0, 24, 40, 56, 80, 112 },
    .spacing = 8,
    .font_small = 8, .font_body = 16, .font_title = 24, .font_display = 32,
    .line_h = 18, .radius_hc_zero = 0, .border_w_hc = 2,
    .muted = 0x5C6070u, .hover_bg = 0xE6E6EEu, .sel_bg = 0x2563D8u, .sel_fg = 0xFFFFFFu,
    .sidebar_bg = 0xE7E7EEu, .toolbar_bg = 0xD8D8E2u, .status_bg = 0xE2E2EAu, .preview_bg = 0xE7E7EEu,
    .icon_dir = 0x2563D8u, .icon_file = 0x4E5260u, .icon_image = 0x0E8A7Au,
    .dot_close = 0xE5484Du, .dot_min = 0xF5B400u, .dot_full = 0x30B34Cu
};
static const struct style tok_hc = {
    .fg = 0xFFFFFFu, .bg = 0x000000u, .accent = 0xFFFF00u,
    .panel = 0x101010u, .bar = 0x202020u, .border = 0xFFFF00u, .line = 0xFFFF00u,
    .scale = 1, .pad = 0, .border_w = 2,
    .radius = 0, .elevation = 0, .anim_ms = 0,
    .radius4 = { 0, 0, 0, 0 },
    .shadow = { 0, 0, 0, 0, 0, 0 },
    .spacing = 8,
    .font_small = 8, .font_body = 16, .font_title = 24, .font_display = 32,
    .line_h = 18, .radius_hc_zero = 1, .border_w_hc = 2,
    .muted = 0xD0D0D0u, .hover_bg = 0x303030u, .sel_bg = 0xFFFF00u, .sel_fg = 0x000000u,
    .sidebar_bg = 0x080808u, .toolbar_bg = 0x181818u, .status_bg = 0x101010u, .preview_bg = 0x080808u,
    .icon_dir = 0xFFFF00u, .icon_file = 0xFFFFFFu, .icon_image = 0x00FFFFu,
    .dot_close = 0xE5484Du, .dot_min = 0xF5B400u, .dot_full = 0x30B34Cu
};

const struct style *gui_token_style(enum gui_token t) {
    switch (t) {
    case TOK_DARK:           return &tok_dark;
    case TOK_LIGHT:          return &tok_light;
    case TOK_HIGH_CONTRAST:  return &tok_hc;
    default:                 return &tok_dark;
    }
}

/* 当前生效主题；绘制路径一律取这里，不允许在 UI 路径写死 RGB。 */
static const struct style *active_style = &tok_dark;

/* v2.83 需求 8：桌面直属子块默认形状档。默认即"圆润"（16px 角），
 * 与既有窗口观感一致；选择器可切直角 / 圆润 / 智能吸附。 */
static gui_desk_default_t g_desk = {
    .corner_radius = 16,
    .corner_mode   = 2,
    .radius4       = { 16, 16, 16, 16 },
    .border_w      = 0,
    .elevation     = 0,
    .shape_mode    = 1,
    .snap_on       = 1,
    .snap_px       = 8,
};

const gui_desk_default_t *gui_desk_default(void) { return &g_desk; }
uint8_t gui_desk_shape_mode(void) { return g_desk.shape_mode; }
int     gui_desk_snap_on(void) { return g_desk.snap_on; }
int     gui_desk_snap_px(void) { return g_desk.snap_px; }

void gui_desk_set_shape(uint8_t mode) {
    g_desk.shape_mode = mode;
    if (mode == 0) {                       /* 直角 */
        g_desk.corner_mode = 1;
        g_desk.corner_radius = 0;
    } else if (mode == 1) {                /* 圆润 */
        g_desk.corner_mode = 2;
        g_desk.corner_radius = 16;
        g_desk.radius4[0] = g_desk.radius4[1] = 16;
        g_desk.radius4[2] = g_desk.radius4[3] = 16;
    } else {                               /* 智能吸附 */
        g_desk.corner_mode = 2;
        g_desk.corner_radius = 16;
        g_desk.radius4[0] = g_desk.radius4[1] = 16;
        g_desk.radius4[2] = g_desk.radius4[3] = 16;
    }
    g_desk.snap_on = (mode == 2) ? 1 : g_desk.snap_on;
}

void gui_desk_set_snap(int on, int px) {
    g_desk.snap_on = on ? 1 : 0;
    if (px > 0 && px <= 32) g_desk.snap_px = (uint8_t)px;
}

/* I2：accent 运行期覆盖槽（Settings / `accent` 命令 / 启动回贴）。
 * 未覆盖时 active_style 直接指向静态令牌；一旦覆盖，active_style 指向
 * 副本，切令牌时把新令牌拷进副本并保留覆盖色。 */
static struct style tok_override;
static uint32_t accent_override_rgb;
static int accent_override;

/* 活动令牌枚举 id：override 生效后 active_style 指向 tok_override 副本，
 * 指针相等判主题会恒假；主题判定一律按此 id 比较，不按 style 指针。 */
static enum gui_token active_token = TOK_DARK;

const struct style *gui_active_style(void) { return active_style; }
enum gui_token gui_active_token(void) { return active_token; }

void gui_set_token(enum gui_token t) {
    active_token = t;
    active_style = gui_token_style(t);
    if (accent_override) {
        tok_override = *active_style;
        tok_override.accent = accent_override_rgb;
        active_style = &tok_override;
    }
}

void gui_token_set_accent(uint32_t rgb) {
    accent_override_rgb = rgb;
    accent_override = 1;
    tok_override = *active_style;
    tok_override.accent = rgb;
    active_style = &tok_override;
}

int gui_token_accent(uint32_t *rgb) {
    if (!rgb) return -1;
    *rgb = active_style->accent;
    return 0;
}
