/* dom.h -- minimal CatOS-side DOM shim for the lifted css_syntax module.
 * Our own stand-in; only ns_is_ascii_ws is modelled.
 */
#ifndef NS_SHIM_DOM_H
#define NS_SHIM_DOM_H

#include <glib.h>

gboolean ns_is_ascii_ws(char c);

#endif
