#include "cme/mp4_fragment.h"

#include "internal/diagnostics.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace {
constexpr uint32_t kFtyp = CME_MP4_FOURCC('f','t','y','p');
constexpr uint32_t kMoov = CME_MP4_FOURCC('m','o','o','v');
constexpr uint32_t kMvex = CME_MP4_FOURCC('m','v','e','x');
constexpr uint32_t kMoof = CME_MP4_FOURCC('m','o','o','f');
constexpr uint32_t kMdat = CME_MP4_FOURCC('m','d','a','t');
constexpr uint32_t kStyp = CME_MP4_FOURCC('s','t','y','p');
constexpr uint32_t kMfra = CME_MP4_FOURCC('m','f','r','a');
constexpr uint32_t kDefaultMaxTracks = 256U;
constexpr uint32_t kDefaultMaxTrackFragments = 256U;
constexpr uint32_t kDefaultMaxSamplesPerTrack = 1'000'000U;
constexpr uint32_t kDefaultMaxTotalSamples = 2'000'000U;
constexpr uint32_t kDefaultMaxBoxes = 100'000U;
constexpr uint64_t kDefaultMaxInitSize = 64ULL * 1024ULL * 1024ULL;
constexpr uint64_t kDefaultMaxSegmentSize = 256ULL * 1024ULL * 1024ULL;
constexpr uint64_t kDefaultMaxSampleSize = 64ULL * 1024ULL * 1024ULL;

cme_status fail(cme_status status, const char* message) noexcept {
    return cme::internal::set_diagnostic(status, message);
}

uint32_t read_u32(const std::vector<uint8_t>& bytes, size_t offset) noexcept {
    return (static_cast<uint32_t>(bytes[offset]) << 24U) |
           (static_cast<uint32_t>(bytes[offset + 1U]) << 16U) |
           (static_cast<uint32_t>(bytes[offset + 2U]) << 8U) |
           static_cast<uint32_t>(bytes[offset + 3U]);
}

uint64_t read_u64(const std::vector<uint8_t>& bytes, size_t offset) noexcept {
    return (static_cast<uint64_t>(read_u32(bytes, offset)) << 32U) |
           static_cast<uint64_t>(read_u32(bytes, offset + 4U));
}

uint16_t read_u16(const std::vector<uint8_t>& bytes, size_t offset) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(bytes[offset]) << 8U) |
                                 static_cast<uint16_t>(bytes[offset + 1U]));
}

bool add_u64(uint64_t a, uint64_t b, uint64_t& result) noexcept {
    if (b > std::numeric_limits<uint64_t>::max() - a) return false;
    result = a + b;
    return true;
}

bool add_i64(int64_t a, int64_t b, int64_t& result) noexcept {
    if ((b > 0 && a > std::numeric_limits<int64_t>::max() - b) ||
        (b < 0 && a < std::numeric_limits<int64_t>::min() - b)) return false;
    result = a + b;
    return true;
}

int64_t signed_i32(const uint32_t value) noexcept {
    if (value <= static_cast<uint32_t>(std::numeric_limits<int32_t>::max()))
        return static_cast<int64_t>(value);
    return -1LL - static_cast<int64_t>(std::numeric_limits<uint32_t>::max() - value);
}

struct Options {
    uint32_t max_tracks{kDefaultMaxTracks};
    uint32_t max_track_fragments{kDefaultMaxTrackFragments};
    uint32_t max_samples_per_track{kDefaultMaxSamplesPerTrack};
    uint32_t max_total_samples{kDefaultMaxTotalSamples};
    uint32_t max_top_level_boxes{kDefaultMaxBoxes};
    uint32_t max_nested_boxes{kDefaultMaxBoxes};
    uint64_t max_init_segment_size{kDefaultMaxInitSize};
    uint64_t max_media_segment_size{kDefaultMaxSegmentSize};
    uint64_t max_sample_size{kDefaultMaxSampleSize};
};

cme_status parse_options(const cme_mp4_fragment_options* input, Options& out) noexcept {
    if (input == nullptr) return CME_STATUS_OK;
    if (input->struct_size < sizeof(cme_mp4_fragment_options))
        return fail(CME_STATUS_INVALID_ARGUMENT, "fragment options structure is too small");
    if (input->max_tracks != 0U) out.max_tracks = input->max_tracks;
    if (input->max_track_fragments != 0U) out.max_track_fragments = input->max_track_fragments;
    if (input->max_samples_per_track != 0U) out.max_samples_per_track = input->max_samples_per_track;
    if (input->max_total_samples != 0U) out.max_total_samples = input->max_total_samples;
    if (input->max_top_level_boxes != 0U) out.max_top_level_boxes = input->max_top_level_boxes;
    if (input->max_nested_boxes != 0U) out.max_nested_boxes = input->max_nested_boxes;
    if (input->max_init_segment_size != 0U) out.max_init_segment_size = input->max_init_segment_size;
    if (input->max_media_segment_size != 0U) out.max_media_segment_size = input->max_media_segment_size;
    if (input->max_sample_size != 0U) out.max_sample_size = input->max_sample_size;
    if (out.max_tracks > 65'535U || out.max_track_fragments > 65'535U ||
        out.max_samples_per_track > 4'000'000U || out.max_total_samples > 8'000'000U ||
        out.max_top_level_boxes > 1'000'000U || out.max_nested_boxes > 1'000'000U ||
        out.max_init_segment_size < 16U || out.max_init_segment_size > (1ULL << 30U) ||
        out.max_media_segment_size < 16U || out.max_media_segment_size > (1ULL << 32U) ||
        out.max_sample_size == 0U || out.max_sample_size > out.max_media_segment_size) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "fragment parser resource limits are invalid");
    }
    return CME_STATUS_OK;
}

cme_status load_input(cme_input* input, uint64_t maximum, std::vector<uint8_t>& bytes,
                      uint64_t& file_size) {
    uint64_t saved_position = 0U;
    cme_status status = cme_input_tell(input, &saved_position);
    if (status != CME_STATUS_OK) return status;
    status = cme_input_get_size(input, &file_size);
    if (status != CME_STATUS_OK) return status;
    if (file_size > maximum || file_size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "input exceeds configured fragment parser size limit");

    status = cme_input_seek(input, 0U);
    if (status != CME_STATUS_OK) return status;
    cme_status read_status = CME_STATUS_OK;
    try {
        bytes.resize(static_cast<size_t>(file_size));
    } catch (...) {
        (void)cme_input_seek(input, saved_position);
        throw;
    }
    uint64_t total = 0U;
    while (total < file_size) {
        uint64_t got = 0U;
        read_status = cme_input_read(input, bytes.data() + static_cast<size_t>(total), file_size - total, &got);
        if (read_status == CME_STATUS_END_OF_STREAM) {
            read_status = fail(CME_STATUS_IO_ERROR, "input ended while reading an ISO BMFF fragment");
            break;
        }
        if (read_status != CME_STATUS_OK) break;
        if (got == 0U || got > file_size - total) {
            read_status = fail(CME_STATUS_INTERNAL_ERROR, "input made invalid progress while reading an ISO BMFF fragment");
            break;
        }
        total += got;
    }
    const cme_status restore = cme_input_seek(input, saved_position);
    if (restore != CME_STATUS_OK)
        return fail(CME_STATUS_IO_ERROR, "failed to restore Input cursor after ISO BMFF fragment scan");
    if (read_status != CME_STATUS_OK) return read_status;
    return CME_STATUS_OK;
}

struct Box {
    uint32_t type{0U};
    size_t start{0U};
    size_t payload{0U};
    size_t end{0U};
    uint32_t header_size{0U};
};

