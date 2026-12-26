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
    .dot_close = 0xE5484Du, .dot_min = 0xF5B400u, .dot_full = 0x30B34Cu,
    /* v2.92：原本主题 = 既有口径（中性默认，零像素漂移） */
    .flavor = FLAVOR_CLASSIC, .bevel = 0, .title_grad = 0, .desk_grad = 0,
    .desk_pattern = 0, .bold_title = 0, .flat_geom = 0,
    .bevel_hi = 0xFFFFFFu, .bevel_lo = 0x000000u,
    .title_a = 0x3A3A48u, .title_b = 0x3A3A48u, .title_fg = 0xE8E8ECu,
    .bar_a = 0x3A3A48u, .bar_b = 0x3A3A48u, .bar_hi = 0,
    .desk_top = 0x1E1E26u, .desk_bot = 0x1E1E26u, .desk_pat = 0, .desk_pat2 = 0,
    .desk_fg = 0xE8E8ECu,
    .task_active = 0x2A2A34u, .task_idle = 0x3A3A48u,
    .start_a = 0x2A2A34u, .start_b = 0x2A2A34u,
    .paper = 0x2A2A34u,
    .menu_rail_bg = 0x3A3A48u, .menu_rail_fg = 0xE8E8ECu,
    .menu_sel_bg = 0x4C8DFFu, .menu_sel_fg = 0xF5F8FFu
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
    .dot_close = 0xE5484Du, .dot_min = 0xF5B400u, .dot_full = 0x30B34Cu,
    .flavor = FLAVOR_CLASSIC, .bevel = 0, .title_grad = 0, .desk_grad = 0,
    .desk_pattern = 0, .bold_title = 0, .flat_geom = 0,
    .bevel_hi = 0xFFFFFFu, .bevel_lo = 0x000000u,
    .title_a = 0xC8C8D6u, .title_b = 0xC8C8D6u, .title_fg = 0x181820u,
    .bar_a = 0xC8C8D6u, .bar_b = 0xC8C8D6u, .bar_hi = 0,
    .desk_top = 0xECECF1u, .desk_bot = 0xECECF1u, .desk_pat = 0, .desk_pat2 = 0,
    .desk_fg = 0x181820u,
    .task_active = 0xDDDDE6u, .task_idle = 0xC8C8D6u,
    .start_a = 0xDDDDE6u, .start_b = 0xDDDDE6u,
    .paper = 0xDDDDE6u,
    .menu_rail_bg = 0xC8C8D6u, .menu_rail_fg = 0x181820u,
    .menu_sel_bg = 0x2563D8u, .menu_sel_fg = 0xFFFFFFu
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
    .dot_close = 0xE5484Du, .dot_min = 0xF5B400u, .dot_full = 0x30B34Cu,
    .flavor = FLAVOR_CLASSIC, .bevel = 0, .title_grad = 0, .desk_grad = 0,
    .desk_pattern = 0, .bold_title = 0, .flat_geom = 0,
    .bevel_hi = 0xFFFFFFu, .bevel_lo = 0x000000u,
    .title_a = 0x202020u, .title_b = 0x202020u, .title_fg = 0xFFFFFFu,
    .bar_a = 0x202020u, .bar_b = 0x202020u, .bar_hi = 0,
    .desk_top = 0x000000u, .desk_bot = 0x000000u, .desk_pat = 0, .desk_pat2 = 0,
    .desk_fg = 0xFFFFFFu,
    .task_active = 0x101010u, .task_idle = 0x202020u,
    .start_a = 0x101010u, .start_b = 0x101010u,
    .paper = 0x101010u,
    .menu_rail_bg = 0x202020u, .menu_rail_fg = 0xFFFFFFu,
    .menu_sel_bg = 0xFFFF00u, .menu_sel_fg = 0x000000u
};

/* v2.92 小清新：薄荷绿 + 奶油白 + 淡天蓝，圆润大圆角，标题条/任务栏/壁纸渐变，
 * 正文米白纸面；系统应用随令牌整体换装（记事本/终端纸面、资源管理器侧栏等）。 */
