# 官方 185 槽差异台账（K1，2026-12-02）

> 机器可读源：`artifacts/abi-diff/abi-diff.csv`；由 `tools/gen_abi_diff.py` 生成，改表请改脚本/头文件后重跑，不手改 CSV。

- 官方快照：`/home/user/work/catos-next/include/ce.h` @ `fe617f2`，API 2.25，185 槽
- 本项目：`/home/user/work/catos-os/kernel_v25/include/ce_abi.h` @ `d560d04`，native 100 槽（0..99）
- 结论：**直通 33 / shim 33 / 不支持 119**，共 185 行，无“待定”。

## 判定规则

- **直通**：同一槽号、同名、同签名；官方程序只用到这些槽时可原样跑。
- **shim**：能力存在或可由 compat 表包装，但槽号/签名/语义不完全一致；K3 必须显式转调，未实现一律 `-ENOSYS`。
- **不支持**：当前架构下没有二进制兼容路径；图形走 L3 重新编译，用户态驱动走 L4 能力模型。

## shim 清单（K3 的输入）

| 官方槽 | 官方函数 | native 槽 | native 函数 | 说明 |
|---:|---|---:|---|---|
| 33 | `exec` | 46 | `spawn` | spawn+wait；需补 ce_exec_nested 的调用者映像保存，非直接等价 |
| 42 | `mouse_x` | 66 | `mouse_x` | 同签名，槽号 42→66，compat 表转发 |
| 43 | `mouse_y` | 67 | `mouse_y` | 同签名，槽号 43→67，compat 表转发 |
| 44 | `mouse_buttons` | 68 | `mouse_buttons` | 同签名，槽号 44→68，compat 表转发 |
| 63 | `append` | 40 | `file_write` | file_write(path,data,size,mode=append)；需确认 mode 语义 |
| 65 | `reboot` | — | `—` | 原生无 reboot 槽；compat 调内核 cmd_reboot/reboot_now |
| 66 | `sock_open` | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 67 | `sock_connect` | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 68 | `sock_send` | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 69 | `sock_recv` | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 70 | `sock_close` | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 71 | `ticks` | — | `—` | PIT 100Hz；compat 内部读 tick，无需 native 槽 |
| 110 | `fs_rm` | 41 | `file_delete` | file_delete 只删文件；目录/递归需导出 fs_rmdir_force |
| 111 | `fs_cp` | — | `—` | shell 内 static fs_copy_file；需导出成内核 helper |
| 112 | `fs_statfs` | — | `—` | FAT 统计需导出；compat 只读 |
| 113 | `fs_pwd` | — | `—` | fs_pwd() 已有；加一个 ABI shim 即可 |
| 114 | `sys_shell` | — | `—` | shell 捕获路径存在；需在 compat 层包 sys_shell 语义 |
| 128 | `fs_rename` | — | `—` | FAT rename helper 需导出；不能假装已支持 |
| 129 | `fs_ce_kind` | — | `—` | 读 CE01 头判断类型；compat 可只读实现 |
| 148 | `poweroff` | — | `—` | 原生无 poweroff 槽；compat 调内核 acpi_poweroff |
| 150 | `fd_open` | 90 | `fd_open` | 官方无 flags；native 有 flags，shim 传 0 |
| 151 | `fd_close` | 91 | `fd_close` | 同签名，槽号 151→91 |
| 152 | `fd_read` | 92 | `fd_read` | 官方 char*+max，native void*+len；签名转换 |
| 153 | `fd_write` | 93 | `fd_write` | 官方 const char*+len，native const void*+len；签名转换 |
| 155 | `fd_pipe` | 42 | `pipe_create` | 官方 int out[2]；native pipe_create + pipe_* 组合 |
| 156 | `fd_kill` | 35 | `kill` | 官方 pid+sig，native tid；语义需按 pid/tid 映射 |
| 162 | `thread_create` | 86 | `thread_create` | 同签名，槽号 162→86，compat 表转发 |
| 163 | `thread_join` | 88 | `thread_join` | 官方 int，native void*；返回值转换 |
| 175 | `sleep_ticks` | 17 | `delay` | native delay 忙等；语义近似，非睡眠调度 |
| 180 | `stream_open` | 39 | `file_read` | 官方 stream handle；native file_read(offset) 可包 |
| 181 | `stream_size` | 39 | `file_read` | 用 file_read 探测/fsize；需 handle 包 |
| 182 | `stream_read` | 39 | `file_read` | 顺序读需 handle+offset；底层可映射 |
| 183 | `stream_close` | 39 | `file_read` | handle 释放；compat 内部 |