cme_status parse_box_list(const std::vector<uint8_t>& bytes, size_t begin, size_t end,
                          uint32_t& seen, uint32_t maximum, std::vector<Box>& output) {
    output.clear();
    if (begin > end || end > bytes.size())
        return fail(CME_STATUS_BITSTREAM_ERROR, "nested Box bounds are invalid");
    size_t cursor = begin;
    while (cursor < end) {
        if (end - cursor < 8U)
            return fail(CME_STATUS_BITSTREAM_ERROR, "truncated ISO BMFF Box header");
        if (++seen > maximum)
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "ISO BMFF Box count exceeds configured limit");
        const uint32_t size32 = read_u32(bytes, cursor);
        const uint32_t type = read_u32(bytes, cursor + 4U);
        uint64_t box_size = size32;
        uint32_t header_size = 8U;
        if (size32 == 1U) {
            if (end - cursor < 16U)
                return fail(CME_STATUS_BITSTREAM_ERROR, "truncated extended ISO BMFF Box header");
            box_size = read_u64(bytes, cursor + 8U);
            header_size = 16U;
        } else if (size32 == 0U) {
            box_size = static_cast<uint64_t>(end - cursor);
        }
        if (type == CME_MP4_FOURCC('u','u','i','d'))
            return fail(CME_STATUS_UNSUPPORTED, "UUID Boxes are not supported by this fMP4 subset");
        if (box_size < header_size || box_size > static_cast<uint64_t>(end - cursor))
            return fail(CME_STATUS_BITSTREAM_ERROR, "ISO BMFF Box size is invalid or exceeds its parent");
        const size_t actual_size = static_cast<size_t>(box_size);
        Box box{};
        box.type = type;
        box.start = cursor;
        box.header_size = header_size;
        box.payload = cursor + header_size;
        box.end = cursor + actual_size;
        output.push_back(box);
        cursor += actual_size;
    }
    return cursor == end ? CME_STATUS_OK :
        fail(CME_STATUS_BITSTREAM_ERROR, "ISO BMFF Box list does not end at its parent boundary");
}

cme_status child_boxes(const std::vector<uint8_t>& bytes, const Box& parent,
                       uint32_t& seen, uint32_t maximum, std::vector<Box>& output) {
    return parse_box_list(bytes, parent.payload, parent.end, seen, maximum, output);
}

const Box* find_one(const std::vector<Box>& boxes, uint32_t type, bool& duplicate) noexcept {
    const Box* found = nullptr;
    duplicate = false;
    for (const Box& box : boxes) {
        if (box.type == type) {
            if (found != nullptr) duplicate = true;
            found = &box;
        }
    }
    return found;
}

cme_status require_one(const std::vector<Box>& boxes, uint32_t type, const char* label,
                       const Box*& result) {
    bool duplicate = false;
    result = find_one(boxes, type, duplicate);
    if (duplicate) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate required ISO BMFF Box");
    if (result == nullptr) return fail(CME_STATUS_BITSTREAM_ERROR, label);
    return CME_STATUS_OK;
}

bool is_iso6_or_higher(uint32_t brand) noexcept {
    const uint8_t a = static_cast<uint8_t>(brand >> 24U);
    const uint8_t b = static_cast<uint8_t>(brand >> 16U);
    const uint8_t c = static_cast<uint8_t>(brand >> 8U);
    const uint8_t d = static_cast<uint8_t>(brand);
    return a == static_cast<uint8_t>('i') && b == static_cast<uint8_t>('s') &&
           c == static_cast<uint8_t>('o') &&
           ((d >= static_cast<uint8_t>('6') && d <= static_cast<uint8_t>('9')) ||
             d == static_cast<uint8_t>('X'));
}

struct BrandData {
    uint32_t major{0U};
    uint32_t minor{0U};
    std::vector<uint32_t> compatible;
    std::vector<uint32_t> all;
};

cme_status parse_brand_box(const std::vector<uint8_t>& bytes, const Box& box, BrandData& out) {
    const size_t size = box.end - box.payload;
    if (size < 8U || ((size - 8U) % 4U) != 0U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "ftyp/styp payload has an invalid brand list length");
    out = {};
    out.major = read_u32(bytes, box.payload);
    out.minor = read_u32(bytes, box.payload + 4U);
    out.all.push_back(out.major);
    for (size_t cursor = box.payload + 8U; cursor < box.end; cursor += 4U) {
        const uint32_t brand = read_u32(bytes, cursor);
        out.compatible.push_back(brand);
        out.all.push_back(brand);
    }
    return CME_STATUS_OK;
}


cme_status parse_fullbox_entry_count(const std::vector<uint8_t>& bytes, const Box& box,
                                     uint32_t expected_type, const char* label) {
    if (box.type != expected_type || box.end - box.payload != 8U)
        return fail(CME_STATUS_BITSTREAM_ERROR, label);
    const uint32_t version_flags = read_u32(bytes, box.payload);
    if ((version_flags >> 24U) != 0U || (version_flags & 0x00FFFFFFU) != 0U ||
        read_u32(bytes, box.payload + 4U) != 0U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "initialization Sample Table must be an empty version-0 FullBox");
    return CME_STATUS_OK;
}

cme_status parse_stsd(const std::vector<uint8_t>& bytes, const Box& stsd,
                      uint32_t& nested_seen, uint32_t max_nested,
                      uint32_t dref_count, uint32_t& count) {
    if (stsd.end - stsd.payload < 8U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "stsd Box is truncated");
    const uint32_t vf = read_u32(bytes, stsd.payload);
    if ((vf >> 24U) != 0U || (vf & 0x00FFFFFFU) != 0U)
        return fail(CME_STATUS_UNSUPPORTED, "unsupported stsd FullBox version or flags");
    count = read_u32(bytes, stsd.payload + 4U);
    if (count == 0U || count > 256U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "stsd must contain between 1 and 256 Sample Entries");
    std::vector<Box> entries;
    cme_status status = parse_box_list(bytes, stsd.payload + 8U, stsd.end,
                                       nested_seen, max_nested, entries);
    if (status != CME_STATUS_OK) return status;
    if (entries.size() != count)
        return fail(CME_STATUS_BITSTREAM_ERROR, "stsd entry_count does not match its Sample Entries");
    for (const Box& entry : entries) {
        if (entry.type == CME_MP4_FOURCC('e','n','c','v') ||
            entry.type == CME_MP4_FOURCC('e','n','c','a') ||
            entry.type == CME_MP4_FOURCC('e','n','c','t') ||
            entry.type == CME_MP4_FOURCC('e','n','c','s'))
            return fail(CME_STATUS_UNSUPPORTED, "encrypted Sample Entries are outside the M3-C clear-media subset");
        if (entry.end - entry.payload < 8U)
            return fail(CME_STATUS_BITSTREAM_ERROR, "Sample Entry is shorter than its fixed header");
        /* SampleEntry: six reserved bytes, then one-based data_reference_index. */
        const uint16_t data_reference_index = read_u16(bytes, entry.payload + 6U);
        if (data_reference_index == 0U || data_reference_index > dref_count)
            return fail(CME_STATUS_BITSTREAM_ERROR, "Sample Entry data_reference_index is outside the dref table");
    }
    return CME_STATUS_OK;
}

cme_status parse_dref(const std::vector<uint8_t>& bytes, const Box& dref,
                      uint32_t& nested_seen, uint32_t max_nested, uint32_t& out_count) {
    if (dref.end - dref.payload < 8U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "dref Box is truncated");
    const uint32_t vf = read_u32(bytes, dref.payload);
    if ((vf >> 24U) != 0U || (vf & 0x00FFFFFFU) != 0U)
        return fail(CME_STATUS_UNSUPPORTED, "unsupported dref FullBox version or flags");
    const uint32_t count = read_u32(bytes, dref.payload + 4U);
    if (count == 0U || count > 256U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "dref must contain 1 to 256 entries");
    std::vector<Box> entries;
    cme_status status = parse_box_list(bytes, dref.payload + 8U, dref.end,
                                       nested_seen, max_nested, entries);
    if (status != CME_STATUS_OK) return status;
    if (entries.size() != count)
        return fail(CME_STATUS_BITSTREAM_ERROR, "dref entry_count does not match its entries");
    out_count = count;
    for (const Box& entry : entries) {
        if (entry.type != CME_MP4_FOURCC('u','r','l',' ') || entry.end - entry.payload != 4U)
            return fail(CME_STATUS_UNSUPPORTED, "external or non-url media data references are unsupported");
        const uint32_t entry_vf = read_u32(bytes, entry.payload);
        if ((entry_vf >> 24U) != 0U || (entry_vf & 0x00FFFFFFU) != 1U)
            return fail(CME_STATUS_UNSUPPORTED, "only self-contained version-0 url data references are supported");
    }
    return CME_STATUS_OK;
}

