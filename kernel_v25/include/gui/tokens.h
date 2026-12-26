#ifndef CATOS_GUI_TOKENS_H
#define CATOS_GUI_TOKENS_H

/*
 * tokens.h -- 块化 GUI 样式令牌（规格 §6）。
 *
 * v1 砍项：圆角 / 阴影 / 半透明 / 变换动画。下列字段保留在结构里，
 * 但实现必须是「无效果」：radius 恒 0（直角）、elevation 恒 0（无阴影）、
 * anim_ms 恒 0（无动画）。不许在绘制路径里假承诺这些效果。
 */
#include <stdint.h>

struct style {
    uint32_t fg, bg, accent;   /* 0x00RRGGBB；块级显式色，0 = 未显式指定 */
    uint32_t panel;            /* 应用块底色（区别于桌面 bg） */
    uint32_t bar;              /* 标题栏 / 任务栏 / 菜单底色 */
    uint32_t border;           /* 块描边色 */
    uint32_t line;             /* 分隔线色 */
    /* 语义角色：非 0 表示该色跟随活动令牌的对应角色，不把具体 RGB
     * 烧进块；主题切换时整树重解析，无需清除固化色。 */
    uint8_t  role_fg, role_bg, role_accent;
    uint8_t  scale;            /* 字缩放 1 / 2 */
    uint8_t  pad;              /* 令牌级 padding（v1 未参与布局，保留） */
    uint8_t  border_w;         /* 0 / 1 / 2 */
    /* ---- v1 预留字段，实现无效果 ---- */
    uint8_t  radius;           /* v1: 恒 0，直角 */
    uint8_t  elevation;        /* v1: 恒 0，无阴影 */
    uint16_t anim_ms;          /* v1: 恒 0，无动画 */
    /* ---- 桌面外观档位（calm 模式消费；app 模式下不生效） ---- */
    uint8_t  corner_radius;    /* 0 = 按块尺寸走阶梯；>0 固定角档 px */
    uint8_t  corner_mode;      /* 0 继承模式 / 1 强制直角 / 2 强制圆角 */
    /* ---- cap2：几何/阴影/字体进令牌（三主题各自取值；HC 自动降级） ----
     * radius[] 缺省角档 TL TR BR BL；shadow[0..5] 各 elevation 档强度；
     * spacing 为 8pt 栅格基数；font_* 为四档字高；line_h 是默认行高。 */
    uint8_t  radius4[4];       /* 缺省角档 TL TR BR BL（文档里的 radius[4]，避开旧 radius 单值）；HC 恒 0 */
    uint8_t  shadow[6];        /* 0..5 档；0=无阴影；HC 全 0（用 1px 边框替代） */
    uint8_t  spacing;
    uint8_t  font_small;       /* 8 */
    uint8_t  font_body;        /* 16 */
    uint8_t  font_title;       /* 24 */
    uint8_t  font_display;     /* 32 */
    uint8_t  line_h;           /* 16 字高默认行高 */
    uint8_t  radius_hc_zero;   /* 1 = 本主题强制直角（HC） */
    uint8_t  border_w_hc;      /* HC 下描边宽度（2） */

    /* ---- 2026-12-09 UI-G2：组件语义色（append-only，三主题各自取值） ----
     * 资源管理器 / 通用控件共用；绘制路径禁止再写字面量 RGB。
     * 只新增字段，不改既有字段名/语义（既有调用方零回归）。 */
    uint32_t muted;            /* 次级文字 / 说明文字 */
    uint32_t hover_bg;         /* hover 行/项底 */
    uint32_t sel_bg;           /* 选中底 */
    uint32_t sel_fg;           /* 选中文字 */
    uint32_t sidebar_bg;       /* 侧边栏底 */
    uint32_t toolbar_bg;       /* 工具栏底 */
    uint32_t status_bg;        /* 状态栏底 */
    uint32_t preview_bg;       /* 预览栏底 */
    uint32_t icon_dir;         /* 目录图标色 */
    uint32_t icon_file;        /* 普通文件图标色 */
    uint32_t icon_image;       /* 图片/媒体图标色 */
    uint32_t dot_close;        /* 标题条圆点：关闭（mac 品牌色，取值不变） */
    uint32_t dot_min;          /* 标题条圆点：最小化 */
    uint32_t dot_full;         /* 标题条圆点：全屏 */

