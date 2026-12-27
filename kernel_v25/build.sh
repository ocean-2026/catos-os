#!/bin/sh
# build.sh - build CatOS on Windows MinGW (no make required)
#
#   sh build.sh          -> build/kernel.bin + catos.iso
#   sh build.sh kernel   -> build/kernel.bin only
#   sh build.sh iso      -> kernel.bin + catos.iso
#   sh build.sh disk     -> apps + catos_disk.img (pre-populated /bin,
#                           the decoupled app source; kernel image is
#                           only the embedded fallback)
#
# ISO: built by build/patch_work_iso.py, which appends kernel.bin to the
# proven GRUB template build/catos_work.iso (El Torito no-emulation boot).
#
# Run the result with:
#   qemu-system-i386 -kernel build/kernel.bin -m 256
#   qemu-system-i386 -cdrom catos.iso -m 256 -hda catos_disk.img
set -e

CC=gcc
LD=ld
OBJCOPY=objcopy
NM=nm
# -fleading-underscore: the asm files (cpu.s/boot.s) export/import symbols
# with a leading '_' (MinGW convention); on GNU/Linux gcc does not add it
# by default, so we ask gcc to match the asm exactly.
# -U_WIN32/-U_WIN64: 让 uECC 的 platform-specific.inc 不走 Windows CryptoAPI 分支。
# 运行期 RNG 由 tls.c 的 uECC_set_rng() 注入；若编译进 CryptGenRandom，PE 会多出
# .idata 导入段，objcopy -O binary 便从 0x400 扁平化而非 .text 的 0x1000000，
# 结果 kernel.bin 开头不再是 multiboot magic（GRUB 报 no multiboot header）。
CFLAGS="-m32 -ffreestanding -fno-pic -fno-stack-protector -fno-stack-check -fleading-underscore -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-3dnow -mno-80387 -Wall -O2 -std=c99 -Iinclude -DuECC_WORD_SIZE=4 -U_WIN32 -U_WIN64"

# Bench build (BENCH=1): compiles perf.c / bench_*.c as real modules and
# enables the `bench` shell command.  Production builds compile the same
# three files, but the shell entry point is #ifdef'd out (bench/PERF_SPEC.md).
if [ "${BENCH:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_BENCH"
    echo "== bench build: -DCATOS_BENCH =="
fi

# Crash-injection build (CRASH_INJECT=1): compiles the serial breadcrumbs
# that count real ata_write completions for tests/crash_inject.py.  Release
# builds leave this off; the breadcrumbs are #ifdef'd out and the reliability
# barriers / WAL do not depend on them.
if [ "${CRASH_INJECT:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_CRASH_INJECT"
    echo "== crash-inject build: -DCATOS_CRASH_INJECT =="
fi

# 测试根注入（仅测试构建）：把 tests/tls/gen_test_chain.py 生成的测试根当额外可信
# 锚点，用来在客态构造「受信根 + 主机名不符」的 SAN 负例与 P-384 正例。
# 发布构建必须不设该变量 —— 缺省行为与 115 内置根完全一致。
if [ -n "${CATOS_TLS_TEST_ROOT:-}" ]; then
    CFLAGS="$CFLAGS -DCATOS_TLS_TEST_ROOT -I$CATOS_TLS_TEST_ROOT"
    echo "== test-root build: CATOS_TLS_TEST_ROOT=$CATOS_TLS_TEST_ROOT =="
fi

# 验收构建（GFX_MODE=800x600）：把首选图形模式钉死，用于同源双分辨率跑门禁。
case "${GFX_MODE:-}" in
  800x600)  CFLAGS="$CFLAGS -DCATOS_FORCE_W=800 -DCATOS_FORCE_H=600"
            echo "== gfx build: GFX_MODE=800x600 ==" ;;
  1024x768) CFLAGS="$CFLAGS -DCATOS_FORCE_W=1024 -DCATOS_FORCE_H=768"
            echo "== gfx build: GFX_MODE=1024x768 ==" ;;
  1280x1024) CFLAGS="$CFLAGS -DCATOS_FORCE_W=1280 -DCATOS_FORCE_H=1024"
            echo "== gfx build: GFX_MODE=1280x1024 ==" ;;
