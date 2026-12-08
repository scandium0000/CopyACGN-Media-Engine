#ifndef CME_MPEGTS_H
#define CME_MPEGTS_H

#include "cme.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cme_mpegts_parser cme_mpegts_parser;

typedef struct cme_mpegts_options {
    uint32_t struct_size;
    uint32_t max_packets; /* Default: 16,777,216 transport packets. */
    uint32_t max_programs; /* Default: 256. */
    uint32_t max_streams_per_program; /* Default: 256. */
    uint32_t max_total_streams; /* Default: 4,096. */
    uint32_t max_psi_section_size; /* Default: 1,024; MPEG-2 PSI sections are bounded. */
} cme_mpegts_options;

typedef struct cme_mpegts_info {
    uint64_t packet_count;
    uint64_t sync_offset;
    uint64_t continuity_error_count;
    uint32_t packet_size; /* Currently 188 bytes. */
    uint32_t program_count;
    uint32_t total_stream_count;
} cme_mpegts_info;

typedef struct cme_mpegts_program_info {
    uint16_t program_number;
    uint16_t pmt_pid;
    uint16_t pcr_pid;
    uint8_t version_number;
    uint8_t current_next_indicator;
    uint32_t stream_count;
} cme_mpegts_program_info;

typedef struct cme_mpegts_stream_info {
    uint16_t elementary_pid;
    uint8_t stream_type;
    uint8_t reserved;
} cme_mpegts_stream_info;

typedef struct cme_mpegts_packet_info {
    uint64_t packet_index;
    uint64_t file_offset;
    uint16_t pid;
    uint8_t continuity_counter;
    uint8_t adaptation_field_control;
    uint8_t transport_scrambling_control;
    uint8_t transport_error_indicator;
    uint8_t payload_unit_start_indicator;
    uint8_t transport_priority;
    uint8_t has_adaptation_field;
    uint8_t has_payload;
    uint8_t discontinuity_indicator;
    uint8_t random_access_indicator;
    uint8_t has_pcr;
    uint8_t continuity_error;
    uint8_t reserved[2];
    uint64_t pcr_base; /* 90 kHz clock base; valid only when has_pcr is non-zero. */
    uint16_t pcr_extension; /* 27 MHz extension; valid only when has_pcr is non-zero. */
    uint16_t reserved2;
    uint32_t payload_size;
} cme_mpegts_packet_info;

#define CME_MPEGTS_PACKET_SIZE 188u
#define CME_MPEGTS_NULL_PID 0x1FFFu

/*
 * Opens and validates a seekable, known-size 188-byte MPEG-2 Transport Stream.
 * A bounded leading prefix is tolerated only when a stable 188-byte sync pattern
 * can be established. 192-byte M2TS and 204-byte Reed-Solomon packets are not
 * accepted by this version.
 *
 * The parser borrows the Input only during open. It retains parsed PAT/PMT data,
 * packet count, and continuity diagnostics, but never owns the Input. Packet
 * payload access requires the same unmodified Input used at open. Every public
 * call restores the Input cursor. Do not use the same Input concurrently.
 *
 * PAT and PMT section CRCs are verified. Unknown descriptors and stream types
 * are retained only as opaque stream_type/PID metadata; no PES or codec parsing
 * is performed here. Scrambled PSI payload is not interpreted.
 */
CME_API cme_status cme_mpegts_open(
    cme_input* input,
    const cme_mpegts_options* options,
    cme_mpegts_parser** out_parser);
CME_API void cme_mpegts_destroy(cme_mpegts_parser* parser);
CME_API cme_status cme_mpegts_get_info(
    const cme_mpegts_parser* parser,
    cme_mpegts_info* out_info);
CME_API cme_status cme_mpegts_get_program_count(
    const cme_mpegts_parser* parser,
    uint32_t* out_count);
CME_API cme_status cme_mpegts_get_program(
    const cme_mpegts_parser* parser,
    uint32_t program_index,
    cme_mpegts_program_info* out_program);
CME_API cme_status cme_mpegts_get_stream_count(
    const cme_mpegts_parser* parser,
    uint32_t program_index,
    uint32_t* out_count);
CME_API cme_status cme_mpegts_get_stream(
    const cme_mpegts_parser* parser,
    uint32_t program_index,
    uint32_t stream_index,
    cme_mpegts_stream_info* out_stream);
CME_API cme_status cme_mpegts_read_packet(
    const cme_mpegts_parser* parser,
    cme_input* input,
    uint64_t packet_index,
    cme_mpegts_packet_info* out_packet,
    cme_buffer* payload_destination);

#ifdef __cplusplus
}
#endif

#endif /* CME_MPEGTS_H */
