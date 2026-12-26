/* dom_shim.c -- DOM / media-backend stub implementations for the lifted
 * media_types module (our own code, not upstream).  Concatenated ahead of
 * the lifted upstream .c in the combined TU.
 */
#include "dom.h"
#include <glib.h>

int ns_node_is_tag(const ns_node *n, ns_tag tag)
{
    return n != 0 && n->kind == NS_NODE_ELEMENT && n->tag == tag;
}

const char *ns_element_get_attr(const ns_node *el, const char *name)
{
    if (!el || !name) return 0;
    if (name[0] == 's' && name[1] == 'r' && name[2] == 'c' && name[3] == 0)
        return el->attr_src;
    if (name[0] == 't' && name[1] == 'y' && name[2] == 'p' &&
        name[3] == 'e' && name[4] == 0)
        return el->attr_type;
    return 0;
}

/* Backend stubs: the host CE has no real MP3/MSE stack, so both report
 * unavailable.  Kept in sync with shim/audio/mp3.h and shim/mse.h. */
gboolean ns_mp3_available(void)
{
    return 0;
}

gboolean ns_mse_type_supported(const char *type)
{
    (void)type;
    return 0;
}
