#ifndef CME_MP4_H
#define CME_MP4_H

#include "cme.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cme_mp4_parser cme_mp4_parser;

typedef struct cme_mp4_options {
    uint32_t struct_size;
    uint32_t max_top_level_boxes;
    uint64_t max_box_size;
} cme_mp4_options;

typedef struct cme_mp4_box {
    uint32_t type; /* FourCC in big-endian byte order, e.g. 'ftyp'. */
    uint32_t header_size;
    uint64_t offset;
    uint64_t size;
    uint64_t payload_offset;
    uint64_t payload_size;
    uint32_t extends_to_eof;
} cme_mp4_box;

typedef struct cme_mp4_file_type {
    uint32_t major_brand;
    uint32_t minor_version;
    uint32_t compatible_brand_count; /* Number retained in compatible_brands (maximum 32). */
    uint32_t compatible_brands[32];
} cme_mp4_file_type;

#define CME_MP4_FOURCC(a, b, c, d) \
    ((((uint32_t)(uint8_t)(a)) << 24U) | (((uint32_t)(uint8_t)(b)) << 16U) | \
     (((uint32_t)(uint8_t)(c)) << 8U) | ((uint32_t)(uint8_t)(d)))

/* The parser borrows input. The caller must keep it alive and must not use it
 * concurrently or move its cursor while the parser exists. Input must support
 * seek, tell and a known size. Destroying the parser does not destroy input.
 */
CME_API cme_status cme_mp4_open(
    cme_input* input,
    const cme_mp4_options* options,
    cme_mp4_parser** out_parser);
CME_API void cme_mp4_destroy(cme_mp4_parser* parser);
CME_API cme_status cme_mp4_next_box(cme_mp4_parser* parser, cme_mp4_box* out_box);
CME_API cme_status cme_mp4_rewind(cme_mp4_parser* parser);
CME_API cme_status cme_mp4_get_file_type(
    const cme_mp4_parser* parser,
    cme_mp4_file_type* out_file_type);

#ifdef __cplusplus
}
#endif

#endif
