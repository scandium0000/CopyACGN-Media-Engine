#include "internal/mp4_movie.hpp"

#include "internal/checked_math.hpp"
#include "internal/diagnostics.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <utility>
#include <vector>

namespace cme::internal {
namespace {

constexpr uint32_t kDefaultMaxTracks = 256U;
constexpr uint32_t kDefaultMaxNestingDepth = 4U;
constexpr uint32_t kDefaultMaxNestedBoxes = 100000U;
constexpr uint64_t kDefaultMaxMetadataBytes = UINT64_C(64) * 1024U * 1024U;
constexpr uint32_t kDefaultMaxSamplesPerTrack = 1000000U;
constexpr uint32_t kDefaultMaxTotalSamples = 2000000U;
constexpr uint32_t kDefaultMaxChunksPerTrack = 1000000U;
constexpr uint32_t kDefaultMaxTotalChunks = 2000000U;
constexpr uint32_t kDefaultMaxSampleDescriptions = 256U;
constexpr uint32_t kDefaultMaxMdatBoxes = 1024U;
constexpr uint32_t kDefaultMaxTopLevelBoxes = 100000U;
constexpr uint64_t kDefaultMaxPacketSize = UINT64_C(64) * 1024U * 1024U;

cme_status fail(cme_status status, const char* message) noexcept {
    return set_diagnostic(status, message);
}

uint16_t read_u16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8U) | p[1]);
}
uint32_t read_u32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24U) |
           (static_cast<uint32_t>(p[1]) << 16U) |
           (static_cast<uint32_t>(p[2]) << 8U) | static_cast<uint32_t>(p[3]);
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
        if (got == 0U || got > count - total) {
            return fail(CME_STATUS_INTERNAL_ERROR, "input made invalid progress during MP4 metadata read");
        }
        total += got;
    }
    return CME_STATUS_OK;
}

bool signed_add(const int64_t left, const int64_t right, int64_t& result) noexcept {
    if (right > 0 && left > std::numeric_limits<int64_t>::max() - right) return false;
    if (right < 0 && left < std::numeric_limits<int64_t>::min() - right) return false;
    result = left + right;
    return true;
}

struct MetadataLimits {
    uint32_t max_tracks{kDefaultMaxTracks};
    uint32_t max_nesting_depth{kDefaultMaxNestingDepth};
    uint32_t max_nested_boxes{kDefaultMaxNestedBoxes};
    uint64_t max_metadata_bytes{kDefaultMaxMetadataBytes};
};
struct DemuxLimits {
    uint32_t max_samples_per_track{kDefaultMaxSamplesPerTrack};
    uint32_t max_total_samples{kDefaultMaxTotalSamples};
    uint32_t max_chunks_per_track{kDefaultMaxChunksPerTrack};
    uint32_t max_total_chunks{kDefaultMaxTotalChunks};
    uint32_t max_sample_descriptions{kDefaultMaxSampleDescriptions};
    uint32_t max_mdat_boxes{kDefaultMaxMdatBoxes};
    uint32_t max_top_level_boxes{kDefaultMaxTopLevelBoxes};
    uint64_t max_packet_size{kDefaultMaxPacketSize};
};

cme_status select_metadata_limits(const cme_mp4_metadata_options* options, MetadataLimits& limits) {
    if (options == nullptr) return CME_STATUS_OK;
    cme_mp4_metadata_options selected{};
    selected.struct_size = static_cast<uint32_t>(sizeof(selected));
    selected.max_tracks = limits.max_tracks;
    selected.max_nesting_depth = limits.max_nesting_depth;
    selected.max_nested_boxes = limits.max_nested_boxes;
    selected.max_metadata_bytes = limits.max_metadata_bytes;
    constexpr size_t required = offsetof(cme_mp4_metadata_options, max_tracks) + sizeof(uint32_t);
    if (options->struct_size < required) return fail(CME_STATUS_INVALID_ARGUMENT, "metadata options structure is too small");
    const size_t copy_size = std::min(static_cast<size_t>(options->struct_size), sizeof(selected));
    std::memcpy(&selected, options, copy_size);
    if (selected.max_tracks == 0U || selected.max_nesting_depth == 0U ||
        selected.max_nested_boxes == 0U || selected.max_metadata_bytes < 8U) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "metadata limits must be non-zero and valid");
    }
    limits.max_tracks = selected.max_tracks;
    limits.max_nesting_depth = selected.max_nesting_depth;
    limits.max_nested_boxes = selected.max_nested_boxes;
    limits.max_metadata_bytes = selected.max_metadata_bytes;
    return CME_STATUS_OK;
}

cme_status select_demux_limits(const cme_mp4_demux_options* options, DemuxLimits& limits) {
    if (options == nullptr) return CME_STATUS_OK;
    cme_mp4_demux_options selected{};
    selected.struct_size = static_cast<uint32_t>(sizeof(selected));
    selected.max_samples_per_track = limits.max_samples_per_track;
    selected.max_total_samples = limits.max_total_samples;
    selected.max_chunks_per_track = limits.max_chunks_per_track;
    selected.max_total_chunks = limits.max_total_chunks;
    selected.max_sample_descriptions = limits.max_sample_descriptions;
    selected.max_mdat_boxes = limits.max_mdat_boxes;
    selected.max_top_level_boxes = limits.max_top_level_boxes;
    selected.max_packet_size = limits.max_packet_size;
    constexpr size_t required = offsetof(cme_mp4_demux_options, max_samples_per_track) + sizeof(uint32_t);
    if (options->struct_size < required) return fail(CME_STATUS_INVALID_ARGUMENT, "demux options structure is too small");
    const size_t copy_size = std::min(static_cast<size_t>(options->struct_size), sizeof(selected));
    std::memcpy(&selected, options, copy_size);
    if (selected.max_samples_per_track == 0U || selected.max_total_samples == 0U ||
        selected.max_chunks_per_track == 0U || selected.max_total_chunks == 0U ||
        selected.max_sample_descriptions == 0U || selected.max_mdat_boxes == 0U ||
        selected.max_top_level_boxes == 0U || selected.max_packet_size == 0U) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "demux limits must be non-zero and valid");
    }
    limits.max_samples_per_track = selected.max_samples_per_track;
    limits.max_total_samples = selected.max_total_samples;
    limits.max_chunks_per_track = selected.max_chunks_per_track;
    limits.max_total_chunks = selected.max_total_chunks;
    limits.max_sample_descriptions = selected.max_sample_descriptions;
    limits.max_mdat_boxes = selected.max_mdat_boxes;
    limits.max_top_level_boxes = selected.max_top_level_boxes;
    limits.max_packet_size = selected.max_packet_size;
    return CME_STATUS_OK;
}

