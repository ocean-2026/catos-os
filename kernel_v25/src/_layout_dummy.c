/* T-2026-12-03-09 regression payload: a minimal extra translation unit.
 *
 * This file exists ONLY to prove the frame allocator is insensitive to the
 * kernel image layout: adding one more tiny .c must not move bitmap /
 * frames_base / frames_count in a way that breaks vprobe `fr`.
 */
static int _layout_dummy_pad[16];

void _layout_dummy_noop(void) {
    _layout_dummy_pad[0] = 1;
}
