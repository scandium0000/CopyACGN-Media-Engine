#include "cme/mp4.h"

#include "internal/checked_math.hpp"
#include "internal/diagnostics.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>

namespace {
constexpr uint32_t kDefaultMaxBoxes = 100000U;
constexpr uint64_t kDefaultMaxBoxSize = UINT64_C(1) << 40U; /* 1 TiB */
constexpr uint64_t kMaxFtypPayload = 64U * 1024U;

cme_status fail(cme_status status, const char* message) noexcept {
    return cme::internal::set_diagnostic(status, message);
}

uint32_t read_u32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24U) |
           (static_cast<uint32_t>(p[1]) << 16U) |
           (static_cast<uint32_t>(p[2]) << 8U) |
           static_cast<uint32_t>(p[3]);
}

uint64_t read_u64(const uint8_t* p) noexcept {
    return (static_cast<uint64_t>(read_u32(p)) << 32U) | read_u32(p + 4U);
}

cme_status read_exact_at(cme_input* input, uint64_t offset, uint8_t* dst, uint64_t count) noexcept {
    cme_status status = cme_input_seek(input, offset);
    if (status != CME_STATUS_OK) return status;
    uint64_t total = 0U;
    while (total < count) {
        uint64_t got = 0U;
        status = cme_input_read(input, dst + static_cast<size_t>(total), count - total, &got);
        if (status != CME_STATUS_OK) {
            return status == CME_STATUS_END_OF_STREAM ? CME_STATUS_BITSTREAM_ERROR : status;
        }
        if (got == 0U || got > count - total) return CME_STATUS_INTERNAL_ERROR;
        total += got;
    }
    return CME_STATUS_OK;
}
}

struct cme_mp4_parser {
    cme_input* input{};
    uint64_t file_size{};
    uint64_t cursor{};
    uint64_t max_box_size{};
    uint32_t max_top_level_boxes{};
    uint32_t boxes_seen{};
    bool saw_eof_box{false};
    bool has_file_type{false};
    cme_mp4_file_type file_type{};
};

