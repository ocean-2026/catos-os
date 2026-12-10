# 010 草案（仅在 009 三判据全不成立时使用；不要和 009 同时 apply）

`010-draft-looptop.patch`：在 `pp_expand_line` 循环体首迭代记录 `i / len / c / pp_ident(c)`，回 `main` 打印 `Q i= len= c= id=`。
用途：若 009 显示入口 `out/len/cap` 全正常却零写入，则用 010 判断是不是
① `len` 到了 callee 变 0（循环一次都不进）；② 首字符走的是引号/标识符分支而不是兜底 `pp_putc`。

自检：内置 cc 编译打补丁后的 `cc.c` → `image 207746 bytes, OK`；`git apply --check` clean。
状态：**未跑**（009 先）。
