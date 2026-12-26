/* shim.asm — 闭环阶段的 C/Rust 运行期桩（stub）。
 *
 * 预编译的 alloc rlib 是按完整 std 工作区编译的，里面引用了几个只有
 * std 才提供的运行期符号；在 no_std + panic=abort 的闭环里这些路径
 * 永远不会真正走到，先以桩满足链接：
 *   - rust_eh_personality / _Unwind_Resume：unwind 路径，abort 模型不触发；
 *   - strlen：C ABI 字符串长度；
 *   - __rust_alloc_error_handler：OOM 钩子（stable 通道无 lang item）；
 *   - __rust_no_alloc_shim_is_unstable_v2：alloc crate 的 std 门控符号。
 *
 * 切到自建/nightly 工具链后，这些桩应被正式实现替换（见 handoff-rust.md）。
 */

    .text

    /* C ABI: int rust_eh_personality(...)  -> 0 */
    .globl rust_eh_personality
    .type  rust_eh_personality, @function
rust_eh_personality:
    xor    %eax, %eax
    ret

    /* C ABI: _Unwind_Resume() — abort 模型下不应到达 */
    .globl _Unwind_Resume
    .type  _Unwind_Resume, @function
_Unwind_Resume:
    ud2

    /* C ABI: size_t strlen(const char *s) — i386 参数在栈上 */
    .globl strlen
    .type  strlen, @function
strlen:
    mov    4(%esp), %ecx
    xor    %eax, %eax
1:
    cmpb   $0, (%ecx, %eax)
    je     2f
    inc    %eax
    jmp    1b
2:
    ret

    /* Rust ABI: __rust_no_alloc_shim_is_unstable_v2() — 空桩 */
    .globl _RNvCs3G7pDRQHpOl_7___rustc35___rust_no_alloc_shim_is_unstable_v2
    .type  _RNvCs3G7pDRQHpOl_7___rustc35___rust_no_alloc_shim_is_unstable_v2, @function
_RNvCs3G7pDRQHpOl_7___rustc35___rust_no_alloc_shim_is_unstable_v2:
    ret

    /* Rust ABI: __rust_alloc_error_handler(Layout) -> ! — OOM 桩，直接 trap */
    .globl _RNvCs3G7pDRQHpOl_7___rustc26___rust_alloc_error_handler
    .type  _RNvCs3G7pDRQHpOl_7___rustc26___rust_alloc_error_handler, @function
_RNvCs3G7pDRQHpOl_7___rustc26___rust_alloc_error_handler:
    ud2