cme_status parse_empty_stbl(const std::vector<uint8_t>& bytes, const Box& stbl,
                            uint32_t& nested_seen, uint32_t max_nested,
                            uint32_t dref_count, uint32_t& sample_description_count) {
    std::vector<Box> boxes;
    cme_status status = child_boxes(bytes, stbl, nested_seen, max_nested, boxes);
    if (status != CME_STATUS_OK) return status;
    const Box* stsd = nullptr;
    const Box* stts = nullptr;
    const Box* stsc = nullptr;
    const Box* stsz = nullptr;
    const Box* stco = nullptr;
    const Box* co64 = nullptr;
    status = require_one(boxes, CME_MP4_FOURCC('s','t','s','d'), "fragmented track is missing stsd", stsd);
    if (status != CME_STATUS_OK) return status;
    status = require_one(boxes, CME_MP4_FOURCC('s','t','t','s'), "fragmented track is missing stts", stts);
    if (status != CME_STATUS_OK) return status;
    status = require_one(boxes, CME_MP4_FOURCC('s','t','s','c'), "fragmented track is missing stsc", stsc);
    if (status != CME_STATUS_OK) return status;
    status = require_one(boxes, CME_MP4_FOURCC('s','t','s','z'), "fragmented track is missing stsz", stsz);
    if (status != CME_STATUS_OK) return status;
    bool duplicate = false;
    stco = find_one(boxes, CME_MP4_FOURCC('s','t','c','o'), duplicate);
    if (duplicate) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate stco in fragmented initialization");
    co64 = find_one(boxes, CME_MP4_FOURCC('c','o','6','4'), duplicate);
    if (duplicate || (stco != nullptr && co64 != nullptr) || (stco == nullptr && co64 == nullptr))
        return fail(CME_STATUS_BITSTREAM_ERROR, "fragmented track must contain exactly one of stco/co64");
    status = parse_stsd(bytes, *stsd, nested_seen, max_nested, dref_count, sample_description_count);
    if (status != CME_STATUS_OK) return status;
    status = parse_fullbox_entry_count(bytes, *stts, CME_MP4_FOURCC('s','t','t','s'), "stts must be empty in an initialization segment");
    if (status != CME_STATUS_OK) return status;
    status = parse_fullbox_entry_count(bytes, *stsc, CME_MP4_FOURCC('s','t','s','c'), "stsc must be empty in an initialization segment");
    if (status != CME_STATUS_OK) return status;
    if (stsz->end - stsz->payload != 12U || read_u32(bytes, stsz->payload) != 0U ||
        read_u32(bytes, stsz->payload + 8U) != 0U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "stsz must describe zero samples in an initialization segment");
    if (stco != nullptr) {
        status = parse_fullbox_entry_count(bytes, *stco, CME_MP4_FOURCC('s','t','c','o'), "stco must be empty in an initialization segment");
    } else {
        if (co64->end - co64->payload != 8U || read_u32(bytes, co64->payload) != 0U ||
            read_u32(bytes, co64->payload + 4U) != 0U)
            return fail(CME_STATUS_BITSTREAM_ERROR, "co64 must be empty in an initialization segment");
        status = CME_STATUS_OK;
    }
    if (status != CME_STATUS_OK) return status;
    for (const Box& box : boxes) {
        if (box.type == CME_MP4_FOURCC('c','t','t','s') || box.type == CME_MP4_FOURCC('s','t','s','s')) {
            status = parse_fullbox_entry_count(bytes, box, box.type, "optional Sample Table must be empty in an initialization segment");
            if (status != CME_STATUS_OK) return status;
        }
    }
    return CME_STATUS_OK;
}

struct TrackDefaults {
    cme_mp4_fragment_track_info info{};
    bool has_trex{false};
};

cme_status parse_track(const std::vector<uint8_t>& bytes, const Box& trak,
                       uint32_t& nested_seen, uint32_t max_nested,
                       TrackDefaults& out) {
    std::vector<Box> trak_boxes;
    cme_status status = child_boxes(bytes, trak, nested_seen, max_nested, trak_boxes);
    if (status != CME_STATUS_OK) return status;
    const Box* tkhd = nullptr;
    const Box* mdia = nullptr;
    status = require_one(trak_boxes, CME_MP4_FOURCC('t','k','h','d'), "trak is missing tkhd", tkhd);
    if (status != CME_STATUS_OK) return status;
    status = require_one(trak_boxes, CME_MP4_FOURCC('m','d','i','a'), "trak is missing mdia", mdia);
    if (status != CME_STATUS_OK) return status;
    for (const Box& box : trak_boxes) {
        if (box.type == CME_MP4_FOURCC('e','d','t','s'))
            return fail(CME_STATUS_UNSUPPORTED, "Edit Lists are not interpreted by this fMP4 milestone");
    }
    const uint32_t tkhd_vf = read_u32(bytes, tkhd->payload);
    const uint8_t tkhd_version = static_cast<uint8_t>(tkhd_vf >> 24U);
    if (tkhd_version != 0U && tkhd_version != 1U)
        return fail(CME_STATUS_UNSUPPORTED, "unsupported tkhd version in fragmented initialization");
    const size_t track_id_offset = tkhd->payload + (tkhd_version == 0U ? 12U : 20U);
    if (track_id_offset > tkhd->end || tkhd->end - track_id_offset < 4U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "tkhd is truncated before track_ID");
    out.info.track_id = read_u32(bytes, track_id_offset);
    if (out.info.track_id == 0U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "track_ID zero is reserved");

    std::vector<Box> mdia_boxes;
    status = child_boxes(bytes, *mdia, nested_seen, max_nested, mdia_boxes);
    if (status != CME_STATUS_OK) return status;
    const Box* mdhd = nullptr;
    const Box* hdlr = nullptr;
    const Box* minf = nullptr;
    status = require_one(mdia_boxes, CME_MP4_FOURCC('m','d','h','d'), "mdia is missing mdhd", mdhd);
    if (status != CME_STATUS_OK) return status;
    status = require_one(mdia_boxes, CME_MP4_FOURCC('h','d','l','r'), "mdia is missing hdlr", hdlr);
    if (status != CME_STATUS_OK) return status;
    status = require_one(mdia_boxes, CME_MP4_FOURCC('m','i','n','f'), "mdia is missing minf", minf);
    if (status != CME_STATUS_OK) return status;
    const uint32_t mdhd_vf = read_u32(bytes, mdhd->payload);
    const uint8_t mdhd_version = static_cast<uint8_t>(mdhd_vf >> 24U);
    if ((mdhd_version != 0U && mdhd_version != 1U) || (mdhd_vf & 0x00FFFFFFU) != 0U)
        return fail(CME_STATUS_UNSUPPORTED, "unsupported mdhd version or flags in fragmented initialization");
    const size_t timescale_offset = mdhd->payload + (mdhd_version == 0U ? 12U : 20U);
    if (timescale_offset > mdhd->end || mdhd->end - timescale_offset < 4U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "mdhd is truncated before timescale");
    out.info.media_timescale = read_u32(bytes, timescale_offset);
    if (out.info.media_timescale == 0U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "mdhd timescale must be non-zero");
    if (hdlr->end - hdlr->payload < 12U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "hdlr is truncated before handler_type");
    const uint32_t hdlr_vf = read_u32(bytes, hdlr->payload);
    if ((hdlr_vf >> 24U) != 0U || (hdlr_vf & 0x00FFFFFFU) != 0U)
        return fail(CME_STATUS_UNSUPPORTED, "unsupported hdlr FullBox version or flags");
    out.info.handler_type = read_u32(bytes, hdlr->payload + 8U);

    std::vector<Box> minf_boxes;
    status = child_boxes(bytes, *minf, nested_seen, max_nested, minf_boxes);
    if (status != CME_STATUS_OK) return status;
    const Box* dinf = nullptr;
    const Box* stbl = nullptr;
    status = require_one(minf_boxes, CME_MP4_FOURCC('d','i','n','f'), "minf is missing dinf", dinf);
    if (status != CME_STATUS_OK) return status;
    status = require_one(minf_boxes, CME_MP4_FOURCC('s','t','b','l'), "minf is missing stbl", stbl);
    if (status != CME_STATUS_OK) return status;
    std::vector<Box> dinf_boxes;
    status = child_boxes(bytes, *dinf, nested_seen, max_nested, dinf_boxes);
    if (status != CME_STATUS_OK) return status;
    const Box* dref = nullptr;
    status = require_one(dinf_boxes, CME_MP4_FOURCC('d','r','e','f'), "dinf is missing dref", dref);
    if (status != CME_STATUS_OK) return status;
    uint32_t dref_count = 0U;
    status = parse_dref(bytes, *dref, nested_seen, max_nested, dref_count);
    if (status != CME_STATUS_OK) return status;
    return parse_empty_stbl(bytes, *stbl, nested_seen, max_nested, dref_count,
                             out.info.sample_description_count);
}

