/*
 * cdimage.h - game data and CD audio read from a BIN/CUE disc image.
 *
 * The CUE sheet lists the tracks; the BIN files hold raw 2352 byte
 * sectors (or 2048 byte data sectors). The data track carries an
 * ISO 9660 file system with the game files, and audio tracks are 16 bit
 * 44.1 kHz stereo samples.
 */

#ifndef AITD_CDIMAGE_H
#define AITD_CDIMAGE_H

#include <stddef.h>

#include "aitd.h"

/* Opens a CUE sheet and indexes the file system of its first data track.
 * Returns 1 on success. Files found in the image are copied on first use
 * into `cache_dir` (the data folder), laid out as in the game folder on
 * the disc. */
int cdimage_open(const char *cue_path, const char *cache_dir);
void cdimage_close(void);
int cdimage_is_open(void);

/* Copies `name` (a path relative to the game folder on the disc, any
 * case, '/' separated) into the cache and writes its path to `out`.
 * Returns 1 when the disc has the file. */
int cdimage_resolve(const char *name, char *out, size_t out_size);

/* A file of the game folder on the disc, read into memory without
 * copying it out (malloc'd; the caller frees). NULL when it is missing. */
void *cdimage_read_file(const char *name, u32 *size);

/* Copies every file of the game folder into the cache, as the game's
 * installer would. Returns the number of files copied. */
int cdimage_extract_all(void);

/* Audio track `track` (1 based, as on the disc) as 16 bit stereo samples
 * at 44.1 kHz. Returns a malloc'd buffer the caller frees, or NULL when
 * the track is missing, not audio, or an Ogg Vorbis or MP3 file.
 * `frames` receives the frame count. */
short *cdimage_read_audio(int track, u32 *frames);

/* Where audio track `track` lies, for reading it a piece at a time: the
 * file, the byte offset of its first sample and its length in stereo
 * frames. `big_endian` is set for MOTOROLA files. A track that is an Ogg
 * Vorbis or MP3 file has offset 0 and 0 frames: decode the whole file.
 * Returns 0 when the track is missing or not audio. */
int cdimage_audio_location(int track, char *path, size_t path_size, long *offset,
                           u32 *frames, int *big_endian);

#endif /* AITD_CDIMAGE_H */