    /* ---- v2.92 个性化主题风格（append-only；classic / fresh / upstream） ----
     * 原本主题：全部取既有口径，新增字段为中性默认（零像素漂移）。
     * 小清新：薄荷奶油配色 + 标题条/任务栏/壁纸渐变 + 壁纸图案 + 更大圆角。
     * 上游：复刻上游经典灰蓝窗格（3D 凹凸边、蓝渐标题条、方块按钮、纯色白纸面）。 */
    uint8_t  flavor;           /* enum gui_flavor */
    uint8_t  bevel;            /* 1 = 经典 3D 凸凹边框（上游） */
    uint8_t  title_grad;       /* 1 = 标题条纵向渐变 title_a → title_b */
    uint8_t  desk_grad;        /* 1 = 桌面纵向渐变 desk_top → desk_bot */
    uint8_t  desk_pattern;     /* 1 = 小清新壁纸图案 */
    uint8_t  bold_title;       /* 1 = 标题条文字加粗（上游） */
    uint8_t  flat_geom;        /* 1 = 全界面强制直角（上游） */
    uint8_t  _fl_pad;
    uint32_t bevel_hi;         /* 3D 边框高光（上/左） */
    uint32_t bevel_lo;         /* 3D 边框阴影（下/右） */
    uint32_t title_a, title_b, title_fg;   /* 标题条渐变起止 + 文字色 */
    uint32_t bar_a, bar_b, bar_hi;         /* 任务栏渐变起止 + 顶部高光线 */
    uint32_t desk_top, desk_bot, desk_pat, desk_pat2;  /* 壁纸渐变 + 图案主/辅色 */
    uint32_t desk_fg;          /* 桌面图标标签 / 任务栏文字色 */
    uint32_t task_active, task_idle;       /* 任务钮：活动 / 空闲 底色 */
    uint32_t start_a, start_b;             /* Start 按钮渐变 */
    uint32_t paper;            /* 内容纸面（记事本/终端正文） */
    uint32_t menu_rail_bg, menu_rail_fg;   /* 开始菜单右栏（上游蓝底白字） */
    uint32_t menu_sel_bg, menu_sel_fg;     /* 开始菜单选中行 */
};

/* 个性化主题风格档（v2.92）：设置→个性化 三项。 */
enum gui_flavor {
    FLAVOR_CLASSIC = 0,        /* 原本的主题 */
    FLAVOR_FRESH,              /* 小清新 */
    FLAVOR_UPSTREAM,           /* 上游主题 */
    FLAVOR_HIGH_CONTRAST,      /* 高对比度 */
    FLAVOR_N
};

enum gui_token {
    TOK_DARK = 0,
    TOK_LIGHT,
    TOK_HIGH_CONTRAST,
    TOK_FRESH,                 /* v2.92 append-only：小清新 */
    TOK_UPSTREAM,              /* v2.92 append-only：上游主题 */
    TOK_FRESH_DARK,            /* v2.95：小清新深色档 */
    TOK_UPSTREAM_DARK,         /* v2.95：上游深色档 */
    TOK_NTOK
};

/* v2.92 个性化主题 API。 */
int          gui_flavor(void);                         /* 活动主题风格 enum gui_flavor */
const char  *gui_flavor_name(int flavor);              /* classic / fresh / upstream */
int          gui_flavor_from_name(const char *s);      /* -1 = 未知 */
enum gui_token gui_flavor_token(int flavor, int light_mode); /* 风格 → 令牌 */