cme_status parse_mvhd(const std::vector<uint8_t>& bytes, const Box& mvhd,
                      cme_mp4_movie_info& out) {
    if (mvhd.end - mvhd.payload < 20U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "mvhd is truncated");
    const uint32_t vf = read_u32(bytes, mvhd.payload);
    const uint8_t version = static_cast<uint8_t>(vf >> 24U);
    if ((version != 0U && version != 1U) || (vf & 0x00FFFFFFU) != 0U)
        return fail(CME_STATUS_UNSUPPORTED, "unsupported mvhd version or flags");
    const size_t timescale_offset = mvhd.payload + (version == 0U ? 12U : 20U);
    const size_t duration_offset = timescale_offset + 4U;
    if (duration_offset > mvhd.end || mvhd.end - duration_offset < (version == 0U ? 4U : 8U))
        return fail(CME_STATUS_BITSTREAM_ERROR, "mvhd timing fields are truncated");
    out = {};
    out.version = version;
    out.flags = vf & 0x00FFFFFFU;
    out.timescale = read_u32(bytes, timescale_offset);
    out.duration = version == 0U ? read_u32(bytes, duration_offset) : read_u64(bytes, duration_offset);
    if (out.timescale == 0U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "mvhd timescale must be non-zero");
    return CME_STATUS_OK;
}

cme_status parse_init_data(const std::vector<uint8_t>& bytes, const Options& options,
                           cme_mp4_fragment_init_info& info,
                           std::vector<uint32_t>& brands,
                           std::vector<TrackDefaults>& tracks) {
    uint32_t top_seen = 0U;
    std::vector<Box> top;
    cme_status status = parse_box_list(bytes, 0U, bytes.size(), top_seen,
                                       options.max_top_level_boxes, top);
    if (status != CME_STATUS_OK) return status;
    const Box* ftyp = nullptr;
    const Box* moov = nullptr;
    bool duplicate = false;
    ftyp = find_one(top, kFtyp, duplicate);
    if (duplicate || ftyp == nullptr)
        return fail(CME_STATUS_BITSTREAM_ERROR, "initialization segment must contain exactly one ftyp");
    moov = find_one(top, kMoov, duplicate);
    if (duplicate || moov == nullptr)
        return fail(CME_STATUS_BITSTREAM_ERROR, "initialization segment must contain exactly one moov");
    if (ftyp->start >= moov->start)
        return fail(CME_STATUS_BITSTREAM_ERROR, "ftyp must precede moov in an initialization segment");
    for (const Box& box : top) {
        if (box.type == kFtyp || box.type == kMoov) continue;
        if (box.type == kMoof || box.type == kMdat)
            return fail(CME_STATUS_BITSTREAM_ERROR, "initialization segment must not contain moof or mdat");
        if (box.start > moov->start ||
            (box.type != CME_MP4_FOURCC('p','d','i','n') &&
             box.type != CME_MP4_FOURCC('f','r','e','e') &&
             box.type != CME_MP4_FOURCC('s','i','d','x') &&
             box.type != CME_MP4_FOURCC('s','k','i','p')))
            return fail(CME_STATUS_UNSUPPORTED, "unsupported top-level Box in the initialization segment");
    }
    BrandData file_brands{};
    status = parse_brand_box(bytes, *ftyp, file_brands);
    if (status != CME_STATUS_OK) return status;
    bool modern_brand = false;
    for (uint32_t brand : file_brands.all) modern_brand = modern_brand || is_iso6_or_higher(brand);
    if (!modern_brand)
        return fail(CME_STATUS_UNSUPPORTED, "fMP4 initialization requires an iso6-or-newer compatible brand");
    brands = file_brands.all;
    info = {};
    info.compatible_brand_count = static_cast<uint32_t>(std::min<size_t>(32U, file_brands.compatible.size()));
    for (uint32_t i = 0U; i < info.compatible_brand_count; ++i)
        info.compatible_brands[i] = file_brands.compatible[i];

    uint32_t nested_seen = 0U;
    std::vector<Box> moov_boxes;
    status = child_boxes(bytes, *moov, nested_seen, options.max_nested_boxes, moov_boxes);
    if (status != CME_STATUS_OK) return status;
    const Box* mvhd = nullptr;
    const Box* mvex = nullptr;
    status = require_one(moov_boxes, CME_MP4_FOURCC('m','v','h','d'), "moov is missing mvhd", mvhd);
    if (status != CME_STATUS_OK) return status;
    status = require_one(moov_boxes, kMvex, "moov is missing mvex", mvex);
    if (status != CME_STATUS_OK) return status;
    status = parse_mvhd(bytes, *mvhd, info.movie);
    if (status != CME_STATUS_OK) return status;

    bool saw_mvex = false;
    for (const Box& box : moov_boxes) {
        if (box.type == kMvex) saw_mvex = true;
        if (box.type == CME_MP4_FOURCC('t','r','a','k')) {
            if (saw_mvex)
                return fail(CME_STATUS_BITSTREAM_ERROR, "mvex must follow all trak Boxes in the initialization moov");
            if (tracks.size() >= options.max_tracks)
                return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "initialization Track count exceeds configured limit");
            TrackDefaults track{};
            status = parse_track(bytes, box, nested_seen, options.max_nested_boxes, track);
            if (status != CME_STATUS_OK) return status;
            for (const TrackDefaults& existing : tracks)
                if (existing.info.track_id == track.info.track_id)
                    return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate track_ID in initialization moov");
            tracks.push_back(track);
        }
    }
    if (tracks.empty()) return fail(CME_STATUS_BITSTREAM_ERROR, "initialization moov contains no Tracks");

    std::vector<Box> mvex_boxes;
    status = child_boxes(bytes, *mvex, nested_seen, options.max_nested_boxes, mvex_boxes);
    if (status != CME_STATUS_OK) return status;
    for (const Box& box : mvex_boxes) {
        if (box.type != CME_MP4_FOURCC('t','r','e','x')) continue;
        if (box.end - box.payload != 24U)
            return fail(CME_STATUS_BITSTREAM_ERROR, "trex Box has an invalid payload length");
        const uint32_t vf = read_u32(bytes, box.payload);
        if ((vf >> 24U) != 0U || (vf & 0x00FFFFFFU) != 0U)
            return fail(CME_STATUS_UNSUPPORTED, "unsupported trex FullBox version or flags");
        const uint32_t track_id = read_u32(bytes, box.payload + 4U);
        const uint32_t description = read_u32(bytes, box.payload + 8U);
        const uint32_t duration = read_u32(bytes, box.payload + 12U);
        const uint32_t sample_size = read_u32(bytes, box.payload + 16U);
        const uint32_t sample_flags = read_u32(bytes, box.payload + 20U);
        TrackDefaults* target = nullptr;
        for (TrackDefaults& track : tracks)
            if (track.info.track_id == track_id) target = &track;
        if (target == nullptr)
            return fail(CME_STATUS_BITSTREAM_ERROR, "trex refers to an unknown track_ID");
        if (target->has_trex)
            return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate trex for one track_ID");
        if (description == 0U || description > target->info.sample_description_count)
            return fail(CME_STATUS_BITSTREAM_ERROR, "trex default Sample Description index is out of range");
        target->info.default_sample_description_index = description;
        target->info.default_sample_duration = duration;
        target->info.default_sample_size = sample_size;
        target->info.default_sample_flags = sample_flags;
        target->has_trex = true;
    }
    for (const TrackDefaults& track : tracks) {
        if (!track.has_trex)
            return fail(CME_STATUS_BITSTREAM_ERROR, "every initialization Track requires one trex Box");
    }
    info.movie.track_count = static_cast<uint32_t>(tracks.size());
    return CME_STATUS_OK;
}

struct TrackFragmentDefaults {
    uint32_t track_id{0U};
    uint32_t sample_description_index{0U};
    uint32_t sample_duration{0U};
    uint32_t sample_size{0U};
    uint32_t sample_flags{0U};
    bool has_sample_description{false};
    bool has_sample_duration{false};
    bool has_sample_size{false};
    bool has_sample_flags{false};
    bool default_base_is_moof{false};
    bool duration_is_empty{false};
};

