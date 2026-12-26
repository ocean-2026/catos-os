//! CatOS 最小 Rust 闭环样例（no_std + core + alloc，bump allocator）。
//!
//! 目标：在 CatOS 的 ELF32 i386 Linux-ABI 加载器下启动，
//!   1. 证明 core 可用：直接写串口/控制台（int 0x80 write）；
//!   2. 证明 alloc 可用：bump 分配器上跑一个 Vec<u8>，算校验和回显；
//!   3. 退出走 int 0x80 exit。
//!
//! 不依赖任何 libc / std / 动态库；panic=abort，panic 处理器直接退出。

#![no_std]
#![no_main]

extern crate alloc;

use alloc::vec::Vec;

/* ------------------------------------------------------------------ */
/* 原始 syscall：Linux i386 ABI，int 0x80                              */
/* ------------------------------------------------------------------ */

#[inline(always)]
unsafe fn syscall3(nr: u32, a: u32, b: u32, c: u32) -> i32 {
    let ret: i32;
    core::arch::asm!(
        "int 0x80",
        inout("eax") nr => ret,
        in("ebx") a,
        in("ecx") b,
        in("edx") c,
        options(nostack, preserves_flags)
    );
    ret
}

#[inline(always)]
fn catos_write(fd: u32, buf: &[u8]) {
    unsafe {
        syscall3(4, fd, buf.as_ptr() as u32, buf.len() as u32);
    }
}

fn puts(s: &str) {
    catos_write(1, s.as_bytes());
}

fn put_hex(mut v: u32) {
    const HEX: &[u8; 16] = b"0123456789abcdef";
    let mut buf = [0u8; 8];
    let mut n = 0;
    if v == 0 {
        puts("0");
        return;
    }
    while v > 0 {
        buf[n] = HEX[(v & 0xF) as usize];
        v >>= 4;
        n += 1;
    }
    while n > 0 {
        n -= 1;
        catos_write(1, &buf[n..n + 1]);
    }
}

/* ------------------------------------------------------------------ */
/* 最小 libc 内存原语 shim：core/alloc 内部按 C ABI 期望这些符号          */
/* （不接 musl libc，闭环阶段由本文件直接提供）。                          */
/* ------------------------------------------------------------------ */

#[no_mangle]
pub unsafe extern "C" fn memcpy(dst: *mut u8, src: *const u8, n: usize) -> *mut u8 {
    let mut i = 0;
    while i < n {
        *dst.add(i) = *src.add(i);
        i += 1;
    }
    dst
}

#[no_mangle]
pub unsafe extern "C" fn memmove(dst: *mut u8, src: *const u8, n: usize) -> *mut u8 {
    if src < dst {
        let mut i = n;
        while i > 0 {
            i -= 1;
            *dst.add(i) = *src.add(i);
        }
    } else {
        let mut i = 0;
        while i < n {
            *dst.add(i) = *src.add(i);
            i += 1;
        }
    }
    dst
}

#[no_mangle]
pub unsafe extern "C" fn memset(dst: *mut u8, c: i32, n: usize) -> *mut u8 {
    let byte = c as u8;
    let mut i = 0;
    while i < n {
        *dst.add(i) = byte;
        i += 1;
    }
    dst
}

#[no_mangle]
pub unsafe extern "C" fn memcmp(a: *const u8, b: *const u8, n: usize) -> i32 {
    let mut i = 0;
    while i < n {
        let x = *a.add(i);
        let y = *b.add(i);
        if x != y {
            return x as i32 - y as i32;
        }
        i += 1;
    }
    0
}

#[no_mangle]
pub unsafe extern "C" fn bcmp(a: *const u8, b: *const u8, n: usize) -> i32 {
    memcmp(a, b, n)
}

/* ------------------------------------------------------------------ */
/* Bump 分配器（静态 BSS 堆，无 brk/mmap）                              */
/* ------------------------------------------------------------------ */

const HEAP_SIZE: usize = 64 * 1024;

static mut HEAP: [u8; HEAP_SIZE] = [0u8; HEAP_SIZE];
static mut HEAP_OFF: usize = 0;

struct Bump;

unsafe impl alloc::alloc::GlobalAlloc for Bump {
    unsafe fn alloc(&self, layout: alloc::alloc::Layout) -> *mut u8 {
        let align = layout.align();
        let size = layout.size();
        let off = HEAP_OFF;
        let aligned = (off + align - 1) & !(align - 1);
        if aligned + size > HEAP_SIZE {
            return core::ptr::null_mut();
        }
        HEAP_OFF = aligned + size;
        HEAP.as_mut_ptr().add(aligned)
    }

    unsafe fn dealloc(&self, _ptr: *mut u8, _layout: alloc::alloc::Layout) {
        /* bump：不回收；闭环阶段够用 */
    }

    unsafe fn alloc_zeroed(&self, layout: alloc::alloc::Layout) -> *mut u8 {
        let p = self.alloc(layout);
        if !p.is_null() {
            core::ptr::write_bytes(p, 0, layout.size());
        }
        p
    }

    unsafe fn realloc(
        &self,
        ptr: *mut u8,
        layout: alloc::alloc::Layout,
        new_size: usize,
    ) -> *mut u8 {
        if new_size <= layout.size() {
            return ptr;
        }
        let new = self.alloc(alloc::alloc::Layout::from_size_align(new_size, layout.align()).unwrap());
        if !new.is_null() {
            core::ptr::copy_nonoverlapping(ptr, new, layout.size());
        }
        new
    }
}

#[global_allocator]
static ALLOC: Bump = Bump;

/* ------------------------------------------------------------------ */
/* panic / alloc 错误处理：abort 路线，直接 exit(1)                     */
/* ------------------------------------------------------------------ */

#[panic_handler]
fn panic(_info: &core::panic::PanicInfo) -> ! {
    puts("RUST_PANIC_ABORT\n");
    unsafe {
        syscall3(1, 1, 0, 0);
    }
    loop {}
}

/* 注：stable 通道没有 #[alloc_error_handler]；OOM 时 allocator 返回空指针，
 * 后续 Vec 操作会触发 panic，由上面的 panic 处理器 exit(1)。
 * 待切到 nightly / 自建工具链后再补正式 alloc 错误钩子。 */

/* ------------------------------------------------------------------ */
/* 入口：loader 跳到 _start，不返回                                    */
/* ------------------------------------------------------------------ */

#[no_mangle]
pub extern "C" fn _start() -> ! {
    puts("RUST_CATOS_BOOT core=ok\n");

    /* alloc 闭环：Vec 上放 32 个字节，算累加校验和 */
    let mut v: Vec<u8> = Vec::new();
    for i in 0..32u32 {
        v.push((i.wrapping_mul(7).wrapping_add(3)) as u8);
    }
    let mut sum: u32 = 0;
    for &b in &v {
        sum = sum.wrapping_add(b as u32);
    }

    puts("RUST_CATOS_HEAP_OK len=");
    put_hex(v.len() as u32);
    puts(" sum=0x");
    put_hex(sum);
    puts("\n");

    /* 完整性校验：前 8 字节回显 */
    puts("RUST_CATOS_BYTES ");
    for i in 0..8 {
        put_hex(v[i] as u32);
        puts(" ");
    }
    puts("\n");

    puts("RUST_CATOS_DONE\n");
    unsafe {
        syscall3(1, 0, 0, 0);
    }
    loop {}
}