/* 探针专用：>=0 时覆盖持久化 skin（仅取证，不落盘；-1 = 关闭）。 */
extern int gui_probe_skin_override;
extern int gui_probe_light_override;

/* 两色线性插值（t=0 → a，t=256 → b）。 */
uint32_t gui_mix_rgb(uint32_t a, uint32_t b, int t);

/* v2.83 需求 8：桌面直属子块默认形状档（desk_default）。窗口 / 菜单 / 桌面条目
 * 在未显式声明 corner_radius 时取这一套；显式声明仍优先。
 * shape_mode: 0 = 直角（corner_mode=1 强制直角）/ 1 = 圆润（2 强制圆角）/
 *             2 = 智能吸附（2 + 邻边 ≤ snap_px 的角落贴边降为 0）。 */
typedef struct {
    uint8_t corner_radius;     /* 0 = 按块尺寸走阶梯（等价旧行为） */
    uint8_t corner_mode;       /* 0 继承 / 1 强制直角 / 2 强制圆角 */
    uint8_t radius4[4];        /* TL TR BR BL */
    uint8_t border_w;
    uint8_t elevation;
    uint8_t shape_mode;        /* 选择器口径，见上 */
    uint8_t snap_on;           /* 智能吸附开关（默认 1） */
    uint8_t snap_px;           /* 吸附阈值 px（默认 8） */
} gui_desk_default_t;

const gui_desk_default_t *gui_desk_default(void);
void  gui_desk_set_shape(uint8_t mode);      /* 0/1/2，持久化由调用方负责 */
void  gui_desk_set_snap(int on, int px);
uint8_t gui_desk_shape_mode(void);
int   gui_desk_snap_on(void);
int   gui_desk_snap_px(void);

/* 语义着色角色：块按角色跟随活动令牌，而不是固化当时的 RGB。 */
enum gui_role {
    ROLE_NONE = 0,
    ROLE_FG,
    ROLE_BG,
    ROLE_PANEL,
    ROLE_BAR,
    ROLE_ACCENT,
    ROLE_BORDER,
    ROLE_LINE,
    /* v2.92 append-only：主题风格扩展角色。 */
    ROLE_TITLE,                /* 标题条底（渐变/纯色） */
    ROLE_TITLE_FG,             /* 标题条文字 */
    ROLE_TASKBAR,              /* 任务栏底（渐变） */
    ROLE_DESK_FG,              /* 桌面图标标签 / 任务栏文字 */
    ROLE_PAPER,                /* 正文纸面 */
    ROLE_START,                /* Start 按钮底 */
    ROLE_MUTED                 /* v2.92.1 次要说明文字（审美 P1-2: 达 AA 对比度） */
};

/* 内置应用图标槽位（append-only，16×16 单色字形，icons.c ICON_GLYPH）。
 * 0..11 为通用符号；12 起为 shell 内置 GUI 应用专用，菜单/任务栏/桌面快捷方式
 * 三处复用同一套字形索引。 */
enum gui_app_icon {
    ICON_APP_NOTEPAD = 12,
    ICON_APP_FILES,
    ICON_APP_BROWSER,
    ICON_APP_TERM,
    ICON_APP_CALC,
    ICON_APP_TASKMGR,
    ICON_APP_CANVAS,
    ICON_APP_INSTALLER,
    /* 图片复用通用画框字形 9；设置复用通用齿轮字形 2，直接在应用表内映射。 */
    ICON_APP_MAX
};

const struct style *gui_token_style(enum gui_token t);
const struct style *gui_active_style(void);
enum gui_token gui_active_token(void);
void      gui_set_token(enum gui_token t);
/* I2: 运行期 accent 覆盖（未调用时仍用静态令牌常量）。 */
void      gui_token_set_accent(uint32_t rgb);
int       gui_token_accent(uint32_t *rgb);

#endif /* CATOS_GUI_TOKENS_H */
