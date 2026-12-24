#ifndef CATOS_GFX24_H
#define CATOS_GFX24_H

/*
 * gfx24.h -- CatOS 24-bit truecolour drawing API (ABI v2.12).
 *
 * This is the FIRST user-visible drawing surface in CatOS.  Before v2.12
 * the framebuffer was strictly supervisor-only and every back-end painted
 * text cells; `display` used to print "user drawing API : NONE".
 *
 * The LFB is STILL supervisor-only: ring3 page directories copy PDEs 0..15
 * only, so a high BAR0 (0xfd000000 on QEMU) is unreachable from user mode.
 * User programs never receive a framebuffer pointer.  Instead they hand a
 * tightly packed RGB24 buffer (or a rectangle description) to the kernel,
 * which validates the user range with copy_from_user()/validate_uaddr()
 * and performs the writes itself.
 *
 * Pixel order in the LFB is B,G,R (three bytes, no padding, no alpha):
 * pitch = 800 * 3 = 2400 bytes, framebuffer = 1,440,000 bytes.  All public
 * RGB values are 0x00RRGGBB, the same encoding as con_set_style_rgb().
 */
#include <stdint.h>
#include "display.h"

#define GFX24_W         DISP_W
#define GFX24_H         DISP_H
#define GFX24_BPP       24
#define GFX24_PITCH     (GFX24_W * 3)
#define GFX24_FB_BYTES  (GFX24_PITCH * GFX24_H)

/* gfx_info() selectors (also used by CE syscall slot 61).  Unknown
 * selectors return -8 ENOSYS, matching the rest of the info syscalls. */
enum {
    GFX_INFO_ACTIVE = 0,   /* 1 = 24bpp LFB live, 0 = another mode       */
    GFX_INFO_WIDTH,        /* 800                                       */
    GFX_INFO_HEIGHT,       /* 600                                       */
    GFX_INFO_BPP,          /* 24                                        */
    GFX_INFO_PITCH,        /* 2400 bytes between rows                    */
    GFX_INFO_FB_BYTES,     /* 1440000 on Bochs; pitch*600 on SVGA      */
    GFX_INFO_LFB_PHYS,     /* PCI BAR0/1 physical address (supervisor)  */
    /* v2.20 append-only: which device supplies the RGB24 surface. */
    GFX_INFO_BACKEND,      /* 0 = Bochs dispi, 1 = VMware SVGA II      */
    GFX_INFO_HW_BPP,       /* 24 (Bochs) or 32 (SVGA XRGB)             */
    GFX_INFO_STRIDE        /* bytes per pixel: 3 or 4                  */
};

int      gfx24_active(void);
int      gfx24_info(int what);
uint32_t gfx24_lfb_phys(void);

/* All drawing calls clip to the 800x600 surface and are no-ops when the
 * 24bpp back-end is not active.  rgb is 0x00RRGGBB. */
void     gfx24_clear(uint32_t rgb);
void     gfx24_pixel(int x, int y, uint32_t rgb);
void     gfx24_rect(int x, int y, int w, int h, uint32_t rgb);
/* src: w*h*3 tightly packed RGB24 bytes (R,G,B order).  The syscall
 * wrapper copies it into a kernel buffer before calling this. */
void     gfx24_blit(const uint8_t *src, int x, int y, int w, int h);
/* Stride variant: src rows are `src_stride` pixels apart (RGB24, 3B/px),
 * used after the GUI clip stack has trimmed a sub-rectangle out of a larger
 * source bitmap. */
void     gfx24_blit_stride(const uint8_t *src, int x, int y, int w, int h,
                           int src_stride);

/* Kernel-side surface accessors for the block GUI painter.  The LFB stays
 * supervisor-only; these expose the live mapped pointer and layout metrics
 * so the GUI layer pushes pixels through the same channel as gfx24_rect. */
volatile uint8_t *gfx24_lfb_ptr(void);
uint32_t gfx24_pitch(void);
uint8_t  gfx24_stride(void);
void     gfx24_putpx(int x, int y, uint32_t rgb);
/* Read back one live LFB pixel as 0x00RRGGBB (kernel-side coverage blend). */
uint32_t gfx24_getpx(int x, int y);

/* v2.89: persistent software-pointer suppress. on=1 hides the arrow for the
 * boot-animation / hold frames; on=0 restores it on the next frame. No-op on
 * non-vbe24 back-ends. */
void     gfx24_pointer_suppress(int on);

/* Fixed diagnostic picture used by the shell `gfx24` command and by
 * tests/gfx24_regress.py.  Colour blocks + a 256-step gradient prove that
 * all three 8-bit channels really reach VRAM at 24bpp. */
void     gfx24_demo(void);

/* v2.92.7: last graphics-mode failure reason (human readable, ASCII).
 * Valid after a vbe24 enter() failure; used by the desktop entry to print a
 * concrete reason instead of a generic "gui: 进入图形块桌面失败". */
const char *vbe24_last_diag(void);

#endif /* CATOS_GFX24_H */