struct BoxView {
    uint32_t type{0U};
    uint32_t header_size{0U};
    uint64_t offset{0U};
    uint64_t size{0U};
    uint64_t payload_offset{0U};
    uint64_t payload_size{0U};
    uint64_t end{0U};
    bool extends_to_end{false};
};
struct SampleDescription {
    uint32_t format{0U};
    uint32_t data_reference_index{0U};
    uint32_t size{0U};
};
struct SttsEntry { uint32_t count{0U}; uint32_t delta{0U}; };
struct CttsEntry { uint32_t count{0U}; int64_t offset{0U}; };
struct StscEntry {
    uint32_t first_chunk{0U};
    uint32_t samples_per_chunk{0U};
    uint32_t description_index{0U};
};
struct MdatRange { uint64_t offset{0U}; uint64_t end{0U}; };
struct SampleTables {
    bool present{false};
    bool has_stsd{false};
    bool has_stts{false};
    bool has_ctts{false};
    bool has_stsc{false};
    bool has_stsz{false};
    bool has_stco{false};
    bool has_co64{false};
    std::vector<SampleDescription> descriptions;
    std::vector<SttsEntry> stts;
    std::vector<CttsEntry> ctts;
    std::vector<StscEntry> stsc;
    uint32_t uniform_sample_size{0U};
    uint32_t sample_count{0U};
    std::vector<uint32_t> sample_sizes;
    std::vector<uint64_t> chunk_offsets;
};
struct DataReference {
    bool self_contained{false};
};
struct TrackBuild {
    Mp4TrackData data;
    bool saw_tkhd{false};
    bool saw_mdhd{false};
    bool saw_hdlr{false};
    bool saw_dinf{false};
    bool has_dref{false};
    std::vector<DataReference> data_references;
    SampleTables tables;
};

} // namespace

namespace {

class MovieParser {
public:
    MovieParser(
        cme_input* input,
        const uint64_t file_size,
        const MetadataLimits& metadata_limits,
        const DemuxLimits& demux_limits,
        const bool parse_samples) noexcept
        : input_(input), file_size_(file_size), metadata_limits_(metadata_limits),
          demux_limits_(demux_limits), parse_samples_(parse_samples) {}