extern "C" CME_API cme_status cme_mp4_open(
    cme_input* input, const cme_mp4_options* options, cme_mp4_parser** out_parser) {
    cme::internal::clear_diagnostic();
    if (out_parser == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_parser must not be null");
    *out_parser = nullptr;
    if (input == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "input must not be null");

    cme_mp4_options selected{};
    selected.struct_size = static_cast<uint32_t>(sizeof(selected));
    selected.max_top_level_boxes = kDefaultMaxBoxes;
    selected.max_box_size = kDefaultMaxBoxSize;
    if (options != nullptr) {
        constexpr size_t required = offsetof(cme_mp4_options, max_top_level_boxes) + sizeof(uint32_t);
        if (options->struct_size < required) return fail(CME_STATUS_INVALID_ARGUMENT, "options structure is too small");
        const size_t copy_size = std::min(static_cast<size_t>(options->struct_size), sizeof(selected));
        std::memcpy(&selected, options, copy_size);
        if (selected.max_top_level_boxes == 0U || selected.max_box_size < 8U)
            return fail(CME_STATUS_INVALID_ARGUMENT, "parser limits must be non-zero and valid");
    }

    uint64_t size = 0U;
    uint64_t position = 0U;
    if (cme_input_get_size(input, &size) != CME_STATUS_OK ||
        cme_input_tell(input, &position) != CME_STATUS_OK ||
        cme_input_seek(input, 0U) != CME_STATUS_OK) {
        return fail(CME_STATUS_UNSUPPORTED, "MP4 box scanning requires a seekable input with a known size");
    }
    (void)position;
    if (size < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "input is too small to contain an MP4 box header");

    try {
        std::unique_ptr<cme_mp4_parser> parser(new (std::nothrow) cme_mp4_parser{});
        if (!parser) return fail(CME_STATUS_OUT_OF_MEMORY, "failed to allocate MP4 parser");
        parser->input = input;
        parser->file_size = size;
        parser->max_box_size = selected.max_box_size;
        parser->max_top_level_boxes = selected.max_top_level_boxes;
        *out_parser = parser.release();
        cme::internal::clear_diagnostic();
        return CME_STATUS_OK;
    } catch (...) {
        return fail(CME_STATUS_OUT_OF_MEMORY, "failed to initialize MP4 parser");
    }
}

extern "C" CME_API void cme_mp4_destroy(cme_mp4_parser* parser) {
    delete parser;
}

extern "C" CME_API cme_status cme_mp4_next_box(cme_mp4_parser* parser, cme_mp4_box* out_box) {
    cme::internal::clear_diagnostic();
    if (parser == nullptr || out_box == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "parser and out_box are required");
    *out_box = {};
    if (parser->cursor == parser->file_size) return CME_STATUS_END_OF_STREAM;
    if (parser->saw_eof_box) return fail(CME_STATUS_BITSTREAM_ERROR, "a size-zero box must be the final top-level box");
    if (parser->boxes_seen >= parser->max_top_level_boxes) return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "top-level box count limit exceeded");

    const uint64_t start = parser->cursor;
    if (parser->file_size - start < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated MP4 box header");
    std::array<uint8_t, 16> header{};
    cme_status status = read_exact_at(parser->input, start, header.data(), 8U);
    if (status != CME_STATUS_OK) return fail(status, "failed to read MP4 box header");

    const uint32_t size32 = read_u32(header.data());
    const uint32_t type = read_u32(header.data() + 4U);
    uint64_t box_size = size32;
    uint32_t header_size = 8U;
    bool extends_to_eof = false;
    if (size32 == 1U) {
        if (parser->file_size - start < 16U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated extended MP4 box header");
        status = read_exact_at(parser->input, start + 8U, header.data() + 8U, 8U);
        if (status != CME_STATUS_OK) return fail(status, "failed to read extended MP4 box size");
        box_size = read_u64(header.data() + 8U);
        header_size = 16U;
    } else if (size32 == 0U) {
        box_size = parser->file_size - start;
        extends_to_eof = true;
    }

    if (box_size < header_size) return fail(CME_STATUS_BITSTREAM_ERROR, "MP4 box size is smaller than its header");
    if (box_size > parser->max_box_size) return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "MP4 box exceeds configured size limit");
    if (box_size > parser->file_size - start) return fail(CME_STATUS_BITSTREAM_ERROR, "MP4 box extends beyond end of input");
    uint64_t end = 0U;
    if (!cme::internal::checked_add_u64(start, box_size, end)) return fail(CME_STATUS_OVERFLOW, "MP4 box end offset overflow");

    cme_mp4_box box{};
    box.type = type;
    box.header_size = header_size;
    box.offset = start;
    box.size = box_size;
    box.payload_offset = start + header_size;
    box.payload_size = box_size - header_size;
    box.extends_to_eof = extends_to_eof ? 1U : 0U;

    if (type == CME_MP4_FOURCC('f','t','y','p')) {
        if (parser->has_file_type) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate ftyp box");
        if (box.payload_size < 8U || box.payload_size > kMaxFtypPayload || ((box.payload_size - 8U) % 4U) != 0U)
            return fail(CME_STATUS_BITSTREAM_ERROR, "invalid ftyp box payload length");
        std::array<uint8_t, 8U + 32U * 4U> ftyp{};
        const uint64_t to_read = std::min<uint64_t>(box.payload_size, ftyp.size());
        status = read_exact_at(parser->input, box.payload_offset, ftyp.data(), to_read);
        if (status != CME_STATUS_OK) return fail(status, "failed to read ftyp payload");
        parser->file_type = {};
        parser->file_type.major_brand = read_u32(ftyp.data());
        parser->file_type.minor_version = read_u32(ftyp.data() + 4U);
        const uint64_t brand_count = (box.payload_size - 8U) / 4U;
        parser->file_type.compatible_brand_count = static_cast<uint32_t>(std::min<uint64_t>(brand_count, 32U));
        for (uint32_t i = 0U; i < parser->file_type.compatible_brand_count; ++i)
            parser->file_type.compatible_brands[i] = read_u32(ftyp.data() + 8U + static_cast<size_t>(i) * 4U);
        parser->has_file_type = true;
    }

    parser->cursor = end;
    ++parser->boxes_seen;
    parser->saw_eof_box = extends_to_eof;
    *out_box = box;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_rewind(cme_mp4_parser* parser) {
    cme::internal::clear_diagnostic();
    if (parser == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "parser must not be null");
    parser->cursor = 0U;
    parser->boxes_seen = 0U;
    parser->saw_eof_box = false;
    parser->has_file_type = false;
    parser->file_type = {};
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_get_file_type(
    const cme_mp4_parser* parser, cme_mp4_file_type* out_file_type) {
    cme::internal::clear_diagnostic();
    if (parser == nullptr || out_file_type == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "parser and out_file_type are required");
    *out_file_type = {};
    if (!parser->has_file_type) return fail(CME_STATUS_UNSUPPORTED, "no ftyp box has been parsed yet");
    *out_file_type = parser->file_type;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}