esac

# 桌面自启动（GUI_AUTOSTART=1）：盘内无 /etc/autostart 时开机进块桌面。
# 默认 0：门禁 / 探针镜像必须停在 shell prompt，不能被自动进桌面冻掉。
if [ "${GUI_AUTOSTART:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DGUI_AUTOSTART=1"
    echo "== autostart build: GUI_AUTOSTART=1 =="
fi

# 自测构建（REPRO=1）：编译期设置窗开/关/重开复现入口（BUG-B T-2026-12-12-07）。
# 宏默认不纳入正式构建；REPRO_ROUNDS 控制轮次（默认 3）。
if [ "${REPRO:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DSETTINGS_REPRO=1 -DSETTINGS_REPRO_ROUNDS=${REPRO_ROUNDS:-3}"
    echo "== repro build: -DSETTINGS_REPRO=1 rounds=${REPRO_ROUNDS:-3} =="
fi

# 设置窗崩溃压力序列（SETTINGS_STRESS=1）：idle 里连续 开/改尺寸/滚动/关。
# 与 GUI_AUTOSTART=1 搭配由宿主跑 10 分钟，串口判死（T-2026-12-12-07）。
if [ "${SETTINGS_STRESS:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DSETTINGS_STRESS=1"
    echo "== stress build: -DSETTINGS_STRESS=1 =="
fi

# 探针镜像（FM_PROBE=1 / CATOS_FM_PROBE=1）：autostart 跳过阻塞 shell 的 `gui`
# 桌面命令，便于宿主机向 shell 注入文件管理器探针；宏未定义时行为与主线一致。
if [ "${CATOS_FM_PROBE:-0}" = "1" ] || [ "${FM_PROBE:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_FM_PROBE"
    echo "== probe build: CATOS_FM_PROBE=1 =="
fi

# PF:KS 协作帧 ksp 只打印守卫（diag，默认关）。诊断构建 PF_KSP_GUARD=1 开启：
# schedule_to 协作支校验 next->ksp 的 RA/saved ebp 区间，不符打 PF:KS 行。
if [ "${PF_KSP_GUARD:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_PF_KSP_GUARD=1"
    echo "== PF:KS guard build: -DCATOS_PF_KSP_GUARD=1 =="
fi

# RX_TRACE=1: Links plain-HTTP fd/socket syscall breadcrumbs (v298-links-http2).
# Diagnostic only; release builds leave this off and the #if CATOS_RX_TRACE lines
# in task.c compile out.
if [ "${RX_TRACE:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_RX_TRACE=1"
    echo "== rx trace build: -DCATOS_RX_TRACE=1 =="
fi

# PF A/B 路径二分开关（默认关；仅诊断短路，不动产品主线逻辑）。
# PF_AB_MOUSE=1: con_mouse_poll 入口直接 return；PF_AB_DIRTY=1: menu_paint_sel 内 mark_dirty 调用短路。
if [ "${PF_AB_MOUSE:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_PF_AB_MOUSE=1"
    echo "== A/B: mouse poll shorted =="
fi
if [ "${PF_AB_DIRTY:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_PF_AB_DIRTY=1"
    echo "== A/B: mark_dirty call shorted =="
fi
# PF_AB_MOUSE_LOOP=1: con_mouse_poll 入口/观测保留，事件一到即 return，不进 dispatch。
if [ "${PF_AB_MOUSE_LOOP:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_PF_AB_MOUSE_LOOP=1"
    echo "== A/B: mouse event loop dispatch shorted =="
fi
# PF_AB_PASTE=1: 中键粘贴 paste_hook 一路短路，其余 poll 逻辑保留。
if [ "${PF_AB_PASTE:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_PF_AB_PASTE=1"
    echo "== A/B: middle-button paste shorted =="
fi
# PF_AB_SEL=1: 左键选区与拖拽重绘短路，其余 poll 逻辑保留。
if [ "${PF_AB_SEL:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_PF_AB_SEL=1"
    echo "== A/B: left-selection/drag repaint shorted =="
fi
# PF_RAG=1: 返回地址守卫只打印（diag，默认关）。
if [ "${PF_RAG:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_PF_RAG=1"
    echo "== PF:RAG return-address guard on =="
fi

# install-line 预览模式（PREVIEW=1）：安装介质镜像默认只读——界面可浏览、
# 控件可点，但保存/改设置/装应用/建用户全部拦截。默认 0，门禁镜像保持可写。
if [ "${PREVIEW:-0}" = "1" ]; then
    CFLAGS="$CFLAGS -DCATOS_PREVIEW_DEFAULT=1"
    echo "== preview build: PREVIEW=1 (read-only session by default) =="
fi

# 镜像指纹：BUILD_TAG 注入 CATOS_BUILD_TAG，boot 早期串口首行 `ISO:<tag>` 区分
# 探针/分辨率版本；默认分支可不带标签（内核回退 iso-unknown）。
if [ -n "${BUILD_TAG:-}" ]; then
    CFLAGS="$CFLAGS -DCATOS_BUILD_TAG=\"${BUILD_TAG}\""
    echo "== build tag: ${BUILD_TAG} =="
fi

# find a working python (needed for the built-in ISO generator and for
# embedding the CE apps into the kernel image)
PY=""
if [ -n "$PYTHON" ] && command -v "$PYTHON" >/dev/null 2>&1; then
    PY="$PYTHON"
fi
if [ -z "$PY" ] && [ -x /d/Tools/Python312/python.exe ]; then
    PY=/d/Tools/Python312/python.exe
fi
if [ -z "$PY" ]; then
    for c in python3 py python; do
        if command -v "$c" >/dev/null 2>&1; then PY="$c"; break; fi
    done
fi

mkdir -p build

build_apps() {
echo "== building CE apps (extapp) =="
# 'cc' is the self-hosting C compiler.  It was NOT in this list until
# now, which is why extapp/bin/cc.ce had been a stale artifact since
# ae0ee2d: the source changed but the image was never rebuilt, so the
# shipped compiler bore no reproducible relation to the source tree.
# Single source of truth: build/apps.list is also read by
# build/gen_builtin.py, so an app added here is automatically embedded.
APPS=""
while IFS= read -r line; do
    case "$line" in ''|\#*) continue ;; esac
    APPS="$APPS $line"
done < build/apps.list
for app in $APPS; do
    sh extapp/build_ce.sh $app.c
done

# node.c lives outside extapp/ (kernel_v25/node/), and its .ce has always
# been kept next to the source, so build it into ../node (the second
# argument to build_ce.sh selects the output directory).
echo "== building CE apps (node) =="
sh extapp/build_ce.sh ../node/node.c ../node
}

build_disk() {
    if [ -z "$PY" ]; then
        echo "ERROR: no python found for mkdisk.py" >&2
        exit 1
    fi
    # install-line: the disk is bootable by itself now.  mkboot.py
    # assembles stage1/stage2 and fails the build if their size bounds or
    # the FAT32 layout constants (PART_START/RESERVED/NUM_FATS/ROOT_CLUS/
    # 0x0C) diverge from src/fat.c fat_mkfs().  mkdisk.py then writes
    # stage1 into MBR bytes 0..445 (partition table + 0x55AA preserved),
    # stage2 into reserved LBA 9..32, and the kernel as /boot/KERNEL.BIN.
    "$PY" build/mkboot.py || exit 1
    if [ -f build/kernel.bin ]; then
        "$PY" build/mkdisk.py -o catos_disk.img -m 64 \
            --stage1 build/stage1.bin --stage2 build/stage2.bin \
            --kernel build/kernel.bin || exit 1
    else
        echo "WARNING: build/kernel.bin missing; stage1 will have no kernel to load" >&2
        "$PY" build/mkdisk.py -o catos_disk.img -m 64 \
            --stage1 build/stage1.bin --stage2 build/stage2.bin || exit 1
    fi
    echo "OK -> catos_disk.img (boot with: -hda catos_disk.img)"
}

# NIGHT-P4: packaged apps are compiled from build/pkg.list and wrapped
# into .catpkg containers by tools/mkpkg.py.  They are deliberately NOT
# in apps.list, so they never land in /bin until the guest runs
# `pkg install <name>`.
build_packages() {
echo "== building P4 packages (extapp/pkg/*.catpkg) =="
mkdir -p extapp/pkg
while IFS='|' read -r pname pver pdesc pfile pcmd; do
    case "$pname" in ''|\#*) continue ;; esac
    # build_ce.sh cd's into extapp/ itself, so the source is <cmd>.c there.
    sh extapp/build_ce.sh "$pcmd.c" bin
    "$PY" tools/mkpkg.py "extapp/bin/$pcmd.ce" "extapp/pkg/$pfile" \
        --name "$pname" --version "$pver" --cmd "$pcmd" --desc "$pdesc"
done < build/pkg.list
}

# Stage 2A: CSO1 fixed-base shared objects.  Each library is linked at a
# fixed VA inside USER_LIB_BASE..USER_LIB_END; build_so.sh pins the linker
# base and mkso.py wraps the CSO1 header + export table.  These land in
# extapp/bin and are embedded to /bin by gen_builtin.py below.
build_shared_libs() {
echo "== building CSO2 shared objects (extapp) =="
sh extapp/build_so.sh libmath.c bin 0x2700000 \
    add=lib_add,sub=lib_sub,mul=lib_mul,gcd=lib_gcd,version=lib_version,hello=lib_hello,combo=lib_combo,seed=lib_seed,dispatch=lib_dispatch
# Synthetic R_386_RELATIVE(8) probe lib: build the PIC .so, then hand-insert
# one RELATIVE rela entry targeting rel8_slot (see build/mkrel8.py).
sh extapp/build_so.sh rel8.c bin 0x2710000 val=rel8_val
SLOT=$("$NM" extapp/build/rel8.so.elf | awk '/ D rel8_slot$/{print $1; exit}')
[ -z "$SLOT" ] && { echo "ERROR: rel8_slot not found"; exit 1; }
"$PY" extapp/build/mkrel8.py extapp/bin/rel8.so extapp/bin/rel8.so "0x$SLOT"
}

# Every target consumes the CE images that gen_builtin.py / mkdisk.py
# embed, so build them before ANY of those run.  Previously only the
# "disk" target did this: after adding an app, `build.sh iso` either died
# with "missing extapp/bin/<app>.ce" or silently embedded a stale image
# left over from an older build.  Rebuilding all apps costs a few seconds
# and keeps build/apps.list a genuine single source of truth.
build_apps
build_packages
build_shared_libs

# L3 MVP (B4/L3 整系统自举原型): in-tree host assembler + CE01 packager
# produce extapp/bin/l3hello.ce, which gen_builtin.py embeds at /bin.
# Host stage only; self-hosting port is a later milestone.  See
# docs/developer/93-设计规格/kernel/L3原型-2026-12-19.md.
sh ../tools/l3/build_l3.sh || echo "WARNING: L3 l3hello.ce build skipped"

# early dispatch: the disk target packages extapp/bin into a FAT32 image
# and does NOT need the kernel compile below.
case "$1" in
    disk) build_disk; exit 0 ;;
esac

# install-line: assemble the disk boot chain first (gen_builtin embeds the
# stage1/stage2 blobs for the runtime installer), then re-check that the
# FAT32 layout constants still match src/fat.c fat_mkfs() byte for byte.
if [ -n "$PY" ]; then
    echo "== building disk boot chain (stage1/stage2) =="
    "$PY" build/mkboot.py || exit 1
fi

echo "== generating built-in app blobs =="
if [ -n "$PY" ]; then
    "$PY" tools/gen_ascii_font.py >/dev/null 2>&1 || echo "WARNING: gen_ascii_font.py failed" >&2
    "$PY" tools/gen_samples.py || { echo "ERROR: gen_samples.py failed" >&2; exit 1; }
    "$PY" build/gen_builtin.py
else
    echo "ERROR: no python found for gen_builtin.py" >&2
    exit 1
fi

echo "== compiling boot.s =="
$CC -m32 -c boot/boot.s -o build/boot.o
echo "== compiling cpu.s =="
$CC -m32 -c src/cpu.s -o build/cpu.o

for src in src/usb_uhci.c src/kernel.c src/boot_mode.c src/bootdev.c src/ro_mode.c src/install.c src/paging.c src/vga.c src/_layout_dummy.c src/render.c src/render_font.c src/be_text.c src/be_gfx.c src/be_vbe.c src/be_vbe24.c src/svga.c src/stubs.c src/ime.c src/keyboard.c src/keys_table.c src/mouse.c src/clip.c src/pager.c src/rtc.c src/shell.c src/fs.c src/ata.c src/ahci.c src/fat.c src/part.c src/ce.c src/net.c src/netstack.c src/builtin_apps.c src/intr.c src/vma.c src/task.c src/hw.c src/hwprobe.c src/nvme.c src/snd.c src/diag.c src/serial_log.c src/user.c src/lang.c src/cdeconf.c src/cfg.c src/hive.c src/hivecmd.c src/palette.c src/power.c src/acpi.c src/smp.c src/posix.c src/posix_proc.c src/sec.c src/initstate.c src/bootscan.c src/tui.c src/dash.c src/e1000.c src/es1371.c src/ac97.c src/hda.c src/cs4231a.c src/opl2.c src/crypto.c src/ssh.c src/tls.c src/tls_p384.c src/tls_aes.c src/tls_roots.c src/perf.c src/bench_light.c src/bench_heavy.c src/gui/btable.c src/gui/tree.c src/gui/desc.c src/gui/layout.c src/gui/paint.c src/gui/compose.c src/gui/input.c src/gui/tokens.c src/gui/chrome.c src/gui/notepad.c src/gui/calc.c src/gui/canvas.c src/gui/filemgr.c src/gui/images.c src/gui/browser.c src/gui/taskmgr.c src/gui/instwiz.c src/gui/preview.c src/gui/inputbox.c src/gui/settings.c src/gui/term.c src/gui/cvchan.c src/gui/sak.c src/gui/decl.c src/gui/blkgen.c src/gui/textlayout.c src/gui/font8.c src/gui/icons.c src/gui/svg.c src/gui/sb.c src/gui/registry.c src/gui/cua.c src/gui/agentd.c src/gui/lnk.c src/gui/titlebar.c src/gui/shadows.c src/gui/anim.c src/gui/bootui.c src/gui/popover.c src/gui/render_surf.c src/gui/glass.c src/gui/cap2probe.c src/gui/cap2p_render.c src/gui/cap2p_text.c src/gui/cap2p_interact.c src/gui/cap2p_ce.c src/third_party/tiny-aes/aes.c src/third_party/uecc/uECC.c src/fpu.c src/dl.c src/fcache.c src/kvheap.c src/lock.c src/locale.c src/inflate.c src/png.c src/_layout_dummy2.c; do

    obj="build/$(basename $src .c).o"
    echo "== compiling $src =="
    $CC $CFLAGS -c $src -o $obj
done

# Two-pass fixed point (T-2026-12-04-02).  bsod.c #includes src/symtab.inc,
# which is generated from a linked PE.  A single pass embeds addresses from a
# provisional PE whose bsod .rodata is empty, shifting every later symbol, so
# the table points at the wrong functions.  The object list below is the
# single source for every link line; the provisional build only swaps
# bsod.o for bsod.prov.o, one-for-one.
#
#   Pass 1: empty-table bsod.prov.o -> provisional PE -> table v1 ->
#           bsod.o(v1) -> intermediate L1 (final section layout).
#   Pass 2: table v2 regenerated from L1 (same entry count, corrected
#           addresses) -> recompile bsod.o(v2) -> final L2 = build/kernel.pe.
# v1/v2 have the same size, so L1 and L2 share one layout and v2 stays valid.
KERNEL_OBJS="build/boot.o build/cpu.o build/user.o build/task.o build/usb_uhci.o build/kernel.o build/boot_mode.o build/bootdev.o build/ro_mode.o build/install.o build/paging.o build/fat.o build/vga.o build/_layout_dummy.o build/render.o build/render_font.o build/be_text.o build/be_gfx.o build/be_vbe.o build/be_vbe24.o build/svga.o build/stubs.o build/ime.o build/keyboard.o build/keys_table.o build/mouse.o build/clip.o build/pager.o build/rtc.o build/shell.o build/fs.o build/ata.o build/ahci.o build/part.o build/ce.o build/net.o build/netstack.o build/builtin_apps.o build/intr.o build/vma.o build/hw.o build/hwprobe.o build/nvme.o build/snd.o build/diag.o build/bsod.o build/serial_log.o build/lang.o build/cdeconf.o build/cfg.o build/hive.o build/hivecmd.o build/palette.o build/power.o build/acpi.o build/smp.o build/posix.o build/posix_proc.o build/sec.o build/initstate.o build/bootscan.o build/tui.o build/dash.o build/e1000.o build/es1371.o build/ac97.o build/hda.o build/cs4231a.o build/opl2.o build/crypto.o build/ssh.o build/tls.o build/tls_p384.o build/tls_aes.o build/tls_roots.o build/perf.o build/bench_light.o build/bench_heavy.o build/btable.o build/tree.o build/desc.o build/layout.o build/paint.o build/compose.o build/input.o build/tokens.o build/chrome.o build/notepad.o build/calc.o build/canvas.o build/filemgr.o build/images.o build/browser.o build/taskmgr.o build/instwiz.o build/preview.o build/inputbox.o build/settings.o build/term.o build/cvchan.o build/sak.o build/decl.o build/blkgen.o build/textlayout.o build/font8.o build/icons.o build/svg.o build/sb.o build/registry.o build/cua.o build/agentd.o build/lnk.o build/titlebar.o build/shadows.o build/anim.o build/bootui.o build/popover.o build/render_surf.o build/glass.o build/cap2probe.o build/cap2p_render.o build/cap2p_text.o build/cap2p_interact.o build/cap2p_ce.o build/aes.o build/uECC.o build/fpu.o build/dl.o build/fcache.o build/kvheap.o build/lock.o build/locale.o build/inflate.o build/png.o build/_layout_dummy2.o"


cat > src/symtab.inc <<'EOF'
/* stub: empty table for the provisional-link throwaway bsod object */
#include <stdint.h>
typedef struct { uint32_t addr; const char *name; } sym_t;
static const sym_t g_symtab[] = {};
static const unsigned g_symtab_n = 0;
EOF
echo "== compiling provisional bsod object =="
$CC $CFLAGS -c src/bsod.c -o build/bsod.prov.o

if [ -n "$PY" ]; then
    PROV_OBJS=$(printf '%s' "$KERNEL_OBJS" | sed 's#build/bsod.o#build/bsod.prov.o#')
    echo "== pass 1: provisional link =="
    $LD -m i386pe -T pe.ld --no-insert-timestamp \
        -o build/kernel.prov.pe $PROV_OBJS
    echo "== generating symbol table v1 =="
    NM=$NM "$PY" tools/gen_symtab.py build/kernel.prov.pe src/symtab.inc
    echo "== compiling bsod.c (table v1) =="
    $CC $CFLAGS -c src/bsod.c -o build/bsod.o
    echo "== pass 1: intermediate link L1 =="
    $LD -m i386pe -T pe.ld --no-insert-timestamp \
        -o build/kernel.L1.pe $KERNEL_OBJS

    echo "== generating symbol table v2 from L1 =="
    NM=$NM "$PY" tools/gen_symtab.py build/kernel.L1.pe src/symtab.inc
    echo "== recompiling bsod.c (table v2) =="
    $CC $CFLAGS -c src/bsod.c -o build/bsod.o
else
    cat > src/symtab.inc <<'EOF'
/* stub: no symbols (python unavailable at build time) */
#include <stdint.h>
typedef struct { uint32_t addr; const char *name; } sym_t;
static const sym_t g_symtab[] = {};
static const unsigned g_symtab_n = 0;
EOF
    echo "== compiling src/bsod.c =="
    $CC $CFLAGS -c src/bsod.c -o build/bsod.o
fi
rm -f build/bsod.prov.o

echo "== linking (PE/COFF) =="
# NOTE: ld warns "section below image base" because our segments sit at
# 0x100000 (the i386 kernel load address) while PE's default image base
# is 0x400000.  Harmless: we only objcopy the flat image below.
# Do NOT add --image-base 0x100000: it makes objcopy emit a 1 MB zero
# gap at the start of kernel.bin, which breaks the multiboot image.
$LD -m i386pe -T pe.ld --no-insert-timestamp -o build/kernel.pe \
    $KERNEL_OBJS
echo "== extracting flat binary =="
$OBJCOPY -O binary build/kernel.pe build/kernel.bin
# Two-pass fixed-point assertions (T-2026-12-04-02): L1 and the final L2
# must share one symbol layout, and every embedded table address must
# resolve in the final PE.  Intermediate PEs are independent files and are
# removed below; check_link_layout / gates read only build/kernel.pe.
if [ -n "$PY" ]; then
    "$PY" tools/check_symtab_fixedpoint.py --convergence build/kernel.L1.pe build/kernel.pe
    "$PY" tools/check_symtab_fixedpoint.py --inc build/kernel.pe src/symtab.inc
fi
rm -f build/kernel.prov.pe build/kernel.L1.pe
# NOTE: the bss is zero-filled into the flat file on purpose.  Truncating
# it at _load_end (letting the loader's [load_end, bss_end) fill do the
# zeroing) breaks on GRUB 2.06's iso9660+a.out-kludge path: the first
# timer interrupt returns with a smashed frame (observed EIP=1) - the
# loader does not honor the kludge fill for flat binaries.  Cost: the ISO
# carries ~4.6 MiB of zeros; correctness wins.
echo "OK -> build/kernel.bin"

# #D11 layout guardrail: flag kernel static tables that land inside the ring3
# arena window [0x2000000, 0x2800000).  Local build is non-fatal (the B'
# supervisor mirror in paging.c keeps them reachable on a caller CR3); CI /
# regression runs the same checker with --strict and treats a risk as a
# failure.
if [ -n "$PY" ]; then
    "$PY" tools/check_link_layout.py build/kernel.pe || \
        echo "[link] layout checker reported risks (non-fatal local build)"
fi

build_iso() {
    echo "== building catos.iso =="
    # patch_work_iso.py appends kernel.bin to the proven bootable GRUB
    # template build/catos_work.iso.
    if [ -n "$PY" ]; then
        echo "using patch_work_iso.py (proven GRUB template)"
        "$PY" build/patch_work_iso.py
    else
        echo "ERROR: no python found. Set PYTHON=/path/to/python.exe or install python." >&2
        exit 1
    fi
    echo "OK -> catos.iso"
}

case "$1" in
    kernel) : ;;
    iso)     build_iso ;;
    *)       build_iso ;;
esac
