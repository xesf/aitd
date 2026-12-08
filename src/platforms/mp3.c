/*
 * mp3.c - minimp3 (third_party/minimp3.h), the decoder for CD audio
 * tracks in MP3 files, as the GOG release of Alone in the Dark has them.
 * The decoder's own warnings are not ours.
 */

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif

#define MINIMP3_IMPLEMENTATION
#include "platforms/third_party/minimp3.h"