    cme_status run(const cme_mp4_box& moov, Mp4MovieData& out_movie) {
        cme_status status = validate_moov(moov);
        if (status != CME_STATUS_OK) return status;
        status = scan_top_level(moov);
        if (status != CME_STATUS_OK) return status;
        status = parse_moov(moov);
        if (status != CME_STATUS_OK) return status;
        if (!saw_mvhd_) return fail(CME_STATUS_BITSTREAM_ERROR, "moov is missing mvhd");
        movie_.info.track_count = static_cast<uint32_t>(movie_.tracks.size());
        movie_.file_size = file_size_;
        movie_.max_packet_size = demux_limits_.max_packet_size;
        out_movie = std::move(movie_);
        return CME_STATUS_OK;
    }

private:
    cme_status read_box(const uint64_t offset, const uint64_t parent_end, BoxView& box) {
        box = {};
        if (offset > parent_end || parent_end > file_size_) {
            return fail(CME_STATUS_INTERNAL_ERROR, "invalid internal MP4 parent bounds");
        }
        const uint64_t remaining = parent_end - offset;
        if (remaining < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated nested MP4 Box header");
        std::array<uint8_t, 16> header{};
        cme_status status = read_exact_at(input_, offset, header.data(), 8U);
        if (status != CME_STATUS_OK) return status;
        const uint32_t size32 = read_u32(header.data());
        uint64_t size = size32;
        uint32_t header_size = 8U;
        bool extends_to_end = false;
        if (size32 == 1U) {
            if (remaining < 16U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "truncated extended nested MP4 Box header");
            }
            status = read_exact_at(input_, offset + 8U, header.data() + 8U, 8U);
            if (status != CME_STATUS_OK) return status;
            size = read_u64(header.data() + 8U);
            header_size = 16U;
        } else if (size32 == 0U) {
            size = remaining;
            extends_to_end = true;
        }
        if (size < header_size) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "nested MP4 Box size is smaller than its header");
        }
        uint64_t end = 0U;
        if (!checked_add_u64(offset, size, end)) {
            return fail(CME_STATUS_OVERFLOW, "nested MP4 Box end offset overflow");
        }
        if (end > parent_end) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "nested MP4 Box extends beyond its parent");
        }
        box.type = read_u32(header.data() + 4U);
        box.header_size = header_size;
        box.offset = offset;
        box.size = size;
        box.payload_offset = offset + header_size;
        box.payload_size = size - header_size;
        box.end = end;
        box.extends_to_end = extends_to_end;
        return CME_STATUS_OK;
    }

    cme_status next_nested(uint64_t& cursor, const uint64_t parent_end, BoxView& box) {
        if (boxes_seen_ >= metadata_limits_.max_nested_boxes) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "nested MP4 Box count limit exceeded");
        }
        const cme_status status = read_box(cursor, parent_end, box);
        if (status != CME_STATUS_OK) return status;
        ++boxes_seen_;
        cursor = box.end;
        return CME_STATUS_OK;
    }

    cme_status read_payload(const BoxView& box, std::vector<uint8_t>& bytes) {
        if (box.payload_size > metadata_limits_.max_metadata_bytes) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "MP4 metadata payload exceeds configured limit");
        }
        if (!fits_size_t(box.payload_size)) {
            return fail(CME_STATUS_OVERFLOW, "MP4 metadata payload does not fit size_t");
        }
        bytes.resize(static_cast<size_t>(box.payload_size));
        if (box.payload_size == 0U) return CME_STATUS_OK;
        return read_exact_at(input_, box.payload_offset, bytes.data(), box.payload_size);
    }

    cme_status ensure_depth(const uint32_t depth) const {
        if (depth > metadata_limits_.max_nesting_depth) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "MP4 container nesting depth limit exceeded");
        }
        return CME_STATUS_OK;
    }

    cme_status validate_moov(const cme_mp4_box& moov) const {
        if (moov.type != CME_MP4_FOURCC('m','o','o','v')) {
            return fail(CME_STATUS_INVALID_ARGUMENT, "Box descriptor is not moov");
        }
        if ((moov.header_size != 8U && moov.header_size != 16U) || moov.extends_to_eof > 1U ||
            moov.size < moov.header_size || moov.offset > file_size_) {
            return fail(CME_STATUS_INVALID_ARGUMENT, "moov Box descriptor has invalid header fields");
        }
        uint64_t expected_payload_offset = 0U;
        uint64_t end = 0U;
        if (!checked_add_u64(moov.offset, moov.header_size, expected_payload_offset) ||
            !checked_add_u64(moov.offset, moov.size, end)) {
            return fail(CME_STATUS_INVALID_ARGUMENT, "moov Box descriptor offset overflow");
        }
        if (expected_payload_offset != moov.payload_offset ||
            moov.payload_size != moov.size - moov.header_size || end > file_size_) {
            return fail(CME_STATUS_INVALID_ARGUMENT, "moov Box descriptor is inconsistent or outside input");
        }
        if (moov.extends_to_eof != 0U && (moov.header_size != 8U || end != file_size_)) {
            return fail(CME_STATUS_INVALID_ARGUMENT, "size-zero moov descriptor does not end at input EOF");
        }
        if (moov.payload_size > metadata_limits_.max_metadata_bytes) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "moov payload exceeds metadata size limit");
        }
        return CME_STATUS_OK;
    }

    cme_status scan_top_level(const cme_mp4_box& moov) {
        uint64_t cursor = 0U;
        bool matched_moov = false;
        while (cursor < file_size_) {
            if (top_level_boxes_seen_ >= demux_limits_.max_top_level_boxes) {
                return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "top-level MP4 Box count limit exceeded");
            }
            BoxView box;
            const cme_status status = read_box(cursor, file_size_, box);
            if (status != CME_STATUS_OK) return status;
            ++top_level_boxes_seen_;
            if (parse_samples_ && box.type == CME_MP4_FOURCC('m','d','a','t')) {
                if (mdats_.size() >= demux_limits_.max_mdat_boxes) {
                    return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "mdat Box count limit exceeded");
                }
                mdats_.push_back({box.payload_offset, box.end});
            }
            if (box.offset == moov.offset) {
                if (box.type != moov.type || box.header_size != moov.header_size ||
                    box.size != moov.size || box.payload_offset != moov.payload_offset ||
                    box.payload_size != moov.payload_size ||
                    box.extends_to_end != (moov.extends_to_eof != 0U)) {
                    return fail(CME_STATUS_INVALID_ARGUMENT, "moov descriptor does not match top-level input structure");
                }
                matched_moov = true;
            }
            cursor = box.end;
        }
        if (!matched_moov) {
            return fail(CME_STATUS_INVALID_ARGUMENT, "moov descriptor is not part of the top-level input structure");
        }
        return CME_STATUS_OK;
    }

    cme_status parse_mvhd(const BoxView& box) {
        if (box.payload_size < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated mvhd FullBox header");
        std::array<uint8_t, 4> fullbox{};
        cme_status status = read_exact_at(input_, box.payload_offset, fullbox.data(), fullbox.size());
        if (status != CME_STATUS_OK) return status;
        const uint32_t version = fullbox[0];
        uint64_t required = 0U;
        if (version == 0U) required = 100U;
        else if (version == 1U) required = 112U;
        else return fail(CME_STATUS_UNSUPPORTED, "unsupported mvhd FullBox version");
        if (box.payload_size < required) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated mvhd payload");
        std::array<uint8_t, 112> bytes{};
        status = read_exact_at(input_, box.payload_offset, bytes.data(), required);
        if (status != CME_STATUS_OK) return status;
        const size_t timescale_offset = version == 0U ? 12U : 20U;
        const size_t duration_offset = version == 0U ? 16U : 24U;
        const uint32_t timescale = read_u32(bytes.data() + timescale_offset);
        if (timescale == 0U) return fail(CME_STATUS_BITSTREAM_ERROR, "mvhd timescale is zero");
        movie_.info.timescale = timescale;
        movie_.info.flags = read_u32(bytes.data()) & 0x00FFFFFFU;
        movie_.info.version = version;
        movie_.info.duration = version == 0U
            ? static_cast<uint64_t>(read_u32(bytes.data() + duration_offset))
            : read_u64(bytes.data() + duration_offset);
        saw_mvhd_ = true;
        return CME_STATUS_OK;
    }

    cme_status parse_tkhd(const BoxView& box, TrackBuild& track) {
        if (box.payload_size < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated tkhd FullBox header");
        std::array<uint8_t, 4> fullbox{};
        cme_status status = read_exact_at(input_, box.payload_offset, fullbox.data(), fullbox.size());
        if (status != CME_STATUS_OK) return status;
        const uint32_t version = fullbox[0];
        uint64_t required = 0U;
        if (version == 0U) required = 84U;
        else if (version == 1U) required = 96U;
        else return fail(CME_STATUS_UNSUPPORTED, "unsupported tkhd FullBox version");
        if (box.payload_size < required) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated tkhd payload");
        std::array<uint8_t, 96> bytes{};
        status = read_exact_at(input_, box.payload_offset, bytes.data(), required);
        if (status != CME_STATUS_OK) return status;
        const size_t id_offset = version == 0U ? 12U : 20U;
        const size_t duration_offset = version == 0U ? 20U : 28U;
        const size_t width_offset = version == 0U ? 76U : 88U;
        const uint32_t track_id = read_u32(bytes.data() + id_offset);
        if (track_id == 0U) return fail(CME_STATUS_BITSTREAM_ERROR, "tkhd Track ID is zero");
        track.data.info.track_id = track_id;
        track.data.info.track_flags = read_u32(bytes.data()) & 0x00FFFFFFU;
        track.data.info.track_version = version;
        track.data.info.movie_duration = version == 0U
            ? static_cast<uint64_t>(read_u32(bytes.data() + duration_offset))
            : read_u64(bytes.data() + duration_offset);
        track.data.info.width_16_16 = read_u32(bytes.data() + width_offset);
        track.data.info.height_16_16 = read_u32(bytes.data() + width_offset + 4U);
        track.saw_tkhd = true;
        return CME_STATUS_OK;
    }

    cme_status parse_mdhd(const BoxView& box, TrackBuild& track) {
        if (box.payload_size < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated mdhd FullBox header");
        std::array<uint8_t, 4> fullbox{};
        cme_status status = read_exact_at(input_, box.payload_offset, fullbox.data(), fullbox.size());
        if (status != CME_STATUS_OK) return status;
        const uint32_t version = fullbox[0];
        uint64_t required = 0U;
        if (version == 0U) required = 24U;
        else if (version == 1U) required = 36U;
        else return fail(CME_STATUS_UNSUPPORTED, "unsupported mdhd FullBox version");
        if (box.payload_size < required) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated mdhd payload");
        std::array<uint8_t, 36> bytes{};
        status = read_exact_at(input_, box.payload_offset, bytes.data(), required);
        if (status != CME_STATUS_OK) return status;
        const size_t timescale_offset = version == 0U ? 12U : 20U;
        const size_t duration_offset = version == 0U ? 16U : 24U;
        const size_t language_offset = version == 0U ? 20U : 32U;
        const uint32_t timescale = read_u32(bytes.data() + timescale_offset);
        const uint16_t language = read_u16(bytes.data() + language_offset);
        const uint16_t pre_defined = read_u16(bytes.data() + language_offset + 2U);
        if (timescale == 0U) return fail(CME_STATUS_BITSTREAM_ERROR, "mdhd timescale is zero");
        if ((language & 0x8000U) != 0U || pre_defined != 0U) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "mdhd reserved fields are non-zero");
        }
        track.data.info.media_timescale = timescale;
        track.data.info.media_version = version;
        track.data.info.media_duration = version == 0U
            ? static_cast<uint64_t>(read_u32(bytes.data() + duration_offset))
            : read_u64(bytes.data() + duration_offset);
        track.data.info.language = language;
        track.data.info.reserved = 0U;
        track.saw_mdhd = true;
        return CME_STATUS_OK;
    }

    cme_status parse_hdlr(const BoxView& box, TrackBuild& track) {
        if (box.payload_size < 24U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated hdlr payload");
        std::array<uint8_t, 24> bytes{};
        const cme_status status = read_exact_at(input_, box.payload_offset, bytes.data(), bytes.size());
        if (status != CME_STATUS_OK) return status;
        if (bytes[0] != 0U) return fail(CME_STATUS_UNSUPPORTED, "unsupported hdlr FullBox version");
        track.data.info.handler_type = read_u32(bytes.data() + 8U);
        track.saw_hdlr = true;
        return CME_STATUS_OK;
    }

    cme_status parse_stsd(const BoxView& box, TrackBuild& track) {
        std::vector<uint8_t> bytes;
        cme_status status = read_payload(box, bytes);
        if (status != CME_STATUS_OK) return status;
        if (bytes.size() < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated stsd payload");
        if (bytes[0] != 0U) return fail(CME_STATUS_UNSUPPORTED, "unsupported stsd FullBox version");
        const uint32_t count = read_u32(bytes.data() + 4U);
        if (count > demux_limits_.max_sample_descriptions) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "sample description count limit exceeded");
        }
        track.tables.descriptions.reserve(count);
        size_t cursor = 8U;
        for (uint32_t index = 0U; index < count; ++index) {
            if (bytes.size() - cursor < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated sample description entry");
            const uint32_t entry_size = read_u32(bytes.data() + cursor);
            const uint32_t format = read_u32(bytes.data() + cursor + 4U);
            if (entry_size < 16U || entry_size > bytes.size() - cursor) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "invalid sample description entry size");
            }
            const uint32_t data_reference_index = read_u16(bytes.data() + cursor + 14U);
            if (data_reference_index == 0U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "sample description data_reference_index is zero");
            }
            track.tables.descriptions.push_back({format, data_reference_index, entry_size});
            Mp4SampleDescriptionData raw_description{};
            raw_description.info.format = format;
            raw_description.info.data_reference_index = data_reference_index;
            raw_description.info.size = static_cast<uint64_t>(entry_size);
            const size_t entry_end = cursor + static_cast<size_t>(entry_size);
            raw_description.bytes.assign(bytes.data() + cursor, bytes.data() + entry_end);
            track.data.sample_descriptions.push_back(std::move(raw_description));
            cursor += entry_size;
        }
        if (cursor != bytes.size()) return fail(CME_STATUS_BITSTREAM_ERROR, "stsd entries do not exactly fill the Box");
        track.tables.has_stsd = true;
        return CME_STATUS_OK;
    }

    cme_status table_size(
        const BoxView& box,
        const uint64_t base,
        const uint32_t count,
        const uint64_t entry_size) const {
        uint64_t entries_bytes = 0U;
        uint64_t expected = 0U;
        if (!checked_mul_u64(count, entry_size, entries_bytes) ||
            !checked_add_u64(base, entries_bytes, expected)) {
            return fail(CME_STATUS_OVERFLOW, "sample table size arithmetic overflow");
        }
        if (box.payload_size != expected) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "sample table length does not match its entry count");
        }
        return CME_STATUS_OK;
    }

    cme_status parse_stts(const BoxView& box, TrackBuild& track) {
        std::vector<uint8_t> bytes;
        cme_status status = read_payload(box, bytes);
        if (status != CME_STATUS_OK) return status;
        if (bytes.size() < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated stts payload");
        if (bytes[0] != 0U) return fail(CME_STATUS_UNSUPPORTED, "unsupported stts FullBox version");
        const uint32_t count = read_u32(bytes.data() + 4U);
        if (count > demux_limits_.max_samples_per_track) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "stts entry count limit exceeded");
        }
        status = table_size(box, 8U, count, 8U);
        if (status != CME_STATUS_OK) return status;
        track.tables.stts.reserve(count);
        for (uint32_t index = 0U; index < count; ++index) {
            const uint8_t* entry = bytes.data() + 8U + static_cast<size_t>(index) * 8U;
            const SttsEntry value{read_u32(entry), read_u32(entry + 4U)};
            if (value.count == 0U || value.delta == 0U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "stts contains a zero count or sample delta");
            }
            track.tables.stts.push_back(value);
        }
        track.tables.has_stts = true;
        return CME_STATUS_OK;
    }

    cme_status parse_ctts(const BoxView& box, TrackBuild& track) {
        std::vector<uint8_t> bytes;
        cme_status status = read_payload(box, bytes);
        if (status != CME_STATUS_OK) return status;
        if (bytes.size() < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated ctts payload");
        const uint32_t version = bytes[0];
        if (version > 1U) return fail(CME_STATUS_UNSUPPORTED, "unsupported ctts FullBox version");
        const uint32_t count = read_u32(bytes.data() + 4U);
        if (count > demux_limits_.max_samples_per_track) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "ctts entry count limit exceeded");
        }
        status = table_size(box, 8U, count, 8U);
        if (status != CME_STATUS_OK) return status;
        track.tables.ctts.reserve(count);
        for (uint32_t index = 0U; index < count; ++index) {
            const uint8_t* entry = bytes.data() + 8U + static_cast<size_t>(index) * 8U;
            const uint32_t sample_count = read_u32(entry);
            if (sample_count == 0U) return fail(CME_STATUS_BITSTREAM_ERROR, "ctts contains a zero sample count");
            int64_t offset = read_u32(entry + 4U);
            if (version == 1U) offset = static_cast<int32_t>(read_u32(entry + 4U));
            track.tables.ctts.push_back({sample_count, offset});
        }
        track.tables.has_ctts = true;
        return CME_STATUS_OK;
    }

    cme_status parse_stsc(const BoxView& box, TrackBuild& track) {
        std::vector<uint8_t> bytes;
        cme_status status = read_payload(box, bytes);
        if (status != CME_STATUS_OK) return status;
        if (bytes.size() < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated stsc payload");
        if (bytes[0] != 0U) return fail(CME_STATUS_UNSUPPORTED, "unsupported stsc FullBox version");
        const uint32_t count = read_u32(bytes.data() + 4U);
        if (count > demux_limits_.max_chunks_per_track) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "stsc entry count limit exceeded");
        }
        status = table_size(box, 8U, count, 12U);
        if (status != CME_STATUS_OK) return status;
        track.tables.stsc.reserve(count);
        for (uint32_t index = 0U; index < count; ++index) {
            const uint8_t* entry = bytes.data() + 8U + static_cast<size_t>(index) * 12U;
            const StscEntry value{read_u32(entry), read_u32(entry + 4U), read_u32(entry + 8U)};
            if (value.first_chunk == 0U || value.samples_per_chunk == 0U || value.description_index == 0U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "stsc contains a zero field");
            }
            if (!track.tables.stsc.empty() && value.first_chunk <= track.tables.stsc.back().first_chunk) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "stsc first_chunk values are not strictly increasing");
            }
            track.tables.stsc.push_back(value);
        }
        track.tables.has_stsc = true;
        return CME_STATUS_OK;
    }

    cme_status parse_stsz(const BoxView& box, TrackBuild& track) {
        std::vector<uint8_t> bytes;
        cme_status status = read_payload(box, bytes);
        if (status != CME_STATUS_OK) return status;
        if (bytes.size() < 12U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated stsz payload");
        if (bytes[0] != 0U) return fail(CME_STATUS_UNSUPPORTED, "unsupported stsz FullBox version");
        const uint32_t uniform_size = read_u32(bytes.data() + 4U);
        const uint32_t sample_count = read_u32(bytes.data() + 8U);
        if (sample_count > demux_limits_.max_samples_per_track ||
            sample_count > demux_limits_.max_total_samples - total_samples_) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "sample count limit exceeded");
        }
        total_samples_ += sample_count;
        if (uniform_size > demux_limits_.max_packet_size) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "uniform sample size exceeds packet size limit");
        }
        status = table_size(box, 12U, sample_count, uniform_size == 0U ? 4U : 0U);
        if (status != CME_STATUS_OK) return status;
        track.tables.uniform_sample_size = uniform_size;
        track.tables.sample_count = sample_count;
        if (uniform_size == 0U) {
            track.tables.sample_sizes.reserve(sample_count);
            for (uint32_t index = 0U; index < sample_count; ++index) {
                const uint32_t size = read_u32(bytes.data() + 12U + static_cast<size_t>(index) * 4U);
                if (size > demux_limits_.max_packet_size) {
                    return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "sample exceeds packet size limit");
                }
                track.tables.sample_sizes.push_back(size);
            }
        }
        track.tables.has_stsz = true;
        return CME_STATUS_OK;
    }

    cme_status parse_chunk_offsets(const BoxView& box, TrackBuild& track, const bool is_co64) {
        std::vector<uint8_t> bytes;
        cme_status status = read_payload(box, bytes);
        if (status != CME_STATUS_OK) return status;
        if (bytes.size() < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated chunk offset table");
        if (bytes[0] != 0U) return fail(CME_STATUS_UNSUPPORTED, "unsupported chunk offset FullBox version");
        const uint32_t count = read_u32(bytes.data() + 4U);
        if (count > demux_limits_.max_chunks_per_track ||
            count > demux_limits_.max_total_chunks - total_chunks_) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "chunk count limit exceeded");
        }
        total_chunks_ += count;
        status = table_size(box, 8U, count, is_co64 ? 8U : 4U);
        if (status != CME_STATUS_OK) return status;
        track.tables.chunk_offsets.reserve(count);
        for (uint32_t index = 0U; index < count; ++index) {
            const uint8_t* entry = bytes.data() + 8U + static_cast<size_t>(index) * (is_co64 ? 8U : 4U);
            track.tables.chunk_offsets.push_back(is_co64 ? read_u64(entry) : read_u32(entry));
        }
        if (is_co64) track.tables.has_co64 = true;
        else track.tables.has_stco = true;
        return CME_STATUS_OK;
    }

    cme_status parse_stbl(const BoxView& box, TrackBuild& track, const uint32_t depth) {
        const cme_status depth_status = ensure_depth(depth);
        if (depth_status != CME_STATUS_OK) return depth_status;
        uint64_t cursor = box.payload_offset;
        while (cursor < box.end) {
            BoxView child;
            cme_status status = next_nested(cursor, box.end, child);
            if (status != CME_STATUS_OK) return status;
            const uint32_t type = child.type;
            if (type == CME_MP4_FOURCC('s','t','s','d')) {
                if (track.tables.has_stsd) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate stsd Box");
                status = parse_stsd(child, track);
            } else if (type == CME_MP4_FOURCC('s','t','t','s')) {
                if (track.tables.has_stts) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate stts Box");
                status = parse_stts(child, track);
            } else if (type == CME_MP4_FOURCC('c','t','t','s')) {
                if (track.tables.has_ctts) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate ctts Box");
                status = parse_ctts(child, track);
            } else if (type == CME_MP4_FOURCC('s','t','s','c')) {
                if (track.tables.has_stsc) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate stsc Box");
                status = parse_stsc(child, track);
            } else if (type == CME_MP4_FOURCC('s','t','s','z')) {
                if (track.tables.has_stsz) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate stsz Box");
                status = parse_stsz(child, track);
            } else if (type == CME_MP4_FOURCC('s','t','c','o')) {
                if (track.tables.has_stco || track.tables.has_co64) {
                    return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate chunk offset table");
                }
                status = parse_chunk_offsets(child, track, false);
            } else if (type == CME_MP4_FOURCC('c','o','6','4')) {
                if (track.tables.has_stco || track.tables.has_co64) {
                    return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate chunk offset table");
                }
                status = parse_chunk_offsets(child, track, true);
            } else if (type == CME_MP4_FOURCC('s','t','z','2')) {
                return fail(CME_STATUS_UNSUPPORTED, "compact stz2 sample sizes are not supported");
            }
            if (status != CME_STATUS_OK) return status;
        }
        track.tables.present = true;
        return CME_STATUS_OK;
    }

    cme_status parse_dref(const BoxView& box, TrackBuild& track) {
        if (box.payload_size < 8U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated dref payload");
        std::array<uint8_t, 8> header{};
        cme_status status = read_exact_at(input_, box.payload_offset, header.data(), header.size());
        if (status != CME_STATUS_OK) return status;
        if (header[0] != 0U) return fail(CME_STATUS_UNSUPPORTED, "unsupported dref FullBox version");
        const uint32_t count = read_u32(header.data() + 4U);
        if (count > demux_limits_.max_sample_descriptions) {
            return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "data reference count limit exceeded");
        }

        std::vector<DataReference> references;
        references.reserve(count);
        uint64_t cursor = box.payload_offset + 8U;
        for (uint32_t index = 0U; index < count; ++index) {
            if (cursor >= box.end) return fail(CME_STATUS_BITSTREAM_ERROR, "dref has fewer entries than declared");
            BoxView entry;
            status = next_nested(cursor, box.end, entry);
            if (status != CME_STATUS_OK) return status;
            if (entry.type != CME_MP4_FOURCC('u','r','l',' ')) {
                return fail(CME_STATUS_UNSUPPORTED, "only url data references are supported");
            }
            if (entry.payload_size < 4U) return fail(CME_STATUS_BITSTREAM_ERROR, "truncated url data reference");
            std::array<uint8_t, 4> fullbox{};
            status = read_exact_at(input_, entry.payload_offset, fullbox.data(), fullbox.size());
            if (status != CME_STATUS_OK) return status;
            if (fullbox[0] != 0U) return fail(CME_STATUS_UNSUPPORTED, "unsupported url FullBox version");
            const uint32_t flags = read_u32(fullbox.data()) & 0x00FFFFFFU;
            if (flags != 1U) {
                return fail(CME_STATUS_UNSUPPORTED, "external MP4 data references are not supported");
            }
            if (entry.payload_size != 4U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "self-contained url data reference has unexpected payload");
            }
            references.push_back({true});
        }
        if (cursor != box.end) return fail(CME_STATUS_BITSTREAM_ERROR, "dref has more entries than declared");
        track.data_references = std::move(references);
        track.has_dref = true;
        return CME_STATUS_OK;
    }

    cme_status parse_dinf(const BoxView& box, TrackBuild& track, const uint32_t depth) {
        const cme_status depth_status = ensure_depth(depth);
        if (depth_status != CME_STATUS_OK) return depth_status;
        uint64_t cursor = box.payload_offset;
        while (cursor < box.end) {
            BoxView child;
            const cme_status status = next_nested(cursor, box.end, child);
            if (status != CME_STATUS_OK) return status;
            if (child.type == CME_MP4_FOURCC('d','r','e','f')) {
                if (track.has_dref) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate dref Box");
                const cme_status dref_status = parse_dref(child, track);
                if (dref_status != CME_STATUS_OK) return dref_status;
            }
        }
        track.saw_dinf = true;
        return CME_STATUS_OK;
    }

    cme_status parse_minf(const BoxView& box, TrackBuild& track, const uint32_t depth) {
        const cme_status depth_status = ensure_depth(depth);
        if (depth_status != CME_STATUS_OK) return depth_status;
        uint64_t cursor = box.payload_offset;
        while (cursor < box.end) {
            BoxView child;
            const cme_status status = next_nested(cursor, box.end, child);
            if (status != CME_STATUS_OK) return status;
            if (child.type == CME_MP4_FOURCC('s','t','b','l')) {
                if (track.tables.present) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate stbl Box");
                const cme_status stbl_status = parse_stbl(child, track, depth + 1U);
                if (stbl_status != CME_STATUS_OK) return stbl_status;
            } else if (child.type == CME_MP4_FOURCC('d','i','n','f')) {
                if (track.saw_dinf) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate dinf Box");
                const cme_status dinf_status = parse_dinf(child, track, depth + 1U);
                if (dinf_status != CME_STATUS_OK) return dinf_status;
            }
        }
        return CME_STATUS_OK;
    }

    cme_status parse_mdia(const BoxView& box, TrackBuild& track, const uint32_t depth) {
        const cme_status depth_status = ensure_depth(depth);
        if (depth_status != CME_STATUS_OK) return depth_status;
        uint64_t cursor = box.payload_offset;
        while (cursor < box.end) {
            BoxView child;
            const cme_status status = next_nested(cursor, box.end, child);
            if (status != CME_STATUS_OK) return status;
            if (child.type == CME_MP4_FOURCC('m','d','h','d')) {
                if (track.saw_mdhd) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate mdhd Box in Track");
                const cme_status mdhd_status = parse_mdhd(child, track);
                if (mdhd_status != CME_STATUS_OK) return mdhd_status;
            } else if (child.type == CME_MP4_FOURCC('h','d','l','r')) {
                if (track.saw_hdlr) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate hdlr Box in Track");
                const cme_status hdlr_status = parse_hdlr(child, track);
                if (hdlr_status != CME_STATUS_OK) return hdlr_status;
            } else if (parse_samples_ && child.type == CME_MP4_FOURCC('m','i','n','f')) {
                const cme_status minf_status = parse_minf(child, track, depth + 1U);
                if (minf_status != CME_STATUS_OK) return minf_status;
            }
        }
        return CME_STATUS_OK;
    }

    cme_status parse_trak(const BoxView& box, const uint32_t depth, Mp4TrackData& output) {
        const cme_status depth_status = ensure_depth(depth);
        if (depth_status != CME_STATUS_OK) return depth_status;
        TrackBuild track;
        uint64_t cursor = box.payload_offset;
        while (cursor < box.end) {
            BoxView child;
            const cme_status status = next_nested(cursor, box.end, child);
            if (status != CME_STATUS_OK) return status;
            if (child.type == CME_MP4_FOURCC('t','k','h','d')) {
                if (track.saw_tkhd) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate tkhd Box in Track");
                const cme_status tkhd_status = parse_tkhd(child, track);
                if (tkhd_status != CME_STATUS_OK) return tkhd_status;
            } else if (child.type == CME_MP4_FOURCC('m','d','i','a')) {
                const cme_status mdia_status = parse_mdia(child, track, depth + 1U);
                if (mdia_status != CME_STATUS_OK) return mdia_status;
            }
        }
        if (!track.saw_tkhd || !track.saw_mdhd || !track.saw_hdlr) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "Track is missing tkhd, mdhd, or hdlr");
        }
        for (const auto& existing : movie_.tracks) {
            if (existing.info.track_id == track.data.info.track_id) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate Track ID in moov");
            }
        }
        if (parse_samples_ && track.tables.present) {
            const cme_status build_status = build_samples(track);
            if (build_status != CME_STATUS_OK) return build_status;
        }
        output = std::move(track.data);
        return CME_STATUS_OK;
    }

    cme_status parse_moov(const cme_mp4_box& moov) {
        uint64_t cursor = moov.payload_offset;
        const uint64_t end = moov.offset + moov.size;
        while (cursor < end) {
            BoxView child;
            cme_status status = next_nested(cursor, end, child);
            if (status != CME_STATUS_OK) return status;
            if (child.type == CME_MP4_FOURCC('m','v','h','d')) {
                if (saw_mvhd_) return fail(CME_STATUS_BITSTREAM_ERROR, "duplicate mvhd Box");
                status = parse_mvhd(child);
            } else if (child.type == CME_MP4_FOURCC('t','r','a','k')) {
                if (movie_.tracks.size() >= metadata_limits_.max_tracks) {
                    return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "Track count limit exceeded");
                }
                Mp4TrackData track;
                status = parse_trak(child, 1U, track);
                if (status == CME_STATUS_OK) movie_.tracks.push_back(std::move(track));
            }
            if (status != CME_STATUS_OK) return status;
        }
        return CME_STATUS_OK;
    }

    bool in_mdat(const uint64_t start, const uint64_t end) const noexcept {
        if (end < start) return false;
        for (const auto& range : mdats_) {
            if (start >= range.offset && start <= range.end && end <= range.end) return true;
        }
        return false;
    }

    cme_status build_samples(TrackBuild& track) {
        SampleTables& tables = track.tables;
        if (!tables.has_stsd || !tables.has_stts || !tables.has_stsc || !tables.has_stsz ||
            (!tables.has_stco && !tables.has_co64)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "stbl is missing a required sample table");
        }
        if (!track.saw_dinf || !track.has_dref) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "sample tables require dinf with dref");
        }
        for (const auto& description : tables.descriptions) {
            if (description.data_reference_index > track.data_references.size()) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "sample description references an invalid data reference");
            }
            if (!track.data_references[description.data_reference_index - 1U].self_contained) {
                return fail(CME_STATUS_UNSUPPORTED, "external MP4 data references are not supported");
            }
            const bool visual = track.data.info.handler_type == CME_MP4_FOURCC('v','i','d','e');
            const bool audio = track.data.info.handler_type == CME_MP4_FOURCC('s','o','u','n');
            if ((visual && description.size < 78U) || (audio && description.size < 36U)) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "sample description is too small for its Track handler");
            }
        }

        uint64_t timing_samples = 0U;
        for (const auto& entry : tables.stts) {
            if (!checked_add_u64(timing_samples, entry.count, timing_samples)) {
                return fail(CME_STATUS_OVERFLOW, "stts sample count overflow");
            }
        }
        if (timing_samples != tables.sample_count) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "stts sample count does not match stsz");
        }
        if (tables.has_ctts) {
            uint64_t composition_samples = 0U;
            for (const auto& entry : tables.ctts) {
                if (!checked_add_u64(composition_samples, entry.count, composition_samples)) {
                    return fail(CME_STATUS_OVERFLOW, "ctts sample count overflow");
                }
            }
            if (composition_samples != tables.sample_count) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "ctts sample count does not match stsz");
            }
        }

        const uint64_t chunk_count = tables.chunk_offsets.size();
        if (tables.sample_count > 0U && (chunk_count == 0U || tables.stsc.empty())) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "non-empty samples require chunks and stsc entries");
        }
        if (chunk_count > 0U) {
            if (tables.stsc.empty() || tables.stsc.front().first_chunk != 1U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "stsc must start at chunk one");
            }
        } else if (!tables.stsc.empty()) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "stsc entries exist without chunks");
        }
        for (const auto& entry : tables.stsc) {
            if (entry.first_chunk > chunk_count || entry.description_index > tables.descriptions.size()) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "stsc references an invalid chunk or sample description");
            }
        }

        auto& samples = track.data.samples;
        samples.resize(tables.sample_count);
        uint64_t sample_index = 0U;
        size_t stsc_index = 0U;
        for (uint32_t chunk_index = 0U; chunk_index < chunk_count; ++chunk_index) {
            const uint32_t chunk_number = chunk_index + 1U;
            while (stsc_index + 1U < tables.stsc.size() &&
                   tables.stsc[stsc_index + 1U].first_chunk <= chunk_number) {
                ++stsc_index;
            }
            const StscEntry& mapping = tables.stsc[stsc_index];
            if (mapping.first_chunk > chunk_number || mapping.samples_per_chunk > tables.sample_count - sample_index) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "stsc produces more samples than stsz declares");
            }
            const SampleDescription& description = tables.descriptions[mapping.description_index - 1U];
            const uint64_t chunk_start = tables.chunk_offsets[chunk_index];
            uint64_t sample_offset = chunk_start;
            for (uint32_t in_chunk = 0U; in_chunk < mapping.samples_per_chunk; ++in_chunk) {
                const uint32_t sample_size = tables.uniform_sample_size != 0U
                    ? tables.uniform_sample_size
                    : tables.sample_sizes[static_cast<size_t>(sample_index)];
                auto& sample = samples[static_cast<size_t>(sample_index)];
                sample.offset = sample_offset;
                sample.size = sample_size;
                sample.chunk_index = chunk_index;
                sample.sample_description_index = mapping.description_index;
                sample.format = description.format;
                sample.data_reference_index = description.data_reference_index;
                sample.flags = 0U;
                if (!checked_add_u64(sample_offset, sample_size, sample_offset)) {
                    return fail(CME_STATUS_OVERFLOW, "sample offset arithmetic overflow");
                }
                ++sample_index;
            }
            if (!in_mdat(chunk_start, sample_offset)) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "chunk samples do not fit inside one mdat payload");
            }
        }
        if (sample_index != tables.sample_count) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "stsc produces fewer samples than stsz declares");
        }

        uint64_t dts = 0U;
        sample_index = 0U;
        for (const auto& entry : tables.stts) {
            for (uint32_t index = 0U; index < entry.count; ++index) {
                if (dts > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
                    return fail(CME_STATUS_OVERFLOW, "decode timestamp does not fit int64_t");
                }
                auto& sample = samples[sample_index++];
                sample.dts = static_cast<int64_t>(dts);
                sample.pts = sample.dts;
                sample.cts_offset = 0U;
                sample.duration = entry.delta;
                if (!checked_add_u64(dts, entry.delta, dts)) {
                    return fail(CME_STATUS_OVERFLOW, "decode timestamp accumulation overflow");
                }
            }
        }

        if (tables.has_ctts) {
            sample_index = 0U;
            for (const auto& entry : tables.ctts) {
                for (uint32_t index = 0U; index < entry.count; ++index) {
                    auto& sample = samples[sample_index++];
                    int64_t pts = 0;
                    if (!signed_add(sample.dts, entry.offset, pts)) {
                        return fail(CME_STATUS_OVERFLOW, "presentation timestamp overflow");
                    }
                    sample.pts = pts;
                    sample.cts_offset = entry.offset;
                }
            }
        }
        return CME_STATUS_OK;
    }

    cme_input* input_;
    uint64_t file_size_;
    MetadataLimits metadata_limits_;
    DemuxLimits demux_limits_;
    bool parse_samples_;
    Mp4MovieData movie_;
    uint32_t boxes_seen_{0U};
    uint32_t top_level_boxes_seen_{0U};
    uint32_t total_samples_{0U};
    uint32_t total_chunks_{0U};
    bool saw_mvhd_{false};
    std::vector<MdatRange> mdats_;
};

} // namespace

