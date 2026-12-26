CatOS[v2.95][经验] 帧级后处理（玻璃模糊/高光）在零损伤静止帧上可以整段跳过：影子缓冲保留上一帧已合成的结果，本帧 dmg_n==0 则跳过采样/模糊/高光，输出逐像素相同，整帧 18ms→0.05ms（median）。判据用 compose 的 frame_static=(dmg_n==0)，损伤帧再全窗重算。
CatOS[v2.95][经验] 主题 token 拆分维度：flavor（classic/fresh/upstream/highcontrast）× 明暗两档各自一张 token 表（tok_fresh_dark/tok_upstream_dark），accent 走「非 HC 主题统一生效」的单独路径；这样新增主题只需加表+卡，不碰绘制代码。
CatOS[v2.95][经验] 整数位图字体的粗体可用「原字形 | 右移 1 位」单行内实现，无需复制行；复制行只对 16px 槽有效，8px 槽会溢出到读取窗口之外。
CatOS[v2.96][经验] 给自研内核加语言支持的最小闭环打法：先复用已有的 Linux-ABI ELF 加载器（int 0x80 i386 syscall），不碰内核；用预编译目标的 core/alloc rlib 出 freestanding 静态 ELF，先证 core+一个分配器+一个校验和回显在客态跑通，再按真实上游 crate 的依赖矩阵逐项补 allocator/集合/FFI 桥接。
CatOS[v2.96][经验] no_std 工程的 std→alloc 替换清单：Cow/String/Vec/Box 在 alloc::*；HashMap 用 hashbrown 或 BTreeMap；Hash 用 core::hash；Cell/RefCell 用 core::cell；CString 要么 alloc 实现要么 FFI 改 (ptr,len)；thread_local 在单线程场景先改成普通 static。解析类 Rust crate 通常零 OS 直连，外部效应全经 C 回调，适合作为移植第一批目标。
CatOS[v2.97][经验] no_std 可增长分配器最小形态：全局 GlobalAlloc 用 brk(45) 向上 bump，块头 16B 对齐存 size+next 指针；free-list first-fit 回收，dealloc 直接入链，realloc 扩容走新块拷旧块释放。Vec 多次 push 的 realloc 增长与旧块回收能被这条自由链表覆盖，客态用两段不同步进序列的向量 + 校验和折叠即可闭环验证。
CatOS[v2.97][经验] 上游 Rust 解析 crate 分批移植验证法：先挑无 HashMap/无 String 的纯算法子集（实体表+charref、percent 编解码），`--emit=obj` 出 i686 对象后用 nm/readelf 列 UND 符号，按「可由现有 alloc/core rlib 消解 / 需 shim 补 / 真 std 缺口」三类归类；子集只需补 `extern crate alloc` 与 alloc use，算法不动。这样在不接 FFI 回调前就能先确认 core+alloc 形状够不够。
CatOS[v2.97][经验] 链接期瘦身优先级：rustc 端 function-sections 不稳定选项在 stable 上不可用；ld 端 `--gc-sections --strip-all` 对 rlib 拉入的未引用 CGU 裁剪效果显著（本轮整包从 1.12MiB 降到 21KiB），ELF 上限压力主要靠链接器侧解决。
