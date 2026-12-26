/* dom_shim.c -- DOM stub for the lifted css_syntax module (our own code). */
#include "dom.h"

gboolean ns_is_ascii_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r';
}
