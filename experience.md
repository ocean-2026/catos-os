CatOS[v2.95][经验] 帧级后处理（玻璃模糊/高光）在零损伤静止帧上可以整段跳过：影子缓冲保留上一帧已合成的结果，本帧 dmg_n==0 则跳过采样/模糊/高光，输出逐像素相同，整帧 18ms→0.05ms（median）。判据用 compose 的 frame_static=(dmg_n==0)，损伤帧再全窗重算。
CatOS[v2.95][经验] 主题 token 拆分维度：flavor（classic/fresh/upstream/highcontrast）× 明暗两档各自一张 token 表（tok_fresh_dark/tok_upstream_dark），accent 走「非 HC 主题统一生效」的单独路径；这样新增主题只需加表+卡，不碰绘制代码。
CatOS[v2.95][经验] 整数位图字体的粗体可用「原字形 | 右移 1 位」单行内实现，无需复制行；复制行只对 16px 槽有效，8px 槽会溢出到读取窗口之外。
CatOS[v2.96][经验] 客态 GUI 自动化不必再造输入通道：鼠标走 mouse.c 的 enqueue_event(abs=1,synth=1) 真实环、键盘走 scq[] 平行合成环，焦点/z-order/拖拽状态机/快捷键全部天然复用；截图用 gfx24_getpx 与 window.list 的 block rect 同源坐标
