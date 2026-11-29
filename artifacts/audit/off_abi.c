#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "ce_abi.h"
#define O(f) printf("%-14s %d\n", #f, (int)offsetof(ce_blk_rec2_t, f))
int main(){ O(base); O(cap_ver); O(alpha); O(alpha_mode); O(elevation);
O(corner_tl); O(corner_tr); O(corner_br); O(corner_bl); O(wrap_lines);
O(ellipsis); O(font_size); O(font_bold); O(font_tabular); O(line_h);
O(anim_ease); O(anim_mask); O(scrollbar); O(scroll_axis); O(border_sides);
O(icon); O(tint_role); O(anim_ms); O(pop_max_h); O(anchor_id); O(pop_prefer);
O(corner_shape); O(pad_); O(img_off); O(icon_sz); O(pad2_);
printf("sizeof=%d\n", (int)sizeof(ce_blk_rec2_t)); return 0; }