## 不支持分组

| 分组 | 槽数 | 理由 |
|---|---:|---|
| 官方 CDE/gfx | 91 | L3：320×200 内核 CDE 与块化 GUI 语义不可平移；按 `blk_*` 重编译 |
| 用户态驱动 | 19 | L4：`drv_*`/PCI/MMIO/DMA 不向 ring3 开放 |
| 进程/信号/鼠标扩展等 | 9 | 无 COW fork / dup2 / signal handler / 鼠标增量滚轮等 ABI |

## 完整 185 行

| 槽 | 官方函数 | 状态 | native 槽 | native 函数 | 说明 |
|---:|---|---|---:|---|---|
| 0 | `write` | **直通** | — | `write` | 槽 0..32 逐位一致，无需 shim |
| 1 | `putc` | **直通** | 1 | `putc` | 槽 0..32 逐位一致，无需 shim |
| 2 | `cls` | **直通** | 2 | `cls` | 槽 0..32 逐位一致，无需 shim |
| 3 | `readline` | **直通** | 3 | `readline` | 槽 0..32 逐位一致，无需 shim |
| 4 | `time_str` | **直通** | 4 | `time_str` | 槽 0..32 逐位一致，无需 shim |
| 5 | `fs_ready` | **直通** | 5 | `fs_ready` | 槽 0..32 逐位一致，无需 shim |
| 6 | `ls` | **直通** | 6 | `ls` | 槽 0..32 逐位一致，无需 shim |
| 7 | `touch` | **直通** | 7 | `touch` | 槽 0..32 逐位一致，无需 shim |
| 8 | `mkdir` | **直通** | 8 | `mkdir` | 槽 0..32 逐位一致，无需 shim |
| 9 | `cat` | **直通** | 9 | `cat` | 槽 0..32 逐位一致，无需 shim |
| 10 | `save` | **直通** | 10 | `save` | 槽 0..32 逐位一致，无需 shim |
| 11 | `alloc` | **直通** | 11 | `alloc` | 槽 0..32 逐位一致，无需 shim |
| 12 | `free` | **直通** | 12 | `free` | 槽 0..32 逐位一致，无需 shim |
| 13 | `exit` | **直通** | 13 | `exit` | 槽 0..32 逐位一致，无需 shim |
| 14 | `print_int` | **直通** | 14 | `print_int` | 槽 0..32 逐位一致，无需 shim |
| 15 | `print_hex` | **直通** | 15 | `print_hex` | 槽 0..32 逐位一致，无需 shim |
| 16 | `set_fg` | **直通** | 16 | `set_fg` | 槽 0..32 逐位一致，无需 shim |
| 17 | `delay` | **直通** | 17 | `delay` | 槽 0..32 逐位一致，无需 shim |
| 18 | `atoi` | **直通** | 18 | `atoi` | 槽 0..32 逐位一致，无需 shim |
| 19 | `strlen` | **直通** | 19 | `strlen` | 槽 0..32 逐位一致，无需 shim |
| 20 | `strcmp` | **直通** | 20 | `strcmp` | 槽 0..32 逐位一致，无需 shim |
| 21 | `strcpy` | **直通** | 21 | `strcpy` | 槽 0..32 逐位一致，无需 shim |
| 22 | `getch` | **直通** | 22 | `getch` | 槽 0..32 逐位一致，无需 shim |
| 23 | `file_exists` | **直通** | 23 | `file_exists` | 槽 0..32 逐位一致，无需 shim |
| 24 | `fsize` | **直通** | 24 | `fsize` | 槽 0..32 逐位一致，无需 shim |
| 25 | `net_init` | **直通** | 25 | `net_init` | 槽 0..32 逐位一致，无需 shim |
| 26 | `net_up` | **直通** | 26 | `net_up` | 槽 0..32 逐位一致，无需 shim |
| 27 | `http_get` | **直通** | 27 | `http_get` | 槽 0..32 逐位一致，无需 shim |
| 28 | `net_dns` | **直通** | 28 | `net_dns` | 槽 0..32 逐位一致，无需 shim |
| 29 | `net_udp_send` | **直通** | 29 | `net_udp_send` | 槽 0..32 逐位一致，无需 shim |
| 30 | `net_udp_recv` | **直通** | 30 | `net_udp_recv` | 槽 0..32 逐位一致，无需 shim |
| 31 | `net_ping` | **直通** | 31 | `net_ping` | 槽 0..32 逐位一致，无需 shim |
| 32 | `net_ip` | **直通** | 32 | `net_ip` | 槽 0..32 逐位一致，无需 shim |
| 33 | `exec` | **shim** | 46 | `spawn` | spawn+wait；需补 ce_exec_nested 的调用者映像保存，非直接等价 |
| 34 | `gfx_clear` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 35 | `gfx_pixel` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 36 | `gfx_line` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 37 | `gfx_rect` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 38 | `gfx_fill_rect` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 39 | `gfx_circle` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 40 | `gfx_fill_circle` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 41 | `gfx_text` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 42 | `mouse_x` | **shim** | 66 | `mouse_x` | 同签名，槽号 42→66，compat 表转发 |
| 43 | `mouse_y` | **shim** | 67 | `mouse_y` | 同签名，槽号 43→67，compat 表转发 |
| 44 | `mouse_buttons` | **shim** | 68 | `mouse_buttons` | 同签名，槽号 44→68，compat 表转发 |
| 45 | `cde_enter` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 46 | `cde_exit` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 47 | `cde_button` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 48 | `cde_list` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 49 | `cde_list_items` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 50 | `cde_poll_event` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 51 | `cde_redraw` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 52 | `mouse_dx` | **不支持** | — | `—` | native 无鼠标增量/点击边沿/滚轮/速度 ABI |
| 53 | `mouse_dy` | **不支持** | — | `—` | native 无鼠标增量/点击边沿/滚轮/速度 ABI |
| 54 | `mouse_left_clicked` | **不支持** | — | `—` | native 无鼠标增量/点击边沿/滚轮/速度 ABI |
| 55 | `gfx_text_width` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 56 | `gfx_text_height` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 57 | `gfx_hline` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 58 | `gfx_vline` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 59 | `cde_label` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 60 | `cde_checkbox` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 61 | `cde_checked` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 62 | `cde_progress` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 63 | `append` | **shim** | 40 | `file_write` | file_write(path,data,size,mode=append)；需确认 mode 语义 |
| 64 | `random` | **不支持** | — | `—` | native 无 random 槽；不伪造伪随机语义 |
| 65 | `reboot` | **shim** | — | `—` | 原生无 reboot 槽；compat 调内核 cmd_reboot/reboot_now |
| 66 | `sock_open` | **shim** | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 67 | `sock_connect` | **shim** | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 68 | `sock_send` | **shim** | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 69 | `sock_recv` | **shim** | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 70 | `sock_close` | **shim** | — | `—` | 内核有 TCP 栈但无 socket 句柄 ABI；K3 包 fd |
| 71 | `ticks` | **shim** | — | `—` | PIT 100Hz；compat 内部读 tick，无需 native 槽 |
| 72 | `cde_win_create` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 73 | `cde_win_close` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 74 | `cde_win_move` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 75 | `cde_win_focus` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 76 | `cde_win_begin` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 77 | `cde_win_end` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 78 | `cde_win_count` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 79 | `gfx_bitmap` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 80 | `gfx_flush` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 81 | `cde_win_menubar` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 82 | `cde_win_menu_item` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 83 | `cde_win_status` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 84 | `cde_win_button` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 85 | `cde_win_label` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 86 | `cde_win_check` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 87 | `cde_win_radio` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 88 | `cde_win_edit` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 89 | `cde_win_list` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 90 | `cde_win_progress` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 91 | `cde_win_group` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 92 | `cde_win_progress_value` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 93 | `cde_get_text` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 94 | `cde_set_text` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 95 | `cde_focused_widget` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 96 | `cde_win_resize` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 97 | `cde_win_maximize` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 98 | `cde_win_minimize` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 99 | `cde_win_is_maximized` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 100 | `cde_win_is_minimized` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 101 | `cde_desktop_color` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 102 | `cde_desk_icon` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 103 | `cde_start_button` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 104 | `cde_start_clear` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 105 | `cde_start_item` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 106 | `cde_focused_win` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 107 | `cde_list_select` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 108 | `cde_focus_widget` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 109 | `cde_list_scroll` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 110 | `fs_rm` | **shim** | 41 | `file_delete` | file_delete 只删文件；目录/递归需导出 fs_rmdir_force |
| 111 | `fs_cp` | **shim** | — | `—` | shell 内 static fs_copy_file；需导出成内核 helper |
| 112 | `fs_statfs` | **shim** | — | `—` | FAT 统计需导出；compat 只读 |
| 113 | `fs_pwd` | **shim** | — | `—` | fs_pwd() 已有；加一个 ABI shim 即可 |
| 114 | `sys_shell` | **shim** | — | `—` | shell 捕获路径存在；需在 compat 层包 sys_shell 语义 |
| 115 | `mouse_wheel` | **不支持** | — | `—` | native 无鼠标增量/点击边沿/滚轮/速度 ABI |
| 116 | `mouse_set_speed` | **不支持** | — | `—` | native 无鼠标增量/点击边沿/滚轮/速度 ABI |
| 117 | `cde_set_wheel_lines` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 118 | `cde_get_wheel_lines` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 119 | `cde_set_taskbar_fold` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 120 | `cde_get_taskbar_fold` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 121 | `cde_set_desktop_color` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 122 | `cde_get_desktop_color` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 123 | `cde_set_resolution` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 124 | `cde_get_resolution` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 125 | `cde_win_by_index` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 126 | `cde_wins_open_count` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 127 | `cde_set_checked` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 128 | `fs_rename` | **shim** | — | `—` | FAT rename helper 需导出；不能假装已支持 |
| 129 | `fs_ce_kind` | **shim** | — | `—` | 读 CE01 头判断类型；compat 可只读实现 |
| 130 | `cde_popup_start` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 131 | `cde_popup_item` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 132 | `cde_popup_show` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 133 | `cde_popup_close` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 134 | `cde_guest_begin` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 135 | `cde_guest_end` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 136 | `cde_guest_active` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 137 | `cde_guest_pan` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 138 | `cde_win_title` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 139 | `cde_job_start` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 140 | `cde_job_shell` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 141 | `cde_job_read` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 142 | `cde_job_write` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 143 | `cde_job_state` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 144 | `cde_job_exit` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 145 | `cde_job_close` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 146 | `cde_widget_style` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 147 | `cde_set_prompt` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 148 | `poweroff` | **shim** | — | `—` | 原生无 poweroff 槽；compat 调内核 acpi_poweroff |
| 149 | `cde_guest_owns_input` | **不支持** | — | `—` | L3：官方 320×200 内核 CDE 与块化 GUI 语义不可平移；按 blk_* 重编译 |
| 150 | `fd_open` | **shim** | 90 | `fd_open` | 官方无 flags；native 有 flags，shim 传 0 |
| 151 | `fd_close` | **shim** | 91 | `fd_close` | 同签名，槽号 151→91 |
| 152 | `fd_read` | **shim** | 92 | `fd_read` | 官方 char*+max，native void*+len；签名转换 |
| 153 | `fd_write` | **shim** | 93 | `fd_write` | 官方 const char*+len，native const void*+len；签名转换 |
| 154 | `fd_dup2` | **不支持** | — | `—` | native 无 dup2/signal handler 语义 |
| 155 | `fd_pipe` | **shim** | 42 | `pipe_create` | 官方 int out[2]；native pipe_create + pipe_* 组合 |
| 156 | `fd_kill` | **shim** | 35 | `kill` | 官方 pid+sig，native tid；语义需按 pid/tid 映射 |
| 157 | `fd_signal` | **不支持** | — | `—` | native 无 dup2/signal handler 语义 |
| 158 | `fork` | **不支持** | — | `—` | 无 COW fork；spawn 不是 fork，不能等价 |
| 159 | `drv_register` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 160 | `drv_outb` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 161 | `drv_inb` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 162 | `thread_create` | **shim** | 86 | `thread_create` | 同签名，槽号 162→86，compat 表转发 |
| 163 | `thread_join` | **shim** | 88 | `thread_join` | 官方 int，native void*；返回值转换 |
| 164 | `drv_list` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 165 | `drv_info` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 166 | `drv_unregister` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 167 | `drv_out` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 168 | `drv_in` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 169 | `drv_attach` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 170 | `drv_push` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 171 | `drv_pull` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 172 | `drv_irq_claim` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 173 | `drv_irq_poll` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 174 | `drv_irq_release` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 175 | `sleep_ticks` | **shim** | 17 | `delay` | native delay 忙等；语义近似，非睡眠调度 |
| 176 | `pci_conf_read` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 177 | `pci_conf_write` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 178 | `mmio_map` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 179 | `virt_to_phys` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
| 180 | `stream_open` | **shim** | 39 | `file_read` | 官方 stream handle；native file_read(offset) 可包 |
| 181 | `stream_size` | **shim** | 39 | `file_read` | 用 file_read 探测/fsize；需 handle 包 |
| 182 | `stream_read` | **shim** | 39 | `file_read` | 顺序读需 handle+offset；底层可映射 |
| 183 | `stream_close` | **shim** | 39 | `file_read` | handle 释放；compat 内部 |
| 184 | `dma_alloc` | **不支持** | — | `—` | L4：用户态驱动/MMIO/DMA 能力模型不开放 |
