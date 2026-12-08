#ifndef CME_MP4_FRAGMENT_H
#define CME_MP4_FRAGMENT_H

#include "mp4_demux.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cme_mp4_fragment_init cme_mp4_fragment_init;
typedef struct cme_mp4_fragment cme_mp4_fragment;

typedef struct cme_mp4_fragment_options {
    uint32_t struct_size;
    uint32_t max_tracks;                 /* Default: 256. */
    uint32_t max_track_fragments;        /* Default: 256 per Movie Fragment. */
    uint32_t max_samples_per_track;      /* Default: 1,000,000. */
    uint32_t max_total_samples;           /* Default: 2,000,000. */
    uint32_t max_top_level_boxes;         /* Default: 100,000. */
    uint32_t max_nested_boxes;            /* Default: 100,000. */
    uint64_t max_init_segment_size;       /* Default: 64 MiB. */
    uint64_t max_media_segment_size;     /* Default: 256 MiB. */
    uint64_t max_sample_size;             /* Default: 64 MiB. */
} cme_mp4_fragment_options;

typedef struct cme_mp4_fragment_init_info {
    cme_mp4_movie_info movie;
    uint32_t compatible_brand_count;
    uint32_t compatible_brands[32];
} cme_mp4_fragment_init_info;

typedef struct cme_mp4_fragment_track_info {
    uint32_t track_id;
    uint32_t handler_type;
    uint32_t media_timescale;
    uint32_t sample_description_count;
    uint32_t default_sample_description_index;
    uint32_t default_sample_duration;
    uint32_t default_sample_size;
    uint32_t default_sample_flags;
} cme_mp4_fragment_track_info;

typedef struct cme_mp4_fragment_info {
    uint32_t sequence_number;
    uint32_t track_fragment_count;
    uint32_t mdat_count;
    uint64_t sample_count;
    uint64_t moof_offset;
} cme_mp4_fragment_info;

typedef struct cme_mp4_track_fragment_info {
    uint32_t track_index; /* Zero-based index in the associated initialization segment. */
    uint32_t track_id;
    uint32_t sample_count;
    uint32_t sample_description_index; /* One-based stsd/trex index. */
    uint64_t base_decode_time; /* Raw tfdt value in media-timescale units. */
} cme_mp4_track_fragment_info;

typedef struct cme_mp4_fragment_sample_info {
    uint64_t offset;             /* Absolute byte offset in the supplied media segment. */
    uint64_t size;
    int64_t dts;                 /* Media-timescale units. */
    int64_t pts;                 /* Media-timescale units; includes signed/unsigned trun CTO. */
    uint32_t duration;           /* Media-timescale units. */
    uint32_t sample_flags;        /* Raw ISO BMFF sample flags. */
    uint32_t sample_description_index; /* One-based. */
} cme_mp4_fragment_sample_info;

/*
 * M3-C fMP4 subset.
 *
 * Initialization input must contain one compatible ftyp followed by one moov
 * with at least one trak and mvex/trex defaults. Track Sample Tables must be
 * empty. All data references used by Sample Entries must be local/self-contained.
 * Edit Lists are not interpreted in this milestone.
 *
 * A media segment contains one moof and one or more following mdat Boxes, with
 * an optional preceding styp. It must use movie-fragment-relative addressing:
 * the first trun in each traf has data_offset_present, and either every traf has
 * default-base-is-moof or the moof has exactly one traf without an explicit
 * base_data_offset. Explicit base_data_offset and external media data are rejected.
 * Every trun sample must map completely into one mdat payload range.
 *
 * Open calls borrow Input only while parsing, restore its cursor on every return,
 * and retain parsed metadata/sample offsets but not Input. read_packet requires
 * the same unmodified Input used for fragment_open, checks its size, and restores
 * its cursor. Handles are not safe for concurrent Input operations.
 *
 * The parser does not decode media, parse codec configuration payloads, apply
 * edit lists, infer duration, or manage HLS EXT-X-MAP; callers pass the matching
 * initialization object explicitly for each media segment.
 */
CME_API cme_status cme_mp4_fragment_init_open(
    cme_input* input,
    const cme_mp4_fragment_options* options,
    cme_mp4_fragment_init** out_init);
CME_API void cme_mp4_fragment_init_destroy(cme_mp4_fragment_init* init);
CME_API cme_status cme_mp4_fragment_init_get_info(
    const cme_mp4_fragment_init* init,
    cme_mp4_fragment_init_info* out_info);
CME_API cme_status cme_mp4_fragment_init_get_track_count(
    const cme_mp4_fragment_init* init,
    uint32_t* out_count);
CME_API cme_status cme_mp4_fragment_init_get_track(
    const cme_mp4_fragment_init* init,
    uint32_t track_index,
    cme_mp4_fragment_track_info* out_track);

CME_API cme_status cme_mp4_fragment_open(
    cme_input* input,
    const cme_mp4_fragment_init* init,
    const cme_mp4_fragment_options* options,
    cme_mp4_fragment** out_fragment);
CME_API void cme_mp4_fragment_destroy(cme_mp4_fragment* fragment);
CME_API cme_status cme_mp4_fragment_get_info(
    const cme_mp4_fragment* fragment,
    cme_mp4_fragment_info* out_info);
CME_API cme_status cme_mp4_fragment_get_track_fragment_count(
    const cme_mp4_fragment* fragment,
    uint32_t* out_count);
CME_API cme_status cme_mp4_fragment_get_track_fragment(
    const cme_mp4_fragment* fragment,
    uint32_t track_fragment_index,
    cme_mp4_track_fragment_info* out_track_fragment);
CME_API cme_status cme_mp4_fragment_get_sample_count(
    const cme_mp4_fragment* fragment,
    uint32_t track_fragment_index,
    uint32_t* out_count);
CME_API cme_status cme_mp4_fragment_get_sample_info(
    const cme_mp4_fragment* fragment,
    uint32_t track_fragment_index,
    uint32_t sample_index,
    cme_mp4_fragment_sample_info* out_sample);
CME_API cme_status cme_mp4_fragment_read_packet(
    const cme_mp4_fragment* fragment,
    cme_input* input,
    uint32_t track_fragment_index,
    uint32_t sample_index,
    cme_buffer* destination,
    cme_packet* out_packet);

#ifdef __cplusplus
}
#endif

#endif /* CME_MP4_FRAGMENT_H */
