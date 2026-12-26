//! CatOS Rust 闭环样例 v2（no_std + core + alloc，brk 可增长分配器 + 自由链表）。
//!
//! 在 v1 固定 bump 之上推进：
//!   - R-1：全局分配器接 brk(45) 增长堆，带 first-fit 自由链表回收；
//!          另提供 mmap2(192)/munmap(91) 匿名映射通路并在客态自测一段；
//!   - R-2：alloc::collections::BTreeMap 容器客态插入/查询/折叠校验；
//!   - R-4：样例不引入任何 thread_local（上游 url_rs 那处缓存的替代见报告）。
//!
//! 不依赖 libc / std / 动态库；panic=abort。

#![no_std]
#![no_main]

extern crate alloc;

use alloc::collections::BTreeMap;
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

/* mmap2 需要第 4 参数走 esi，而 LLVM 内联汇编保留 esi 作内部寄存器；
 * 这两个包装改在 shim.asm 里用纯汇编实现（见 catos_mmap_anon/catos_munmap）。 */
extern "C" {
    fn catos_mmap_anon(len: u32) -> u32;
    fn catos_munmap(addr: u32, len: u32) -> i32;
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
/* 最小 libc 内存原语 shim                                              */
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
/* R-1：brk 可增长分配器 + 自由链表                                     */
/* ------------------------------------------------------------------ */

const BLK_ALIGN: usize = 16;

#[repr(C)]
struct Block {
    size: usize,   /* 载荷字节数（不含头） */
    next: *mut Block, /* 自由链表指针（仅空闲时有效） */
}

#[inline(always)]
fn round_up(v: usize, align: usize) -> usize {
    (v + align - 1) & !(align - 1)
}

static mut BRK_CUR: u32 = 0;
static mut FREE: *mut Block = core::ptr::null_mut();

#[inline(always)]
unsafe fn brk_sys(addr: u32) -> u32 {
    syscall3(45, addr, 0, 0) as u32
}

struct BrkAlloc;

unsafe impl alloc::alloc::GlobalAlloc for BrkAlloc {
    unsafe fn alloc(&self, layout: alloc::alloc::Layout) -> *mut u8 {
        let size = layout.size();
        let align = layout.align().max(BLK_ALIGN);
        let need = round_up(core::mem::size_of::<Block>() + size, align);

        /* 1) 自由链表 first-fit */
        let mut prev: *mut Block = core::ptr::null_mut();
        let mut cur = FREE;
        while !cur.is_null() {
            let blk = &*cur;
            if blk.size >= size {
                if prev.is_null() {
                    FREE = blk.next;
                } else {
                    (*prev).next = blk.next;
                }
                return (cur as *mut u8).add(core::mem::size_of::<Block>());
            }
            prev = cur;
            cur = blk.next;
        }

        /* 2) brk 向上增长 */
        if BRK_CUR == 0 {
            BRK_CUR = brk_sys(0);
        }
        let start = round_up(BRK_CUR as usize, align) as u32;
        let new_end = start.checked_add(need as u32).unwrap_or(0);
        if new_end == 0 {
            return core::ptr::null_mut();
        }
        let r = brk_sys(new_end);
        if r < new_end {
            return core::ptr::null_mut(); /* brk 失败（堆上限） */
        }
        BRK_CUR = new_end;
        let blk = start as *mut Block;
        (*blk).size = size;
        (*blk).next = core::ptr::null_mut();
        (blk as *mut u8).add(core::mem::size_of::<Block>())
    }

    unsafe fn dealloc(&self, ptr: *mut u8, _layout: alloc::alloc::Layout) {
        if ptr.is_null() {
            return;
        }
        let blk = (ptr as *mut Block).sub(1);
        (*blk).next = FREE;
        FREE = blk;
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
            self.dealloc(ptr, layout);
        }
        new
    }
}

#[global_allocator]
static ALLOC: BrkAlloc = BrkAlloc;

/* ------------------------------------------------------------------ */
/* mmap2 / munmap 通路自测（匿名映射，独立于分配器）                    */
/* ------------------------------------------------------------------ */

const MAP_PRIVATE: u32 = 0x02;
const MAP_ANON: u32 = 0x20;
const PROT_RW: u32 = 0x3;

