/* mse.h -- minimal CatOS-side stub for the lifted media_types module.
 * Our own stand-in; only the prototype media_types.c calls are kept.
 */
#ifndef NS_SHIM_MSE_H
#define NS_SHIM_MSE_H

#include <glib.h>

gboolean ns_mse_type_supported(const char *type);

#endif