cme_status parse_mp4_movie(
    cme_input* input,
    const cme_mp4_box* moov_box,
    const cme_mp4_metadata_options* metadata_options,
    const cme_mp4_demux_options* demux_options,
    const bool parse_sample_tables,
    Mp4MovieData& out_movie) noexcept {
    MetadataLimits metadata_limits;
    DemuxLimits demux_limits;
    cme_status status = select_metadata_limits(metadata_options, metadata_limits);
    if (status != CME_STATUS_OK) return status;
    status = select_demux_limits(demux_options, demux_limits);
    if (status != CME_STATUS_OK) return status;

    uint64_t saved_position = 0U;
    uint64_t file_size = 0U;
    status = cme_input_tell(input, &saved_position);
    if (status == CME_STATUS_UNSUPPORTED) {
        return fail(CME_STATUS_UNSUPPORTED, "MP4 movie parsing requires tell support");
    }
    if (status != CME_STATUS_OK) return status;
    status = cme_input_get_size(input, &file_size);
    if (status == CME_STATUS_UNSUPPORTED) {
        return fail(CME_STATUS_UNSUPPORTED, "MP4 movie parsing requires a known input size");
    }
    if (status != CME_STATUS_OK) return status;
    status = cme_input_seek(input, saved_position);
    if (status == CME_STATUS_UNSUPPORTED) {
        return fail(CME_STATUS_UNSUPPORTED, "MP4 movie parsing requires seek support");
    }
    if (status != CME_STATUS_OK) return status;

    try {
        MovieParser parser(input, file_size, metadata_limits, demux_limits, parse_sample_tables);
        status = parser.run(*moov_box, out_movie);
    } catch (const std::bad_alloc&) {
        status = fail(CME_STATUS_OUT_OF_MEMORY, "MP4 movie metadata allocation failed");
    } catch (...) {
        status = fail(CME_STATUS_INTERNAL_ERROR, "unexpected MP4 movie parser failure");
    }

    const cme_status restore_status = cme_input_seek(input, saved_position);
    if (restore_status != CME_STATUS_OK) {
        return fail(CME_STATUS_IO_ERROR, "failed to restore input cursor after MP4 movie parsing");
    }
    return status;
}

} // namespace cme::internal
