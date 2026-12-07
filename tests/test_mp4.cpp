#include "cme/mp4.h"

#include <cstdint>
#include <limits>
#include <vector>

namespace {
void put32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v >> 24U));
    b.push_back(static_cast<uint8_t>(v >> 16U));
    b.push_back(static_cast<uint8_t>(v >> 8U));
    b.push_back(static_cast<uint8_t>(v));
}
void put64(std::vector<uint8_t>& b, uint64_t v) {
    put32(b, static_cast<uint32_t>(v >> 32U));
    put32(b, static_cast<uint32_t>(v));
}
void box(std::vector<uint8_t>& b, uint32_t type, const std::vector<uint8_t>& payload) {
    put32(b, static_cast<uint32_t>(payload.size() + 8U));
    put32(b, type);
    b.insert(b.end(), payload.begin(), payload.end());
}
cme_input* make_input(const std::vector<uint8_t>& bytes) {
    cme_input* input = nullptr;
    if (cme_input_open_memory(bytes.data(), bytes.size(), &input) != CME_STATUS_OK) return nullptr;
    return input;
}
int valid_file() {
    std::vector<uint8_t> bytes;
    std::vector<uint8_t> ftyp;
    put32(ftyp, CME_MP4_FOURCC('i','s','o','m'));
    put32(ftyp, 0U);
    put32(ftyp, CME_MP4_FOURCC('i','s','o','m'));
    put32(ftyp, CME_MP4_FOURCC('m','p','4','2'));
    box(bytes, CME_MP4_FOURCC('f','t','y','p'), ftyp);
    box(bytes, CME_MP4_FOURCC('m','d','a','t'), {1U,2U,3U,4U});
    cme_input* input = make_input(bytes);
    if (!input) return 1;
    cme_mp4_parser* parser = nullptr;
    if (cme_mp4_open(input, nullptr, &parser) != CME_STATUS_OK || !parser) { cme_input_destroy(input); return 2; }
    cme_mp4_box out{};
    if (cme_mp4_next_box(parser, &out) != CME_STATUS_OK || out.type != CME_MP4_FOURCC('f','t','y','p') || out.offset != 0U || out.header_size != 8U || out.payload_size != 16U) { cme_mp4_destroy(parser); cme_input_destroy(input); return 3; }
    cme_mp4_file_type ft{};
    if (cme_mp4_get_file_type(parser, &ft) != CME_STATUS_OK || ft.major_brand != CME_MP4_FOURCC('i','s','o','m') || ft.compatible_brand_count != 2U || ft.compatible_brands[1] != CME_MP4_FOURCC('m','p','4','2')) { cme_mp4_destroy(parser); cme_input_destroy(input); return 4; }
    if (cme_mp4_next_box(parser, &out) != CME_STATUS_OK || out.type != CME_MP4_FOURCC('m','d','a','t') || out.size != 12U || out.payload_size != 4U) { cme_mp4_destroy(parser); cme_input_destroy(input); return 5; }
    if (cme_mp4_next_box(parser, &out) != CME_STATUS_END_OF_STREAM) { cme_mp4_destroy(parser); cme_input_destroy(input); return 6; }
    if (cme_mp4_rewind(parser) != CME_STATUS_OK || cme_mp4_next_box(parser, &out) != CME_STATUS_OK || out.offset != 0U) { cme_mp4_destroy(parser); cme_input_destroy(input); return 7; }
    cme_mp4_destroy(parser);
    cme_input_destroy(input);
    return 0;
}
int extended_and_eof_boxes() {
    std::vector<uint8_t> bytes;
    put32(bytes, 1U); put32(bytes, CME_MP4_FOURCC('f','r','e','e')); put64(bytes, 20U);
    put32(bytes, 0xAABBCCDDU);
    put32(bytes, 0U); put32(bytes, CME_MP4_FOURCC('m','d','a','t')); put32(bytes, 7U);
    cme_input* input = make_input(bytes);
    if (!input) return 1;
    cme_mp4_parser* parser = nullptr;
    if (cme_mp4_open(input, nullptr, &parser) != CME_STATUS_OK) { cme_input_destroy(input); return 2; }
    cme_mp4_box out{};
    if (cme_mp4_next_box(parser, &out) != CME_STATUS_OK || out.header_size != 16U || out.size != 20U) { cme_mp4_destroy(parser); cme_input_destroy(input); return 3; }
    if (cme_mp4_next_box(parser, &out) != CME_STATUS_OK || out.extends_to_eof != 1U || out.size != 12U) { cme_mp4_destroy(parser); cme_input_destroy(input); return 4; }
    if (cme_mp4_next_box(parser, &out) != CME_STATUS_END_OF_STREAM) { cme_mp4_destroy(parser); cme_input_destroy(input); return 5; }
    cme_mp4_destroy(parser); cme_input_destroy(input);
    return 0;
}
int malformed_inputs() {
    const std::vector<std::vector<uint8_t>> bad = {
        {0U,0U,0U,4U,'f','r','e','e'},
        {0U,0U,0U,20U,'f','r','e','e',1U,2U},
        {0U,0U,0U,1U,'f','r','e','e',0U,0U,0U},
        {0U,0U,0U,1U,'f','r','e','e',0xFFU,0xFFU,0xFFU,0xFFU,0xFFU,0xFFU,0xFFU,0xFFU}
    };
    for (const auto& bytes : bad) {
        cme_input* input = make_input(bytes);
        if (!input) return 1;
        cme_mp4_parser* parser = nullptr;
        if (cme_mp4_open(input, nullptr, &parser) != CME_STATUS_OK) { cme_input_destroy(input); return 2; }
        cme_mp4_box out{};
        const cme_status status = cme_mp4_next_box(parser, &out);
        if (status == CME_STATUS_OK) { cme_mp4_destroy(parser); cme_input_destroy(input); return 3; }
        cme_mp4_destroy(parser); cme_input_destroy(input);
    }
    std::vector<uint8_t> invalid_ftyp;
    box(invalid_ftyp, CME_MP4_FOURCC('f','t','y','p'), {1U,2U,3U,4U,5U,6U,7U});
    cme_input* ftyp_input = make_input(invalid_ftyp);
    if (!ftyp_input) return 4;
    cme_mp4_parser* ftyp_parser = nullptr;
    if (cme_mp4_open(ftyp_input, nullptr, &ftyp_parser) != CME_STATUS_OK) { cme_input_destroy(ftyp_input); return 5; }
    cme_mp4_box ftyp_box{};
    const cme_status ftyp_status = cme_mp4_next_box(ftyp_parser, &ftyp_box);
    cme_mp4_destroy(ftyp_parser); cme_input_destroy(ftyp_input);
    if (ftyp_status != CME_STATUS_BITSTREAM_ERROR) return 6;

    std::vector<uint8_t> duplicate_ftyp;
    std::vector<uint8_t> ftyp_payload;
    put32(ftyp_payload, CME_MP4_FOURCC('i','s','o','m'));
    put32(ftyp_payload, 0U);
    box(duplicate_ftyp, CME_MP4_FOURCC('f','t','y','p'), ftyp_payload);
    box(duplicate_ftyp, CME_MP4_FOURCC('f','t','y','p'), ftyp_payload);
    cme_input* duplicate_input = make_input(duplicate_ftyp);
    if (!duplicate_input) return 7;
    cme_mp4_parser* duplicate_parser = nullptr;
    if (cme_mp4_open(duplicate_input, nullptr, &duplicate_parser) != CME_STATUS_OK) { cme_input_destroy(duplicate_input); return 8; }
    cme_mp4_box duplicate_box{};
    if (cme_mp4_next_box(duplicate_parser, &duplicate_box) != CME_STATUS_OK ||
        cme_mp4_next_box(duplicate_parser, &duplicate_box) != CME_STATUS_BITSTREAM_ERROR) {
        cme_mp4_destroy(duplicate_parser); cme_input_destroy(duplicate_input); return 9;
    }
    cme_mp4_destroy(duplicate_parser); cme_input_destroy(duplicate_input);
    return 0;
}
int configured_limits() {
    std::vector<uint8_t> bytes;
    box(bytes, CME_MP4_FOURCC('f','r','e','e'), {1U});
    cme_input* input = make_input(bytes);
    if (!input) return 1;
    cme_mp4_options options{};
    options.struct_size = sizeof(options);
    options.max_top_level_boxes = 1U;
    options.max_box_size = 8U;
    cme_mp4_parser* parser = nullptr;
    if (cme_mp4_open(input, &options, &parser) != CME_STATUS_OK) { cme_input_destroy(input); return 2; }
    cme_mp4_box out{};
    const cme_status status = cme_mp4_next_box(parser, &out);
    cme_mp4_destroy(parser); cme_input_destroy(input);
    if (status != CME_STATUS_BUFFER_LIMIT_EXCEEDED) return 3;

    std::vector<uint8_t> two_boxes;
    box(two_boxes, CME_MP4_FOURCC('f','r','e','e'), {});
    box(two_boxes, CME_MP4_FOURCC('s','k','i','p'), {});
    input = make_input(two_boxes);
    if (!input) return 4;
    options.max_top_level_boxes = 1U;
    options.max_box_size = 64U;
    parser = nullptr;
    if (cme_mp4_open(input, &options, &parser) != CME_STATUS_OK) { cme_input_destroy(input); return 5; }
    if (cme_mp4_next_box(parser, &out) != CME_STATUS_OK ||
        cme_mp4_next_box(parser, &out) != CME_STATUS_BUFFER_LIMIT_EXCEEDED) {
        cme_mp4_destroy(parser); cme_input_destroy(input); return 6;
    }
    cme_mp4_destroy(parser); cme_input_destroy(input);
    return 0;
}
}
int main() {
    const int a = valid_file(); if (a) return 10 + a;
    const int b = extended_and_eof_boxes(); if (b) return 30 + b;
    const int c = malformed_inputs(); if (c) return 50 + c;
    const int d = configured_limits(); if (d) return 70 + d;
    return 0;
}
