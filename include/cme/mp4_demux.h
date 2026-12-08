#ifndef CME_MP4_DEMUX_H
#define CME_MP4_DEMUX_H

#include "mp4_metadata.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cme_mp4_demux cme_mp4_demux;

typedef struct cme_mp4_demux_options {
    uint32_t struct_size;
    uint32_t max_samples_per_track;
    uint32_t max_total_samples;
    uint32_t max_chunks_per_track;
    uint32_t max_total_chunks;
    uint32_t max_sample_descriptions;
    uint32_t max_mdat_boxes;
    uint32_t max_top_level_boxes;
    uint64_t max_packet_size;
} cme_mp4_demux_options;

typedef struct cme_mp4_sample_info {
    uint64_t offset; /* Absolute file offset of compressed sample bytes. */
    uint64_t size;
    int64_t dts; /* Media timescale units. */
    int64_t pts; /* Media timescale units. */
    int64_t cts_offset; /* pts - dts; signed for ctts version 1. */
    int64_t duration; /* Media timescale units. */
    uint32_t chunk_index; /* Zero-based stco/co64 chunk index. */
    uint32_t sample_description_index; /* One-based stsd index. */
    uint32_t format; /* Sample description entry FourCC. */
    uint32_t data_reference_index;
    uint32_t flags; /* Reserved; currently zero. */
} cme_mp4_sample_info;

typedef struct cme_mp4_sample_description_info {
    uint32_t format; /* Sample Entry FourCC, e.g. avc1 or mp4a. */
    uint32_t data_reference_index; /* One-based dref index. */
    uint64_t size; /* Complete Sample Entry size, including its 8-byte header. */
} cme_mp4_sample_description_info;

/* Defaults: one million samples/chunks per track, two million samples/chunks
 * total, 256 sample descriptions per track, 1,024 mdat Boxes, 100,000 top-level
 * Boxes, and 64 MiB per packet. Null option pointers select all defaults.
 * Tracks without stbl are exposed as empty tracks. If stbl is present, dinf with
 * dref, stsd, stts, stsc, stsz, and exactly one of stco/co64 are required; ctts is
 * optional. Only self-contained version-0 url data references (flags 1) are
 * accepted; external references return CME_STATUS_UNSUPPORTED.
 */
CME_API cme_status cme_mp4_demux_open(
    cme_input* input,
    const cme_mp4_box* moov_box,
    const cme_mp4_metadata_options* metadata_options,
    const cme_mp4_demux_options* demux_options,
    cme_mp4_demux** out_demux);
CME_API void cme_mp4_demux_destroy(cme_mp4_demux* demux);
CME_API cme_status cme_mp4_demux_get_info(
    const cme_mp4_demux* demux,
    cme_mp4_movie_info* out_info);
CME_API cme_status cme_mp4_demux_get_track(
    const cme_mp4_demux* demux,
    uint32_t track_index,
    cme_mp4_track_info* out_track);
CME_API cme_status cme_mp4_demux_get_sample_count(
    const cme_mp4_demux* demux,
    uint32_t track_index,
    uint64_t* out_count);
CME_API cme_status cme_mp4_demux_get_sample_info(
    const cme_mp4_demux* demux,
    uint32_t track_index,
    uint64_t sample_index,
    cme_mp4_sample_info* out_sample);
/* Sample Description indices are one-based, matching ISO BMFF stsd/stsc.
 * The raw entry includes its 8-byte size/type header and all child boxes.
 * Codec-specific child boxes are returned unchanged; this API does not parse
 * or validate their codec-specific payload syntax.
 */
CME_API cme_status cme_mp4_demux_get_sample_description_count(
    const cme_mp4_demux* demux,
    uint32_t track_index,
    uint32_t* out_count);
CME_API cme_status cme_mp4_demux_get_sample_description_info(
    const cme_mp4_demux* demux,
    uint32_t track_index,
    uint32_t description_index,
    cme_mp4_sample_description_info* out_description);
CME_API cme_status cme_mp4_demux_read_sample_description(
    const cme_mp4_demux* demux,
    uint32_t track_index,
    uint32_t description_index,
    cme_buffer* destination);
CME_API cme_status cme_mp4_demux_read_packet(
    const cme_mp4_demux* demux,
    cme_input* input,
    uint32_t track_index,
    uint64_t sample_index,
    cme_buffer* destination,
    cme_packet* out_packet);

/* Demux open and packet reads borrow input only for the duration of the call and
 * restore its cursor on every return after parsing/reading starts. read_packet
 * requires the same, unmodified input used at open and checks its current size.
 * The demux object owns all sample-table metadata but never owns input or
 * destination. On success, out_packet->payload is destination and its buffer
 * remains caller-owned. On failure, destination is cleared and out_packet is
 * reset. No stss keyframe inference is performed; sample and packet flags are 0.
 */

#ifdef __cplusplus
}
#endif

#endif /* CME_MP4_DEMUX_H */