cme_status parse_tfhd(const std::vector<uint8_t>& bytes, const Box& tfhd,
                      TrackFragmentDefaults& out) {
    if (tfhd.end - tfhd.payload < 8U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "tfhd Box is truncated");
    const uint32_t vf = read_u32(bytes, tfhd.payload);
    const uint8_t version = static_cast<uint8_t>(vf >> 24U);
    const uint32_t flags = vf & 0x00FFFFFFU;
    constexpr uint32_t allowed = 0x000001U | 0x000002U | 0x000008U | 0x000010U |
                                 0x000020U | 0x010000U | 0x020000U;
    if (version != 0U || (flags & ~allowed) != 0U)
        return fail(CME_STATUS_UNSUPPORTED, "unsupported tfhd version or flags");
    if ((flags & 0x000001U) != 0U)
        return fail(CME_STATUS_UNSUPPORTED, "explicit tfhd base_data_offset is outside the M3-C HLS subset");
    out = {};
    out.default_base_is_moof = (flags & 0x020000U) != 0U;
    out.duration_is_empty = (flags & 0x010000U) != 0U;
    size_t cursor = tfhd.payload + 4U;
    out.track_id = read_u32(bytes, cursor);
    cursor += 4U;
    if ((flags & 0x000002U) != 0U) {
        if (tfhd.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "tfhd sample_description_index is truncated");
        out.sample_description_index = read_u32(bytes, cursor);
        out.has_sample_description = true;
        cursor += 4U;
    }
    if ((flags & 0x000008U) != 0U) {
        if (tfhd.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "tfhd default_sample_duration is truncated");
        out.sample_duration = read_u32(bytes, cursor);
        out.has_sample_duration = true;
        cursor += 4U;
    }
    if ((flags & 0x000010U) != 0U) {
        if (tfhd.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "tfhd default_sample_size is truncated");
        out.sample_size = read_u32(bytes, cursor);
        out.has_sample_size = true;
        cursor += 4U;
    }
    if ((flags & 0x000020U) != 0U) {
        if (tfhd.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "tfhd default_sample_flags is truncated");
        out.sample_flags = read_u32(bytes, cursor);
        out.has_sample_flags = true;
        cursor += 4U;
    }
    if (cursor != tfhd.end)
        return fail(CME_STATUS_BITSTREAM_ERROR, "tfhd contains unexpected trailing fields");
    if (out.track_id == 0U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "tfhd track_ID zero is reserved");
    return CME_STATUS_OK;
}

cme_status parse_tfdt(const std::vector<uint8_t>& bytes, const Box& tfdt, uint64_t& decode_time) {
    if (tfdt.end - tfdt.payload < 8U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "tfdt Box is truncated");
    const uint32_t vf = read_u32(bytes, tfdt.payload);
    const uint8_t version = static_cast<uint8_t>(vf >> 24U);
    if ((vf & 0x00FFFFFFU) != 0U || (version != 0U && version != 1U))
        return fail(CME_STATUS_UNSUPPORTED, "unsupported tfdt version or flags");
    if (version == 0U) {
        if (tfdt.end - tfdt.payload != 8U)
            return fail(CME_STATUS_BITSTREAM_ERROR, "version-0 tfdt has an invalid payload length");
        decode_time = read_u32(bytes, tfdt.payload + 4U);
    } else {
        if (tfdt.end - tfdt.payload != 12U)
            return fail(CME_STATUS_BITSTREAM_ERROR, "version-1 tfdt has an invalid payload length");
        decode_time = read_u64(bytes, tfdt.payload + 4U);
    }
    return CME_STATUS_OK;
}

struct MdatRange { uint64_t begin{0U}; uint64_t end{0U}; };
struct SampleRecord { cme_mp4_fragment_sample_info info{}; };
struct TrackFragmentRecord {
    cme_mp4_track_fragment_info info{};
    uint32_t media_timescale{0U};
    uint32_t handler_type{0U};
    bool default_base_is_moof{false};
    std::vector<SampleRecord> samples;
};

cme_status add_signed_offset(uint64_t base, int64_t delta, uint64_t& output) noexcept {
    if (delta >= 0) return add_u64(base, static_cast<uint64_t>(delta), output)
        ? CME_STATUS_OK : fail(CME_STATUS_OVERFLOW, "trun data offset overflows file position");
    const uint64_t magnitude = static_cast<uint64_t>(-(delta + 1)) + 1U;
    if (magnitude > base)
        return fail(CME_STATUS_BITSTREAM_ERROR, "trun data offset points before the media segment");
    output = base - magnitude;
    return CME_STATUS_OK;
}

cme_status parse_trun(const std::vector<uint8_t>& bytes, const Box& trun,
                      uint32_t default_duration, uint32_t default_size,
                      uint32_t default_flags, bool has_default_duration,
                      bool has_default_size, bool has_default_flags,
                      uint32_t sample_description_index, uint64_t moof_offset,
                      uint64_t& run_cursor, bool first_run, uint64_t& decode_cursor,
                      uint32_t timescale, const Options& options, uint32_t& total_samples,
                      std::vector<SampleRecord>& samples) {
    if (trun.end - trun.payload < 8U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "trun Box is truncated");
    const uint32_t vf = read_u32(bytes, trun.payload);
    const uint8_t version = static_cast<uint8_t>(vf >> 24U);
    const uint32_t flags = vf & 0x00FFFFFFU;
    constexpr uint32_t allowed = 0x000001U | 0x000004U | 0x000100U | 0x000200U |
                                 0x000400U | 0x000800U;
    if ((version != 0U && version != 1U) || (flags & ~allowed) != 0U)
        return fail(CME_STATUS_UNSUPPORTED, "unsupported trun version or flags");
    if ((flags & 0x000004U) != 0U && (flags & 0x000400U) != 0U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "trun must not set both first_sample_flags and sample_flags_present");
    size_t cursor = trun.payload + 4U;
    const uint32_t sample_count = read_u32(bytes, cursor);
    cursor += 4U;
    if (sample_count > options.max_total_samples || total_samples > options.max_total_samples - sample_count)
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "fragment sample count exceeds configured total limit");

    if ((flags & 0x000001U) != 0U) {
        if (trun.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "trun data_offset is truncated");
        const int64_t delta = signed_i32(read_u32(bytes, cursor));
        cursor += 4U;
        cme_status status = add_signed_offset(moof_offset, delta, run_cursor);
        if (status != CME_STATUS_OK) return status;
    } else if (first_run) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "the first trun in every traf must set data_offset_present");
    }
    uint32_t first_sample_flags = 0U;
    const bool has_first_sample_flags = (flags & 0x000004U) != 0U;
    if (has_first_sample_flags) {
        if (trun.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "trun first_sample_flags is truncated");
        first_sample_flags = read_u32(bytes, cursor);
        cursor += 4U;
    }
    const bool per_duration = (flags & 0x000100U) != 0U;
    const bool per_size = (flags & 0x000200U) != 0U;
    const bool per_flags = (flags & 0x000400U) != 0U;
    const bool per_cto = (flags & 0x000800U) != 0U;
    if (!per_flags && !has_first_sample_flags && !has_default_flags)
        return fail(CME_STATUS_BITSTREAM_ERROR, "sample flags are missing from trun, tfhd, and trex defaults");
    if (sample_count > options.max_samples_per_track - static_cast<uint32_t>(samples.size()))
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "Track Fragment sample count exceeds configured limit");

    for (uint32_t i = 0U; i < sample_count; ++i) {
        uint32_t duration = default_duration;
        uint32_t sample_size = default_size;
        uint32_t sample_flags = (i == 0U && has_first_sample_flags) ? first_sample_flags : default_flags;
        int64_t composition_offset = 0;
        if (per_duration) {
            if (trun.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "trun sample_duration is truncated");
            duration = read_u32(bytes, cursor); cursor += 4U;
        } else if (!has_default_duration) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "sample duration is missing from trun, tfhd, and trex defaults");
        }
        if (per_size) {
            if (trun.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "trun sample_size is truncated");
            sample_size = read_u32(bytes, cursor); cursor += 4U;
        } else if (!has_default_size) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "sample size is missing from trun, tfhd, and trex defaults");
        }
        if (per_flags) {
            if (trun.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "trun sample_flags is truncated");
            sample_flags = read_u32(bytes, cursor); cursor += 4U;
        }
        if (per_cto) {
            if (trun.end - cursor < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "trun sample_composition_time_offset is truncated");
            const uint32_t raw = read_u32(bytes, cursor); cursor += 4U;
            composition_offset = version == 0U ? static_cast<int64_t>(raw) : signed_i32(raw);
        }
        if (sample_size > options.max_sample_size)
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "fragment Sample exceeds configured max_sample_size");
        if (decode_cursor > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
            return fail(CME_STATUS_OVERFLOW, "fragment DTS exceeds the common Packet timestamp range");
        const int64_t dts = static_cast<int64_t>(decode_cursor);
        int64_t pts = 0;
        if (!add_i64(dts, composition_offset, pts))
            return fail(CME_STATUS_OVERFLOW, "fragment PTS arithmetic overflows int64_t");
        SampleRecord sample{};
        sample.info.offset = run_cursor;
        sample.info.size = sample_size;
        sample.info.dts = dts;
        sample.info.pts = pts;
        sample.info.duration = duration;
        sample.info.sample_flags = sample_flags;
        sample.info.sample_description_index = sample_description_index;
        samples.push_back(sample);
        uint64_t next_data = 0U;
        if (!add_u64(run_cursor, sample_size, next_data))
            return fail(CME_STATUS_OVERFLOW, "fragment sample data offset overflows uint64_t");
        run_cursor = next_data;
        uint64_t next_decode = 0U;
        if (!add_u64(decode_cursor, duration, next_decode))
            return fail(CME_STATUS_OVERFLOW, "fragment decode timeline overflows uint64_t");
        decode_cursor = next_decode;
        if (decode_cursor > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
            return fail(CME_STATUS_OVERFLOW, "fragment decode timeline exceeds int64_t");
    }
    if (cursor != trun.end)
        return fail(CME_STATUS_BITSTREAM_ERROR, "trun contains trailing bytes after its declared sample records");
    total_samples += sample_count;
    (void)timescale;
    return CME_STATUS_OK;
}