static const struct style tok_fresh = {
    .fg = 0x27473Fu, .bg = 0xE2F4EEu, .accent = 0x3DB89Du,
    .panel = 0xFAFDFBu, .bar = 0xC8EADDu, .border = 0x9BD2C3u, .line = 0xB6DDD2u,
    .scale = 1, .pad = 0, .border_w = 1,
    .radius = 0, .elevation = 0, .anim_ms = 0,
    .radius4 = { 16, 16, 16, 16 },
    .shadow = { 0, 16, 26, 38, 54, 72 },
    .spacing = 8,
    .font_small = 8, .font_body = 16, .font_title = 24, .font_display = 32,
    .line_h = 18, .radius_hc_zero = 0, .border_w_hc = 2,
    .muted = 0x4F7C71u, .hover_bg = 0xE0F2EBu, .sel_bg = 0xBCE8DAu, .sel_fg = 0x143F36u,
    .sidebar_bg = 0xEAF7F2u, .toolbar_bg = 0xDEF1EAu, .status_bg = 0xE2F2ECu, .preview_bg = 0xEAF7F2u,
    .icon_dir = 0x2FA48Au, .icon_file = 0x6A9389u, .icon_image = 0xEE9C8Au,
    .dot_close = 0xFF8F8Fu, .dot_min = 0xF7C663u, .dot_full = 0x7AD6A2u,
    .flavor = FLAVOR_FRESH, .bevel = 0, .title_grad = 1, .desk_grad = 1,
    .desk_pattern = 1, .bold_title = 0, .flat_geom = 0,
    .bevel_hi = 0xFFFFFFu, .bevel_lo = 0x5E8B80u,
    .title_a = 0xB9E9DBu, .title_b = 0x98DCC8u, .title_fg = 0x18483Eu,
    .bar_a = 0xC9ECDFu, .bar_b = 0xA6DFCEu, .bar_hi = 0xF2FCF8u,
    .desk_top = 0xDDF4ECu, .desk_bot = 0xC4EAF4u, .desk_pat = 0xF4FCF9u, .desk_pat2 = 0xB4E4D4u,
    .desk_fg = 0x1E4F45u,
    .task_active = 0xFFFFFFu, .task_idle = 0xA9E1D0u,
    .start_a = 0x6FD2B6u, .start_b = 0x49B99Bu,
    .paper = 0xFFFDF4u,
    .menu_rail_bg = 0xF3FBF8u, .menu_rail_fg = 0x1E4F45u,
    .menu_sel_bg = 0xBCE8DAu, .menu_sel_fg = 0x143F36u
};

/* v2.95 上游主题：按上游 CatOS-Next（32bpp 调色板 pal_rgb）忠实复刻经典灰蓝窗格。
 * 调色板取自上游 src/gfx.c pal_rgb：blue #1E3A8A / grey #9CA3AF / darkgrey #4B5563 /
 * lblue #60A5FA / red #B91C1C / green #0B6E4F / yellow #FDE68A / white / black。
 * 上游经典档：平蓝标题条白字、灰面板 + 白纸内容、3D 凹凸边框、灰任务栏 + 亮蓝任务钮、
 * 两栏开始菜单（左白右蓝）。几何仍走我们自己的块树/绘制层，未搬运上游代码。 */
static const struct style tok_upstream = {
    .fg = 0x000000u, .bg = 0x14318Cu, .accent = 0x1E3A8Au,
    .panel = 0xFFFFFFu, .bar = 0x9CA3AFu, .border = 0x000000u, .line = 0x4B5563u,
    .scale = 1, .pad = 0, .border_w = 1,
    .radius = 0, .elevation = 0, .anim_ms = 0,
    .radius4 = { 0, 0, 0, 0 },
    .shadow = { 0, 0, 0, 0, 0, 0 },
    .spacing = 8,
    .font_small = 8, .font_body = 16, .font_title = 24, .font_display = 32,
    .line_h = 18, .radius_hc_zero = 0, .border_w_hc = 2,
    .muted = 0x4B5563u, .hover_bg = 0x60A5FAu, .sel_bg = 0x1E3A8Au, .sel_fg = 0xFFFFFFu,
    .sidebar_bg = 0x9CA3AFu, .toolbar_bg = 0x9CA3AFu, .status_bg = 0x9CA3AFu, .preview_bg = 0x9CA3AFu,
    .icon_dir = 0x1E3A8Au, .icon_file = 0x374151u, .icon_image = 0x0B6E4Fu,
    .dot_close = 0xB91C1Cu, .dot_min = 0xFDE68Au, .dot_full = 0x0B6E4Fu,
    .flavor = FLAVOR_UPSTREAM, .bevel = 1, .title_grad = 1, .desk_grad = 1,
    .desk_pattern = 0, .bold_title = 0, .flat_geom = 1,   /* v2.92.1 审美 P1-1: 8px 位图伪粗膨胀糊字, 回退非粗保证可读 */
    .bevel_hi = 0xFFFFFFu, .bevel_lo = 0x4B5563u,
    .title_a = 0x1E3A8Au, .title_b = 0x1E3A8Au, .title_fg = 0xFFFFFFu,
    .bar_a = 0x9CA3AFu, .bar_b = 0x9CA3AFu, .bar_hi = 0xFFFFFFu,
    .desk_top = 0x14318Cu, .desk_bot = 0x06101Eu, .desk_pat = 0x1D3C8Cu, .desk_pat2 = 0x163580u,
    .desk_fg = 0xFFFFFFu,
    .task_active = 0x60A5FAu, .task_idle = 0x9CA3AFu,
    .start_a = 0x9CA3AFu, .start_b = 0x9CA3AFu,
    .paper = 0xFFFFFFu,
    .menu_rail_bg = 0x1E3A8Au, .menu_rail_fg = 0xFFFFFFu,
    .menu_sel_bg = 0x60A5FAu, .menu_sel_fg = 0x000000u
};

