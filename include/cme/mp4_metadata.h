#ifndef CME_MP4_METADATA_H
#define CME_MP4_METADATA_H

#include "mp4.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cme_mp4_movie cme_mp4_movie;

typedef struct cme_mp4_metadata_options {
    uint32_t struct_size;
    uint32_t max_tracks;
    uint32_t max_nesting_depth;
    uint32_t max_nested_boxes;
    uint64_t max_metadata_bytes;
} cme_mp4_metadata_options;

typedef struct cme_mp4_movie_info {
    uint32_t timescale;
    uint32_t track_count;
    uint32_t flags; /* mvhd FullBox flags (low 24 bits). */
    uint32_t version; /* mvhd FullBox version. */
    uint64_t duration;
} cme_mp4_movie_info;

typedef struct cme_mp4_track_info {
    uint32_t track_id;
    uint32_t handler_type;
    uint32_t track_flags; /* tkhd FullBox flags (low 24 bits). */
    uint32_t track_version; /* tkhd FullBox version. */
    uint32_t media_timescale;
    uint32_t media_version; /* mdhd FullBox version. */
    uint16_t language; /* Raw ISO-639-2/T packed field; the pad bit is validated as zero. */
    uint16_t reserved;
    uint64_t movie_duration; /* tkhd duration in movie timescale units. */
    uint64_t media_duration; /* mdhd duration in media timescale units. */
    uint32_t width_16_16;
    uint32_t height_16_16;
} cme_mp4_track_info;

/* Defaults: 256 tracks, nesting depth 4, 100,000 nested Boxes, 64 MiB moov payload.
 * The moov Box itself is depth zero. Only descent into recognized container Boxes
 * consumes nesting depth; leaf Boxes do not. A null options pointer selects defaults.
 */
CME_API cme_status cme_mp4_movie_open(
    cme_input* input,
    const cme_mp4_box* moov_box,
    const cme_mp4_metadata_options* options,
    cme_mp4_movie** out_movie);
CME_API void cme_mp4_movie_destroy(cme_mp4_movie* movie);
CME_API cme_status cme_mp4_movie_get_info(
    const cme_mp4_movie* movie,
    cme_mp4_movie_info* out_info);
CME_API cme_status cme_mp4_movie_get_track(
    const cme_mp4_movie* movie,
    uint32_t track_index,
    cme_mp4_track_info* out_track);

/* The input is borrowed only during open. It must support seek, tell, and a known
 * size. The original cursor is restored on every return after parsing starts;
 * restoration failure returns IO_ERROR. The movie owns its parsed metadata and
 * never owns or destroys input. Do not perform concurrent cursor operations on
 * the same input during open. If the moov descriptor came from cme_mp4_parser,
 * destroy that parser before calling open to respect its input-borrowing contract.
 */

#ifdef __cplusplus
}
#endif

#endif /* CME_MP4_METADATA_H */