cme_status parse_traf(const std::vector<uint8_t>& bytes, const Box& traf, const Box& moof,
                      uint32_t& nested_seen, const Options& options,
                      const std::vector<TrackDefaults>& init_tracks,
                      uint32_t& total_samples, TrackFragmentRecord& out) {
    std::vector<Box> boxes;
    cme_status status = child_boxes(bytes, traf, nested_seen, options.max_nested_boxes, boxes);
    if (status != CME_STATUS_OK) return status;
    const Box* tfhd = nullptr;
    const Box* tfdt = nullptr;
    status = require_one(boxes, CME_MP4_FOURCC('t','f','h','d'), "traf is missing tfhd", tfhd);
    if (status != CME_STATUS_OK) return status;
    status = require_one(boxes, CME_MP4_FOURCC('t','f','d','t'), "every traf requires tfdt", tfdt);
    if (status != CME_STATUS_OK) return status;
    TrackFragmentDefaults defaults{};
    status = parse_tfhd(bytes, *tfhd, defaults);
    if (status != CME_STATUS_OK) return status;
    size_t track_index = init_tracks.size();
    for (size_t i = 0U; i < init_tracks.size(); ++i)
        if (init_tracks[i].info.track_id == defaults.track_id) track_index = i;
    if (track_index == init_tracks.size())
        return fail(CME_STATUS_BITSTREAM_ERROR, "tfhd track_ID is absent from the supplied initialization segment");
    const cme_mp4_fragment_track_info& init_track = init_tracks[track_index].info;
    const uint32_t desc_index = defaults.has_sample_description
        ? defaults.sample_description_index : init_track.default_sample_description_index;
    if (desc_index == 0U || desc_index > init_track.sample_description_count)
        return fail(CME_STATUS_BITSTREAM_ERROR, "tfhd/trex Sample Description index is out of range");
    if (defaults.duration_is_empty)
        return fail(CME_STATUS_UNSUPPORTED, "duration-is-empty Track Fragments are not supported when assembling Samples");
    uint64_t decode_cursor = 0U;
    status = parse_tfdt(bytes, *tfdt, decode_cursor);
    if (status != CME_STATUS_OK) return status;
    uint64_t run_cursor = 0U;
    bool first_run = true;
    out = {};
    out.info.track_index = static_cast<uint32_t>(track_index);
    out.info.track_id = defaults.track_id;
    out.info.sample_description_index = desc_index;
    out.media_timescale = init_track.media_timescale;
    out.handler_type = init_track.handler_type;
    out.default_base_is_moof = defaults.default_base_is_moof;
    out.info.base_decode_time = decode_cursor;
    for (const Box& box : boxes) {
        if (box.type == CME_MP4_FOURCC('s','e','n','c') ||
            box.type == CME_MP4_FOURCC('s','a','i','z') ||
            box.type == CME_MP4_FOURCC('s','a','i','o') ||
            box.type == CME_MP4_FOURCC('s','g','p','d') ||
            box.type == CME_MP4_FOURCC('s','b','g','p'))
            return fail(CME_STATUS_UNSUPPORTED, "encrypted or grouped Sample auxiliary information is outside the M3-C subset");
        if (box.type != CME_MP4_FOURCC('t','r','u','n')) continue;
        status = parse_trun(bytes, box,
            defaults.has_sample_duration ? defaults.sample_duration : init_track.default_sample_duration,
            defaults.has_sample_size ? defaults.sample_size : init_track.default_sample_size,
            defaults.has_sample_flags ? defaults.sample_flags : init_track.default_sample_flags,
            defaults.has_sample_duration || init_tracks[track_index].has_trex,
            defaults.has_sample_size || init_tracks[track_index].has_trex,
            defaults.has_sample_flags || init_tracks[track_index].has_trex,
            desc_index, static_cast<uint64_t>(moof.start), run_cursor, first_run,
            decode_cursor, init_track.media_timescale, options, total_samples, out.samples);
        if (status != CME_STATUS_OK) return status;
        first_run = false;
    }
    if (first_run || out.samples.empty())
        return fail(CME_STATUS_BITSTREAM_ERROR, "traf must contain at least one non-empty trun");
    out.info.sample_count = static_cast<uint32_t>(out.samples.size());
    return CME_STATUS_OK;
}

bool sample_in_mdat(const cme_mp4_fragment_sample_info& sample,
                    const std::vector<MdatRange>& mdats) noexcept {
    uint64_t end = 0U;
    if (!add_u64(sample.offset, sample.size, end)) return false;
    for (const MdatRange& range : mdats) {
        if (sample.size == 0U) {
            if (sample.offset >= range.begin && sample.offset <= range.end) return true;
        } else if (sample.offset >= range.begin && end <= range.end) {
            return true;
        }
    }
    return false;
}