/* v2.95 小清新深色档：深薄荷炭底 + 薄荷强调色，明暗模式在 Fresh 下同样生效。 */
static const struct style tok_fresh_dark = {
    .fg = 0xD7EDE6u, .bg = 0x14251Fu, .accent = 0x3DB89Du,
    .panel = 0x1D332Bu, .bar = 0x27443Au, .border = 0x3F6B5Du, .line = 0x35594Du,
    .scale = 1, .pad = 0, .border_w = 1,
    .radius = 0, .elevation = 0, .anim_ms = 0,
    .radius4 = { 16, 16, 16, 16 },
    .shadow = { 0, 16, 26, 38, 54, 72 },
    .spacing = 8,
    .font_small = 8, .font_body = 16, .font_title = 24, .font_display = 32,
    .line_h = 18, .radius_hc_zero = 0, .border_w_hc = 2,
    .muted = 0x8FB8ACu, .hover_bg = 0x244037u, .sel_bg = 0x2F6B58u, .sel_fg = 0xEAF7F2u,
    .sidebar_bg = 0x182B24u, .toolbar_bg = 0x1F3830u, .status_bg = 0x1B3029u, .preview_bg = 0x182B24u,
    .icon_dir = 0x57C9AEu, .icon_file = 0x9FC4B9u, .icon_image = 0xEE9C8Au,
    .dot_close = 0xFF8F8Fu, .dot_min = 0xF7C663u, .dot_full = 0x7AD6A2u,
    .flavor = FLAVOR_FRESH, .bevel = 0, .title_grad = 1, .desk_grad = 1,
    .desk_pattern = 1, .bold_title = 0, .flat_geom = 0,
    .bevel_hi = 0xFFFFFFu, .bevel_lo = 0x5E8B80u,
    .title_a = 0x2E5648u, .title_b = 0x24453Au, .title_fg = 0xEAF7F2u,
    .bar_a = 0x2A4E41u, .bar_b = 0x224036u, .bar_hi = 0x3F6B5Du,
    .desk_top = 0x162922u, .desk_bot = 0x10201Bu, .desk_pat = 0x244037u, .desk_pat2 = 0x35594Du,
    .desk_fg = 0xD7EDE6u,
    .task_active = 0x2F6B58u, .task_idle = 0x27443Au,
    .start_a = 0x3D8F77u, .start_b = 0x2F7560u,
    .paper = 0x101D18u,
    .menu_rail_bg = 0x1D332Bu, .menu_rail_fg = 0xD7EDE6u,
    .menu_sel_bg = 0x2F6B58u, .menu_sel_fg = 0xEAF7F2u
};

/* v2.95 上游深色档：深海军蓝底 + 钢蓝标题/任务栏，保留上游 3D 凹凸语汇。 */
static const struct style tok_upstream_dark = {
    .fg = 0xE8EDF5u, .bg = 0x0B1A33u, .accent = 0x4F86C9u,
    .panel = 0x1A2740u, .bar = 0x2C3A55u, .border = 0x000000u, .line = 0x8A93A6u,
    .scale = 1, .pad = 0, .border_w = 1,
    .radius = 0, .elevation = 0, .anim_ms = 0,
    .radius4 = { 0, 0, 0, 0 },
    .shadow = { 0, 0, 0, 0, 0, 0 },
    .spacing = 8,
    .font_small = 8, .font_body = 16, .font_title = 24, .font_display = 32,
    .line_h = 18, .radius_hc_zero = 0, .border_w_hc = 2,
    .muted = 0xAAB4C8u, .hover_bg = 0x26415Fu, .sel_bg = 0x3F689Eu, .sel_fg = 0xFFFFFFu,
    .sidebar_bg = 0x232F47u, .toolbar_bg = 0x232F47u, .status_bg = 0x232F47u, .preview_bg = 0x232F47u,
    .icon_dir = 0x7FB0F0u, .icon_file = 0xC2CBDDu, .icon_image = 0x5BBF7Au,
    .dot_close = 0xE5484Du, .dot_min = 0xF5B400u, .dot_full = 0x30B34Cu,
    .flavor = FLAVOR_UPSTREAM, .bevel = 1, .title_grad = 1, .desk_grad = 1,
    .desk_pattern = 0, .bold_title = 0, .flat_geom = 1,
    .bevel_hi = 0xFFFFFFu, .bevel_lo = 0x4B5563u,
    .title_a = 0x33567Fu, .title_b = 0x274466u, .title_fg = 0xFFFFFFu,
    .bar_a = 0x2E4E74u, .bar_b = 0x1F3856u, .bar_hi = 0x6E93BFu,
    .desk_top = 0x0E2547u, .desk_bot = 0x060F1Eu, .desk_pat = 0x1D3A5Cu, .desk_pat2 = 0x162E4Au,
    .desk_fg = 0xFFFFFFu,
    .task_active = 0x3F689Eu, .task_idle = 0x2C4A6Eu,
    .start_a = 0x4F86C9u, .start_b = 0x3A6AA0u,
    .paper = 0x16223Au,
    .menu_rail_bg = 0x1D3A5Cu, .menu_rail_fg = 0xFFFFFFu,
    .menu_sel_bg = 0x3F689Eu, .menu_sel_fg = 0xFFFFFFu
};

