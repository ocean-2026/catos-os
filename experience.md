CatOS[v2.95][经验] 帧级后处理（玻璃模糊/高光）在零损伤静止帧上可以整段跳过：影子缓冲保留上一帧已合成的结果，本帧 dmg_n==0 则跳过采样/模糊/高光，输出逐像素相同，整帧 18ms→0.05ms（median）。判据用 compose 的 frame_static=(dmg_n==0)，损伤帧再全窗重算。
CatOS[v2.95][经验] 主题 token 拆分维度：flavor（classic/fresh/upstream/highcontrast）× 明暗两档各自一张 token 表（tok_fresh_dark/tok_upstream_dark），accent 走「非 HC 主题统一生效」的单独路径；这样新增主题只需加表+卡，不碰绘制代码。
CatOS[v2.95][经验] 整数位图字体的粗体可用「原字形 | 右移 1 位」单行内实现，无需复制行；复制行只对 16px 槽有效，8px 槽会溢出到读取窗口之外。
CatOS[v2.96][经验] 客态 GUI 自动化不必再造输入通道：鼠标走 mouse.c 的 enqueue_event(abs=1,synth=1) 真实环、键盘走 scq[] 平行合成环，焦点/z-order/拖拽状态机/快捷键全部天然复用；截图用 gfx24_getpx 与 window.list 的 block rect 同源坐标
CatOS[v2.96][经验] 编译器北极星目标要按现有约束拆成可验收的分级锚点：freestanding C 小程序 → 标准头最小映射 → 完整 C 语言面/ABI/诊断优化 → C++ 子集（类表/名字空间/模板克隆，先不做异常/RTTI）→ 真实浏览器内核；不要再把「自举固定点/代码池字节数」当唯一硬闸门，池大小只在落客态镜像前复核一次。每阶段都要有可运行样例（源文件 + 期望返回值 + ce_sim 产物字节数），不留空泛描述。
CatOS[v2.96][经验] 评估第三方浏览器 C 依赖的标准动作：先只读克隆官方树，从 meson.build / Dependencies.md / building.md 抽系统库、子项目引脚 revision/hash、C 标准与平台清单；再用 conformance 套件锁基线；然后挑引擎里纯计算/字符串/解析小函数剥离 GLib 后 lifted 对拍（参考值用独立 Python 算，不靠 cc 输出反推）；逐字源文件只用于定位预处理/头文件阻塞，不拿来估语言面完成度。
CatOS[v2.96][经验] 判断浏览器目标里 Rust 边界：先 `find -name '*.rs' -o -name 'Cargo.toml'`。Northstar 树内 0 Rust 文件——HTML/URL 解析走 lexbor(C)、JS 走 QuickJS(C)；Rust HTML/URL 解析器属于旗舰 Nordstjernen 与 Southstar，不在纯 C cc 路线内，别把 Rust 子 crate 算进 cc 的编译范围。
CatOS[v2.96][经验] 给自研内核加语言支持的最小闭环打法：先复用已有的 Linux-ABI ELF 加载器（int 0x80 i386 syscall），不碰内核；用预编译目标的 core/alloc rlib 出 freestanding 静态 ELF，先证 core+一个分配器+一个校验和回显在客态跑通，再按真实上游 crate 的依赖矩阵逐项补 allocator/集合/FFI 桥接。
CatOS[v2.96][经验] no_std 工程的 std→alloc 替换清单：Cow/String/Vec/Box 在 alloc::*；HashMap 用 hashbrown 或 BTreeMap；Hash 用 core::hash；Cell/RefCell 用 core::cell；CString 要么 alloc 实现要么 FFI 改 (ptr,len)；thread_local 在单线程场景先改成普通 static。解析类 Rust crate 通常零 OS 直连，外部效应全经 C 回调，适合作为移植第一批目标。