unsafe fn mmap_anon(len: u32) -> u32 {
    catos_mmap_anon(len)
}

unsafe fn munmap(addr: u32, len: u32) -> i32 {
    catos_munmap(addr, len)
}

/* ------------------------------------------------------------------ */
/* panic 处理器                                                         */
/* ------------------------------------------------------------------ */

#[panic_handler]
fn panic(_info: &core::panic::PanicInfo) -> ! {
    puts("RUST_PANIC_ABORT\n");
    unsafe {
        syscall3(1, 1, 0, 0);
    }
    loop {}
}

/* ------------------------------------------------------------------ */
/* 入口                                                                 */
/* ------------------------------------------------------------------ */

#[no_mangle]
pub extern "C" fn _start() -> ! {
    puts("RUST_CATOS_BOOT v2 brk-alloc\n");

    /* 1) Vec A：32 字节，累加校验和，随后 drop（释放回自由链表） */
    let mut a: Vec<u8> = Vec::new();
    for i in 0..32u32 {
        a.push((i.wrapping_mul(7).wrapping_add(3)) as u8);
    }
    let mut sum_a: u32 = 0;
    for &b in &a {
        sum_a = sum_a.wrapping_add(b as u32);
    }
    puts("RUST_CATOS_VEC_A len=");
    put_hex(a.len() as u32);
    puts(" sum=0x");
    put_hex(sum_a);
    puts("\n");
    drop(a);

    /* 2) Vec B：扩容到 256 字节（触发多次 realloc 增长 + 旧块回收） */
    let mut b: Vec<u8> = Vec::new();
    for i in 0..256u32 {
        b.push((i.wrapping_mul(13).wrapping_add(5)) as u8);
    }
    let mut sum_b: u32 = 0;
    for &x in &b {
        sum_b = sum_b.wrapping_add(x as u32);
    }
    puts("RUST_CATOS_VEC_B len=");
    put_hex(b.len() as u32);
    puts(" sum=0x");
    put_hex(sum_b);
    puts("\n");

    /* 3) R-2：BTreeMap 插入 16 对，折叠校验 */
    let mut m: BTreeMap<u32, u32> = BTreeMap::new();
    for i in 0..16u32 {
        m.insert(i, i.wrapping_mul(3).wrapping_add(1));
    }
    let mut sum_m: u32 = 0;
    for (k, v) in &m {
        sum_m = sum_m.wrapping_add(k ^ *v);
    }
    let lookup = m.get(&7).copied().unwrap_or(0);
    puts("RUST_CATOS_MAP pairs=");
    put_hex(m.len() as u32);
    puts(" sum=0x");
    put_hex(sum_m);
    puts(" k7=");
    put_hex(lookup);
    puts("\n");
    drop(b);
    drop(m);

    /* 4) mmap2 匿名映射自测：写图案 → 回读校验 → munmap */
    let map_len: u32 = 4096;
    let addr = unsafe { mmap_anon(map_len) };
    let mut sum_mm: u32 = 0;
    if addr != 0 && (addr as i32) > 0 {
        let p = addr as *mut u8;
        unsafe {
            for i in 0..map_len {
                let byte = (i.wrapping_mul(31).wrapping_add(17)) as u8;
                *p.add(i as usize) = byte;
            }
            for i in 0..map_len {
                let expect = (i.wrapping_mul(31).wrapping_add(17)) as u8;
                let got = *p.add(i as usize);
                if got != expect {
                    puts("RUST_CATOS_MMAP_MISMATCH\n");
                    syscall3(1, 2, 0, 0);
                    loop {}
                }
                sum_mm = sum_mm.wrapping_add(got as u32);
            }
            munmap(addr, map_len);
        }
        puts("RUST_CATOS_MMAP sum=0x");
        put_hex(sum_mm);
        puts("\n");
    } else {
        puts("RUST_CATOS_MMAP_FAIL\n");
        unsafe { syscall3(1, 3, 0, 0); }
        loop {}
    }

    puts("RUST_CATOS_DONE\n");
    unsafe {
        syscall3(1, 0, 0, 0);
    }
    loop {}
}