const struct style *gui_token_style(enum gui_token t) {
    switch (t) {
    case TOK_DARK:           return &tok_dark;
    case TOK_LIGHT:          return &tok_light;
    case TOK_HIGH_CONTRAST:  return &tok_hc;
    case TOK_FRESH:          return &tok_fresh;
    case TOK_UPSTREAM:       return &tok_upstream;
    case TOK_FRESH_DARK:     return &tok_fresh_dark;
    case TOK_UPSTREAM_DARK:  return &tok_upstream_dark;
    default:                 return &tok_dark;
    }
}

/* v2.92：个性化主题风格（classic / fresh / upstream）<-> 名称 / 令牌。 */
int gui_probe_skin_override = -1;
/* v2.95：探针明暗档覆盖（>=0 覆盖持久化 scheme；-1 = 关闭，仅取证不落盘）。 */
int gui_probe_light_override = -1;
static const struct style *active_style;   /* 定义在下方（先声明供 gui_flavor 读） */

int gui_flavor(void) {
    return (int)active_style->flavor;
}

const char *gui_flavor_name(int flavor) {
    switch (flavor) {
    case FLAVOR_FRESH:           return "fresh";
    case FLAVOR_UPSTREAM:        return "upstream";
    case FLAVOR_HIGH_CONTRAST:   return "highcontrast";
    default:                     return "classic";
    }
}

int gui_flavor_from_name(const char *s) {
    if (!s) return -1;
    int k = 0;
    while (s[k]) k++;
    /* 小写折叠逐字比对（freestanding 无 strcmp）。 */
    const char *names[FLAVOR_N] = { "classic", "fresh", "upstream", "highcontrast" };
    for (int f = 0; f < FLAVOR_N; f++) {
        int i = 0;
        while (names[f][i] && s[i]) {
            char a = names[f][i], b = s[i];
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) break;
            i++;
        }
        if (names[f][i] == 0 && s[i] == 0) return f;
    }
    return -1;
}

/* v2.92：两色线性插值（t=0 → a，t=256 → b），渐变/预混色共用。 */
uint32_t gui_mix_rgb(uint32_t ca, uint32_t cb, int t) {
    if (t < 0) t = 0;
    if (t > 256) t = 256;
    uint32_t ar = (ca >> 16) & 0xFFu, ag = (ca >> 8) & 0xFFu, ab = ca & 0xFFu;
    uint32_t br = (cb >> 16) & 0xFFu, bg = (cb >> 8) & 0xFFu, bb = cb & 0xFFu;
    uint32_t r = (ar * (uint32_t)(256 - t) + br * (uint32_t)t) >> 8;
    uint32_t g = (ag * (uint32_t)(256 - t) + bg * (uint32_t)t) >> 8;
    uint32_t bl = (ab * (uint32_t)(256 - t) + bb * (uint32_t)t) >> 8;
    return (r << 16) | (g << 8) | bl;
}

enum gui_token gui_flavor_token(int flavor, int light_mode) {
    switch (flavor) {
    case FLAVOR_FRESH:         return light_mode ? TOK_FRESH : TOK_FRESH_DARK;
    case FLAVOR_UPSTREAM:       return light_mode ? TOK_UPSTREAM : TOK_UPSTREAM_DARK;
    case FLAVOR_HIGH_CONTRAST:  return TOK_HIGH_CONTRAST;
    default:                    return light_mode ? TOK_LIGHT : TOK_DARK;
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
