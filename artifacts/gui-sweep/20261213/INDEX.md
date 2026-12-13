# CatOS 块化 GUI 全量取样证据包（20261213）

- 镜像：kernel_v25/catos.iso（2026-12-13 16:28 构建，12.7MB，未重建）
- 夹具盘：tests/fixture_disk/installed.img（含 /etc/install.ok，installed-shell 分支）
- 显示后端：-vga vmware（仅 vmware 把 VBE24 LFB 暴露给 monitor screendump）
- 取样口径：每窗一次独立 boot，开窗静置后 monitor screendump 落 PPM→PNG；像素统计为 PIL 唯一色数 / 三通道标准差；串口证据取最后一条命中行。
- 合计：窗口 12 个，成功 12，失败 0。

## 取样时隙记录

| 时隙 | 起止时间 | 分钟数 | 挂窗 |
|---|---|---|---|
| S1 | 2026-12-13 16:40:52 ~ 2026-12-13 16:46:00 | 6.0 | term, files, browser, notepad, image, settings |
| S2 | 2026-12-13 16:49:00 ~ 2026-12-13 16:54:00 | 5.0 | taskmgr, canvas, calc, preview, instwiz, blkgen |

## 窗口总表

| 窗口名 | 入口命令 | 分辨率 | 开窗证据（串口原文） | 截图文件 | 异常观察 | 取样时隙 |
|---|---|---|---|---|---|---|
| term | `gui shot-term` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | TERM:open idx=0 cwd=/ | term.png | 无 | S1 |
| files | `gui files` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | FM:view icon items=20 sel=0 | files.png | 无 | S1 |
| browser | `gui browser` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | BROWSER:open idx=0 | browser.png | 无 | S1 |
| notepad | `gui notepad` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | TBAR:dots root=7 bar=8 close=13 min=11 full=12 bar_h=20 pad_r=4（备线；开窗路径无专用 FOCUS 打点（点击才触发）；证据为标题条 TBAR:dots，帧内状态栏 /notes.txt 复核） | notepad.png | 无 | S1 |
| image | `gui images /samples/desktop.bmp` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | TBAR:dots bar=8 close=13 min=11 full=12 bar_h=20（备线；开窗路径无专用 FOCUS 打点（点击才触发，images.c:370-373）；证据为标题条 TBAR:dots，帧内状态栏 desktop.bmp 64x48 复核） | image.png | 无 | S1 |
| settings | `gui shot-settings` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | GUI:settings-rows root 240,16,800,600 opt 0,0,0,0 opt 0,0,0,0 | settings.png | 无 | S1 |
| taskmgr | `gui taskmgr` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | TM:open nr=1 sel=0 | taskmgr.png | 无 | S2 |
| canvas | `gui canvas` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | TBAR:dots bar=8 close=13 min=11 full=12 bar_h=16（备线；FOCUS:kind=canvas 仅点击触发（canvas.c:633-638）；无命中时退标题条 TBAR:dots 复核） | canvas.png | 无 | S2 |
| calc | `gui calc` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | CALC:result=27 | calc.png | 无 | S2 |
| preview | `gui preview /docs/welcome.md` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | PREVIEW:open kind=txt path=/docs/welcome.md | preview.png | 文本预览复用记事本外壳，标题栏显示 Notepad（preview.c:53 设计如此）；正文为 /docs/welcome.md 渲染内容 | S2 |
| instwiz | `gui installwiz` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | IB:ui-open | instwiz.png | 无 | S2 |
| blkgen | `gui shot-blkgen` | 1280x1024（串口 GFX:mode=1280x1024x32 src=svga） | BLKGEN id=7 x=672 y=280 w=64 h=40 | blkgen.png | 内置片段仅一条工具条（Back/Fwd/Refresh/Stop/addr/Menu，7 块全在 y=280，blkgen.c:219-227），主体区按生成源设计为空；无串口报错 | S2 |

## 枚举追溯（三处交叉枚举）

1. **注册表 k_inst_kinds[]**（kernel_v25/src/gui/registry.c:175-181）：term / files / browser / notepad / image / settings / taskmgr 共 7 条。
2. **gui_shell_cmd() 分派**（kernel_v25/src/gui/chrome.c:7311 APP_* 枚举；7360-7410 词分派；7511-7601 开窗调用）：notepad/canvas/files/images/browser/settings/tm/preview/calc/instwiz + APP_BLKGEN=99（7312）。
3. **桌面图标链**（chrome.c build_desktop_icons 1287-1360；.lnk 分派 1114-1121）：桌面条目来自 /Desktop 卷内文件；/bin/ 伪目标直开 term/files/settings/browser/notepad；txt→记事本、md→浏览器、bmp/ppm→图片查看器。

### 分类与入口备注

- **term**：注册类 INST_KIND_TERM (registry.c:175)；入口 `gui shot-term`；开窗打点 TERM:open（term.c:503）
- **files**：注册类 INST_KIND_FM (registry.c:176)；入口 `gui files`；开窗打点 FM:view（filemgr.c:473）
- **browser**：注册类 INST_KIND_BR (registry.c:177)；入口 `gui browser`；开窗打点 BROWSER:open idx（browser.c:1865 一带）
- **notepad**：注册类 INST_KIND_NP (registry.c:178)；入口 `gui notepad`；开窗路径无专用 FOCUS 打点（点击才触发）；证据为标题条 TBAR:dots，帧内状态栏 /notes.txt 复核
- **image**：注册类 INST_KIND_IM (registry.c:179, 注册名 image, CLI 词 images)；入口 `gui images /samples/desktop.bmp`；开窗路径无专用 FOCUS 打点（点击才触发，images.c:370-373）；证据为标题条 TBAR:dots，帧内状态栏 desktop.bmp 64x48 复核
- **settings**：注册类 INST_KIND_SET (registry.c:180)；入口 `gui shot-settings`；开窗打点 GUI:settings-rows（chrome.c:7607）
- **taskmgr**：注册类 INST_KIND_TM (registry.c:181)；入口 `gui taskmgr`；开窗打点 TM:open（taskmgr.c:373）
- **canvas**：非注册内置页 APP_CANVAS (chrome.c:7311, 7402, 7515)；入口 `gui canvas`；FOCUS:kind=canvas 仅点击触发（canvas.c:633-638）；无命中时退标题条 TBAR:dots 复核
- **calc**：非注册内置页 APP_CALC (chrome.c:7311, 7409, 7599)；入口 `gui calc`；开窗后按键 23+4= 求值，打点 CALC:result=（calc.c:193）
- **preview**：非注册内置页 APP_PREVIEW (chrome.c:7311, 7408, 7600)；入口 `gui preview /docs/welcome.md`；开窗打点 PREVIEW:open（preview.c:47）
- **instwiz**：非注册内置页 APP_INSTWIZ (chrome.c:7311, 7407, 7597)；入口 `gui installwiz`；开窗打点 IB:ui-open（instwiz.c:423）
- **blkgen**：非注册内置页 APP_BLKGEN=99 (chrome.c:7312, 7410, 7601)；入口 `gui shot-blkgen`；开窗打点 BLKGEN id=（blkgen.c:243）
