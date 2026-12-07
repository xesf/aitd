/*
 * vorbis.c - stb_vorbis (third_party/stb_vorbis.c), the decoder for CD
 * audio tracks in Ogg Vorbis files, as the GOG release of Alone in the
 * Dark 3 has them. Only the file reading API is built. The decoder's own
 * warnings are not ours.
 */

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif

/* Open Watcom declares alloca in malloc.h; the decoder looks for it only
 * on the hosts it knows. */
#ifdef __WATCOMC__
#include <malloc.h>
#endif

#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_COMMENTS
#include "platforms/third_party/stb_vorbis.c"