cme_status parse_fragment_data(const std::vector<uint8_t>& bytes, const Options& options,
                               const std::vector<uint32_t>& init_brands,
                               const std::vector<TrackDefaults>& init_tracks,
                               cme_mp4_fragment_info& info,
                               std::vector<TrackFragmentRecord>& track_fragments) {
    uint32_t top_seen = 0U;
    std::vector<Box> top;
    cme_status status = parse_box_list(bytes, 0U, bytes.size(), top_seen,
                                       options.max_top_level_boxes, top);
    if (status != CME_STATUS_OK) return status;
    const Box* moof = nullptr;
    bool duplicate = false;
    moof = find_one(top, kMoof, duplicate);
    if (duplicate || moof == nullptr)
        return fail(CME_STATUS_BITSTREAM_ERROR, "media segment must contain exactly one moof");
    const Box* styp = find_one(top, kStyp, duplicate);
    if (duplicate) return fail(CME_STATUS_BITSTREAM_ERROR, "media segment contains duplicate styp Boxes");
    if (styp != nullptr && styp->start > moof->start)
        return fail(CME_STATUS_BITSTREAM_ERROR, "styp must precede moof");
    for (const Box& box : top) {
        if (box.type == kFtyp || box.type == kMoov || box.type == kMfra)
            return fail(CME_STATUS_BITSTREAM_ERROR, "media segment contains an initialization or random-access index Box");
        if (box.type != kStyp && box.type != kMoof && box.type != kMdat &&
            box.type != CME_MP4_FOURCC('s','i','d','x') &&
            box.type != CME_MP4_FOURCC('e','m','s','g') &&
            box.type != CME_MP4_FOURCC('p','r','f','t') &&
            box.type != CME_MP4_FOURCC('f','r','e','e') &&
            box.type != CME_MP4_FOURCC('s','k','i','p'))
            return fail(CME_STATUS_UNSUPPORTED, "unknown top-level Box in the fMP4 media segment");
    }
    BrandData segment_brands{};
    if (styp != nullptr) {
        status = parse_brand_box(bytes, *styp, segment_brands);
        if (status != CME_STATUS_OK) return status;
        bool intersect = false;
        for (uint32_t brand : segment_brands.all)
            if (std::find(init_brands.begin(), init_brands.end(), brand) != init_brands.end()) intersect = true;
        if (!intersect)
            return fail(CME_STATUS_BITSTREAM_ERROR, "styp brands are not compatible with the supplied ftyp");
    }

    std::vector<MdatRange> mdats;
    for (const Box& box : top) {
        if (box.type != kMdat) continue;
        if (box.start < moof->end)
            return fail(CME_STATUS_BITSTREAM_ERROR, "mdat must follow the moof Box");
        mdats.push_back({static_cast<uint64_t>(box.payload), static_cast<uint64_t>(box.end)});
    }
    if (mdats.empty()) return fail(CME_STATUS_BITSTREAM_ERROR, "media segment must contain at least one mdat Box");

    uint32_t nested_seen = 0U;
    std::vector<Box> moof_boxes;
    status = child_boxes(bytes, *moof, nested_seen, options.max_nested_boxes, moof_boxes);
    if (status != CME_STATUS_OK) return status;
    const Box* mfhd = nullptr;
    status = require_one(moof_boxes, CME_MP4_FOURCC('m','f','h','d'), "moof is missing mfhd", mfhd);
    if (status != CME_STATUS_OK) return status;
    if (mfhd->end - mfhd->payload != 8U || read_u32(bytes, mfhd->payload) != 0U)
        return fail(CME_STATUS_BITSTREAM_ERROR, "mfhd must be a version-0 FullBox with a sequence number");
    info = {};
    info.sequence_number = read_u32(bytes, mfhd->payload + 4U);
    info.moof_offset = static_cast<uint64_t>(moof->start);
    info.mdat_count = static_cast<uint32_t>(mdats.size());

    std::vector<const Box*> trafs;
    for (const Box& box : moof_boxes)
        if (box.type == CME_MP4_FOURCC('t','r','a','f')) trafs.push_back(&box);
    if (trafs.empty()) return fail(CME_STATUS_BITSTREAM_ERROR, "moof must contain at least one traf");
    if (trafs.size() > options.max_track_fragments)
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "moof Track Fragment count exceeds configured limit");
    info.track_fragment_count = static_cast<uint32_t>(trafs.size());

    std::vector<uint32_t> seen_track_ids;
    uint32_t total_samples = 0U;
    for (const Box* traf : trafs) {
        TrackFragmentRecord record{};
        status = parse_traf(bytes, *traf, *moof, nested_seen, options,
                            init_tracks, total_samples, record);
        if (status != CME_STATUS_OK) return status;
        if (std::find(seen_track_ids.begin(), seen_track_ids.end(), record.info.track_id) != seen_track_ids.end())
            return fail(CME_STATUS_BITSTREAM_ERROR, "moof contains duplicate traf entries for one track_ID");
        seen_track_ids.push_back(record.info.track_id);
        track_fragments.push_back(std::move(record));
    }
    if (track_fragments.size() > 1U) {
        for (const TrackFragmentRecord& record : track_fragments) {
            if (!record.default_base_is_moof)
                return fail(CME_STATUS_BITSTREAM_ERROR, "multi-traf movie-fragment-relative addressing requires default-base-is-moof on every traf");
        }
    }

    std::vector<std::pair<uint64_t, uint64_t>> ranges;
    for (const TrackFragmentRecord& record : track_fragments) {
        for (const SampleRecord& sample : record.samples) {
            if (!sample_in_mdat(sample.info, mdats))
                return fail(CME_STATUS_BITSTREAM_ERROR, "trun Sample data is not fully contained in one mdat payload");
            if (sample.info.size != 0U) {
                uint64_t end = 0U;
                if (!add_u64(sample.info.offset, sample.info.size, end))
                    return fail(CME_STATUS_OVERFLOW, "sample data range overflows uint64_t");
                ranges.emplace_back(sample.info.offset, end);
            }
        }
    }
    std::sort(ranges.begin(), ranges.end());
    for (size_t i = 1U; i < ranges.size(); ++i)
        if (ranges[i].first < ranges[i - 1U].second)
            return fail(CME_STATUS_BITSTREAM_ERROR, "fragment Sample data ranges overlap");
    info.sample_count = total_samples;
    return CME_STATUS_OK;
}

cme_status read_packet_bytes(cme_input* input, uint64_t expected_size, uint64_t offset,
                             uint8_t* destination, uint64_t size) {
    uint64_t saved_position = 0U;
    uint64_t actual_size = 0U;
    cme_status status = cme_input_tell(input, &saved_position);
    if (status != CME_STATUS_OK) return status;
    status = cme_input_get_size(input, &actual_size);
    if (status != CME_STATUS_OK) return status;
    if (actual_size != expected_size)
        return fail(CME_STATUS_INVALID_STATE, "Packet Input size differs from the Input used to open the fragment");
    status = cme_input_seek(input, offset);
    if (status != CME_STATUS_OK) return status;
    uint64_t total = 0U;
    while (total < size) {
        uint64_t got = 0U;
        status = cme_input_read(input, destination + static_cast<size_t>(total), size - total, &got);
        if (status == CME_STATUS_END_OF_STREAM) {
            status = fail(CME_STATUS_IO_ERROR, "input ended while reading a fragmented MP4 Sample");
            break;
        }
        if (status != CME_STATUS_OK) break;
        if (got == 0U || got > size - total) {
            status = fail(CME_STATUS_INTERNAL_ERROR, "input made invalid progress while reading a fragmented MP4 Sample");
            break;
        }
        total += got;
    }
    const cme_status restore = cme_input_seek(input, saved_position);
    if (restore != CME_STATUS_OK)
        return fail(CME_STATUS_IO_ERROR, "failed to restore Input cursor after fragmented MP4 Sample read");
    return status;
}

} // namespace

struct cme_mp4_fragment_init {
    cme_mp4_fragment_init_info info{};
    std::vector<uint32_t> brands;
    std::vector<TrackDefaults> tracks;
};

struct cme_mp4_fragment {
    uint64_t file_size{0U};
    cme_mp4_fragment_info info{};
    std::vector<TrackFragmentRecord> track_fragments;
};

