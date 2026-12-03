/* T-2026-12-03-09 second regression canary.
 *
 * A second extra translation unit, registered at the END of the build source
 * list.  Together with _layout_dummy.c it proves the frame allocator / paging
 * metadata cluster no longer moves into the remapped ring3 arena when new
 * translation units are added anywhere in the link order.
 */
static int _layout_dummy2_pad[32];

void _layout_dummy2_noop(void) {
    _layout_dummy2_pad[0] = 2;
}
