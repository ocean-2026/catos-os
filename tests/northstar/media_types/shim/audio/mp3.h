/* audio/mp3.h -- minimal CatOS-side stub for the lifted media_types module.
 * Our own stand-in; only the prototype media_types.c calls are kept.
 */
#ifndef NS_SHIM_AUDIO_MP3_H
#define NS_SHIM_AUDIO_MP3_H

#include <glib.h>

gboolean ns_mp3_available(void);

#endif
