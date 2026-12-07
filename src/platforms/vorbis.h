/*
 * vorbis.h - the part of stb_vorbis (vorbis.c) that the mixer uses, to
 * stream Ogg Vorbis CD audio tracks.
 */

#ifndef AITD_VORBIS_H
#define AITD_VORBIS_H

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_COMMENTS
#include "platforms/third_party/stb_vorbis.c"
#undef STB_VORBIS_HEADER_ONLY

#endif /* AITD_VORBIS_H */