extern "C" CME_API cme_status cme_mp4_fragment_init_open(
    cme_input* input, const cme_mp4_fragment_options* options,
    cme_mp4_fragment_init** out_init) {
    cme::internal::clear_diagnostic();
    if (out_init == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_init must not be null");
    *out_init = nullptr;
    if (input == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "input must not be null");
    try {
        Options selected{};
        cme_status status = parse_options(options, selected);
        if (status != CME_STATUS_OK) return status;
        std::vector<uint8_t> bytes;
        uint64_t file_size = 0U;
        status = load_input(input, selected.max_init_segment_size, bytes, file_size);
        if (status != CME_STATUS_OK) return status;
        std::unique_ptr<cme_mp4_fragment_init> created(new (std::nothrow) cme_mp4_fragment_init{});
        if (!created) return fail(CME_STATUS_OUT_OF_MEMORY, "failed to allocate fragmented MP4 initialization state");
        status = parse_init_data(bytes, selected, created->info, created->brands, created->tracks);
        if (status != CME_STATUS_OK) return status;
        *out_init = created.release();
        cme::internal::clear_diagnostic();
        return CME_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return fail(CME_STATUS_OUT_OF_MEMORY, "allocation failed while parsing fragmented MP4 initialization segment");
    } catch (...) {
        return fail(CME_STATUS_INTERNAL_ERROR, "unexpected fragmented MP4 initialization parser failure");
    }
}

extern "C" CME_API void cme_mp4_fragment_init_destroy(cme_mp4_fragment_init* init) {
    cme::internal::clear_diagnostic();
    delete init;
    cme::internal::clear_diagnostic();
}

extern "C" CME_API cme_status cme_mp4_fragment_init_get_info(
    const cme_mp4_fragment_init* init, cme_mp4_fragment_init_info* out_info) {
    cme::internal::clear_diagnostic();
    if (out_info == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_info must not be null");
    *out_info = {};
    if (init == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "init must not be null");
    *out_info = init->info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_fragment_init_get_track_count(
    const cme_mp4_fragment_init* init, uint32_t* out_count) {
    cme::internal::clear_diagnostic();
    if (out_count == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_count must not be null");
    *out_count = 0U;
    if (init == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "init must not be null");
    *out_count = static_cast<uint32_t>(init->tracks.size());
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_fragment_init_get_track(
    const cme_mp4_fragment_init* init, uint32_t track_index,
    cme_mp4_fragment_track_info* out_track) {
    cme::internal::clear_diagnostic();
    if (out_track == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_track must not be null");
    *out_track = {};
    if (init == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "init must not be null");
    if (track_index >= init->tracks.size()) return fail(CME_STATUS_OUT_OF_RANGE, "initialization Track index is out of range");
    *out_track = init->tracks[track_index].info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_fragment_open(
    cme_input* input, const cme_mp4_fragment_init* init,
    const cme_mp4_fragment_options* options, cme_mp4_fragment** out_fragment) {
    cme::internal::clear_diagnostic();
    if (out_fragment == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_fragment must not be null");
    *out_fragment = nullptr;
    if (input == nullptr || init == nullptr)
        return fail(CME_STATUS_INVALID_ARGUMENT, "input and initialization state are required");
    try {
        Options selected{};
        cme_status status = parse_options(options, selected);
        if (status != CME_STATUS_OK) return status;
        std::vector<uint8_t> bytes;
        uint64_t file_size = 0U;
        status = load_input(input, selected.max_media_segment_size, bytes, file_size);
        if (status != CME_STATUS_OK) return status;
        std::unique_ptr<cme_mp4_fragment> created(new (std::nothrow) cme_mp4_fragment{});
        if (!created) return fail(CME_STATUS_OUT_OF_MEMORY, "failed to allocate fragmented MP4 media state");
        created->file_size = file_size;
        status = parse_fragment_data(bytes, selected, init->brands, init->tracks,
                                     created->info, created->track_fragments);
        if (status != CME_STATUS_OK) return status;
        *out_fragment = created.release();
        cme::internal::clear_diagnostic();
        return CME_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return fail(CME_STATUS_OUT_OF_MEMORY, "allocation failed while parsing fragmented MP4 media segment");
    } catch (...) {
        return fail(CME_STATUS_INTERNAL_ERROR, "unexpected fragmented MP4 media parser failure");
    }
}

extern "C" CME_API void cme_mp4_fragment_destroy(cme_mp4_fragment* fragment) {
    cme::internal::clear_diagnostic();
    delete fragment;
    cme::internal::clear_diagnostic();
}

extern "C" CME_API cme_status cme_mp4_fragment_get_info(
    const cme_mp4_fragment* fragment, cme_mp4_fragment_info* out_info) {
    cme::internal::clear_diagnostic();
    if (out_info == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_info must not be null");
    *out_info = {};
    if (fragment == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "fragment must not be null");
    *out_info = fragment->info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_fragment_get_track_fragment_count(
    const cme_mp4_fragment* fragment, uint32_t* out_count) {
    cme::internal::clear_diagnostic();
    if (out_count == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_count must not be null");
    *out_count = 0U;
    if (fragment == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "fragment must not be null");
    *out_count = static_cast<uint32_t>(fragment->track_fragments.size());
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_fragment_get_track_fragment(
    const cme_mp4_fragment* fragment, uint32_t track_fragment_index,
    cme_mp4_track_fragment_info* out_track_fragment) {
    cme::internal::clear_diagnostic();
    if (out_track_fragment == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_track_fragment must not be null");
    *out_track_fragment = {};
    if (fragment == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "fragment must not be null");
    if (track_fragment_index >= fragment->track_fragments.size())
        return fail(CME_STATUS_OUT_OF_RANGE, "Track Fragment index is out of range");
    *out_track_fragment = fragment->track_fragments[track_fragment_index].info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_fragment_get_sample_count(
    const cme_mp4_fragment* fragment, uint32_t track_fragment_index,
    uint32_t* out_count) {
    cme::internal::clear_diagnostic();
    if (out_count == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_count must not be null");
    *out_count = 0U;
    if (fragment == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "fragment must not be null");
    if (track_fragment_index >= fragment->track_fragments.size())
        return fail(CME_STATUS_OUT_OF_RANGE, "Track Fragment index is out of range");
    *out_count = static_cast<uint32_t>(fragment->track_fragments[track_fragment_index].samples.size());
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_fragment_get_sample_info(
    const cme_mp4_fragment* fragment, uint32_t track_fragment_index,
    uint32_t sample_index, cme_mp4_fragment_sample_info* out_sample) {
    cme::internal::clear_diagnostic();
    if (out_sample == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_sample must not be null");
    *out_sample = {};
    if (fragment == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "fragment must not be null");
    if (track_fragment_index >= fragment->track_fragments.size())
        return fail(CME_STATUS_OUT_OF_RANGE, "Track Fragment index is out of range");
    const auto& samples = fragment->track_fragments[track_fragment_index].samples;
    if (sample_index >= samples.size()) return fail(CME_STATUS_OUT_OF_RANGE, "Sample index is out of range");
    *out_sample = samples[sample_index].info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_fragment_read_packet(
    const cme_mp4_fragment* fragment, cme_input* input,
    uint32_t track_fragment_index, uint32_t sample_index,
    cme_buffer* destination, cme_packet* out_packet) {
    cme::internal::clear_diagnostic();
    if (out_packet == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_packet must not be null");
    cme_packet_init(out_packet);
    if (destination != nullptr) (void)cme_buffer_clear(destination);
    if (fragment == nullptr || input == nullptr || destination == nullptr)
        return fail(CME_STATUS_INVALID_ARGUMENT, "fragment, input, and destination are required");
    if (track_fragment_index >= fragment->track_fragments.size())
        return fail(CME_STATUS_OUT_OF_RANGE, "Track Fragment index is out of range");
    const TrackFragmentRecord& track_fragment = fragment->track_fragments[track_fragment_index];
    if (sample_index >= track_fragment.samples.size())
        return fail(CME_STATUS_OUT_OF_RANGE, "Sample index is out of range");
    const cme_mp4_fragment_sample_info sample = track_fragment.samples[sample_index].info;
    if (sample.size > cme_buffer_max_capacity(destination))
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "destination Buffer cannot hold the fragmented MP4 Sample");
    cme_status status = cme_buffer_resize(destination, sample.size);
    if (status != CME_STATUS_OK) return status;
    if (sample.size != 0U) {
        status = read_packet_bytes(input, fragment->file_size, sample.offset,
                                   cme_buffer_data(destination), sample.size);
        if (status != CME_STATUS_OK) {
            (void)cme_buffer_clear(destination);
            cme_packet_init(out_packet);
            return status;
        }
    } else {
        uint64_t saved = 0U;
        uint64_t size = 0U;
        status = cme_input_tell(input, &saved);
        if (status == CME_STATUS_OK) status = cme_input_get_size(input, &size);
        if (status != CME_STATUS_OK || size != fragment->file_size) {
            (void)cme_buffer_clear(destination);
            return status != CME_STATUS_OK ? status : fail(CME_STATUS_INVALID_STATE, "Packet Input size differs from the Input used to open the fragment");
        }
    }
    if (track_fragment.media_timescale == 0U) {
        (void)cme_buffer_clear(destination);
        cme_packet_init(out_packet);
        return fail(CME_STATUS_INTERNAL_ERROR, "Track Fragment has an invalid media timescale");
    }
    cme_rational time_base{0, 1};
    status = cme_rational_make(1, static_cast<int64_t>(track_fragment.media_timescale), &time_base);
    if (status == CME_STATUS_OK) {
        status = cme_packet_set_timing(
            out_packet, time_base,
            cme_timestamp_from_value(sample.pts),
            cme_timestamp_from_value(sample.dts),
            cme_timestamp_from_value(static_cast<int64_t>(sample.duration)));
    }
    if (status != CME_STATUS_OK) {
        (void)cme_buffer_clear(destination);
        cme_packet_init(out_packet);
        return status;
    }
    out_packet->payload = destination;
    out_packet->stream_index = track_fragment.info.track_index;
    const bool is_video = track_fragment.handler_type == CME_MP4_FOURCC('v','i','d','e');
    out_packet->flags = (is_video && (sample.sample_flags & 0x00010000U) == 0U)
        ? CME_PACKET_FLAG_KEY_FRAME : 0U;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}
