#include "cme/mp4_demux.h"

#include "internal/diagnostics.hpp"
#include "internal/mp4_movie.hpp"

#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

struct cme_mp4_demux {
    cme::internal::Mp4MovieData data;
};

namespace {
cme_status fail(cme_status status, const char* message) noexcept {
    return cme::internal::set_diagnostic(status, message);
}

cme_status read_packet_bytes(
    cme_input* input,
    uint64_t offset,
    uint8_t* destination,
    uint64_t size) noexcept {
    if (size == 0U) return CME_STATUS_OK;
    cme_status status = cme_input_seek(input, offset);
    if (status != CME_STATUS_OK) return status;
    uint64_t total = 0U;
    while (total < size) {
        uint64_t got = 0U;
        status = cme_input_read(input, destination + total, size - total, &got);
        if (status != CME_STATUS_OK) {
            if (status == CME_STATUS_END_OF_STREAM) {
                return fail(CME_STATUS_IO_ERROR, "input ended while reading an MP4 sample");
            }
            return status;
        }
        if (got == 0U || got > size - total) {
            return fail(CME_STATUS_INTERNAL_ERROR, "input made invalid progress while reading an MP4 sample");
        }
        total += got;
    }
    return CME_STATUS_OK;
}
} // namespace

extern "C" CME_API cme_status cme_mp4_demux_open(
    cme_input* input,
    const cme_mp4_box* moov_box,
    const cme_mp4_metadata_options* metadata_options,
    const cme_mp4_demux_options* demux_options,
    cme_mp4_demux** out_demux) {
    cme::internal::clear_diagnostic();
    if (out_demux == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_demux must not be null");
    *out_demux = nullptr;
    if (input == nullptr || moov_box == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "input and moov_box must not be null");
    }

    try {
        std::unique_ptr<cme_mp4_demux> demux(new (std::nothrow) cme_mp4_demux{});
        if (!demux) return fail(CME_STATUS_OUT_OF_MEMORY, "failed to allocate MP4 demux");
        const cme_status status = cme::internal::parse_mp4_movie(
            input, moov_box, metadata_options, demux_options, true, demux->data);
        if (status != CME_STATUS_OK) return status;
        *out_demux = demux.release();
        cme::internal::clear_diagnostic();
        return CME_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return fail(CME_STATUS_OUT_OF_MEMORY, "failed to initialize MP4 demux");
    } catch (...) {
        return fail(CME_STATUS_INTERNAL_ERROR, "unexpected MP4 demux initialization failure");
    }
}

extern "C" CME_API void cme_mp4_demux_destroy(cme_mp4_demux* demux) {
    cme::internal::clear_diagnostic();
    delete demux;
    cme::internal::clear_diagnostic();
}

extern "C" CME_API cme_status cme_mp4_demux_get_info(
    const cme_mp4_demux* demux,
    cme_mp4_movie_info* out_info) {
    cme::internal::clear_diagnostic();
    if (out_info == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_info must not be null");
    *out_info = {};
    if (demux == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "demux must not be null");
    *out_info = demux->data.info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_demux_get_track(
    const cme_mp4_demux* demux,
    const uint32_t track_index,
    cme_mp4_track_info* out_track) {
    cme::internal::clear_diagnostic();
    if (out_track == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_track must not be null");
    *out_track = {};
    if (demux == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "demux must not be null");
    if (track_index >= demux->data.tracks.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "track index is out of range");
    }
    *out_track = demux->data.tracks[track_index].info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_demux_get_sample_count(
    const cme_mp4_demux* demux,
    const uint32_t track_index,
    uint64_t* out_count) {
    cme::internal::clear_diagnostic();
    if (out_count == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_count must not be null");
    *out_count = 0U;
    if (demux == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "demux must not be null");
    if (track_index >= demux->data.tracks.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "track index is out of range");
    }
    *out_count = static_cast<uint64_t>(demux->data.tracks[track_index].samples.size());
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_demux_get_sample_info(
    const cme_mp4_demux* demux,
    const uint32_t track_index,
    const uint64_t sample_index,
    cme_mp4_sample_info* out_sample) {
    cme::internal::clear_diagnostic();
    if (out_sample == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_sample must not be null");
    *out_sample = {};
    if (demux == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "demux must not be null");
    if (track_index >= demux->data.tracks.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "track index is out of range");
    }
    const auto& samples = demux->data.tracks[track_index].samples;
    if (sample_index >= samples.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "sample index is out of range");
    }
    *out_sample = samples[static_cast<size_t>(sample_index)];
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_demux_get_sample_description_count(
    const cme_mp4_demux* demux,
    const uint32_t track_index,
    uint32_t* out_count) {
    cme::internal::clear_diagnostic();
    if (out_count == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_count must not be null");
    *out_count = 0U;
    if (demux == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "demux must not be null");
    if (track_index >= demux->data.tracks.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "track index is out of range");
    }
    *out_count = static_cast<uint32_t>(demux->data.tracks[track_index].sample_descriptions.size());
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_demux_get_sample_description_info(
    const cme_mp4_demux* demux,
    const uint32_t track_index,
    const uint32_t description_index,
    cme_mp4_sample_description_info* out_description) {
    cme::internal::clear_diagnostic();
    if (out_description == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "out_description must not be null");
    }
    *out_description = {};
    if (demux == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "demux must not be null");
    if (track_index >= demux->data.tracks.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "track index is out of range");
    }
    const auto& descriptions = demux->data.tracks[track_index].sample_descriptions;
    if (description_index == 0U || description_index > descriptions.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "Sample Description index is out of range");
    }
    *out_description = descriptions[static_cast<size_t>(description_index - 1U)].info;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_demux_read_sample_description(
    const cme_mp4_demux* demux,
    const uint32_t track_index,
    const uint32_t description_index,
    cme_buffer* destination) {
    cme::internal::clear_diagnostic();
    if (destination != nullptr) (void)cme_buffer_clear(destination);
    if (demux == nullptr || destination == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "demux and destination are required");
    }
    if (track_index >= demux->data.tracks.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "track index is out of range");
    }
    const auto& descriptions = demux->data.tracks[track_index].sample_descriptions;
    if (description_index == 0U || description_index > descriptions.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "Sample Description index is out of range");
    }
    const auto& bytes = descriptions[static_cast<size_t>(description_index - 1U)].bytes;
    const cme_status resize_status = cme_buffer_resize(destination, static_cast<uint64_t>(bytes.size()));
    if (resize_status != CME_STATUS_OK) {
        (void)cme_buffer_clear(destination);
        return fail(resize_status, "destination buffer cannot hold the Sample Entry");
    }
    if (!bytes.empty()) {
        std::memcpy(cme_buffer_data(destination), bytes.data(), bytes.size());
    }
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mp4_demux_read_packet(
    const cme_mp4_demux* demux,
    cme_input* input,
    const uint32_t track_index,
    const uint64_t sample_index,
    cme_buffer* destination,
    cme_packet* out_packet) {
    cme::internal::clear_diagnostic();
    if (out_packet == nullptr) return fail(CME_STATUS_INVALID_ARGUMENT, "out_packet must not be null");
    cme_packet_init(out_packet);
    if (destination != nullptr) (void)cme_buffer_clear(destination);
    if (demux == nullptr || input == nullptr || destination == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "demux, input, destination, and out_packet are required");
    }
    if (track_index >= demux->data.tracks.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "track index is out of range");
    }
    const auto& track = demux->data.tracks[track_index];
    if (sample_index >= track.samples.size()) {
        return fail(CME_STATUS_OUT_OF_RANGE, "sample index is out of range");
    }
    const cme_mp4_sample_info sample = track.samples[static_cast<size_t>(sample_index)];

    uint64_t saved_position = 0U;
    uint64_t input_size = 0U;
    cme_status status = cme_input_tell(input, &saved_position);
    if (status != CME_STATUS_OK) return status;
    status = cme_input_get_size(input, &input_size);
    if (status != CME_STATUS_OK) return status;
    if (input_size != demux->data.file_size) {
        return fail(CME_STATUS_INVALID_STATE, "packet input size differs from the input used at demux open");
    }
    status = cme_input_seek(input, saved_position);
    if (status != CME_STATUS_OK) return status;

    status = cme_buffer_resize(destination, sample.size);
    if (status == CME_STATUS_OK) {
        status = read_packet_bytes(input, sample.offset, cme_buffer_data(destination), sample.size);
    }
    const cme_status restore_status = cme_input_seek(input, saved_position);
    if (restore_status != CME_STATUS_OK) {
        (void)cme_buffer_clear(destination);
        cme_packet_init(out_packet);
        return fail(CME_STATUS_IO_ERROR, "failed to restore input cursor after MP4 packet read");
    }
    if (status != CME_STATUS_OK) {
        (void)cme_buffer_clear(destination);
        cme_packet_init(out_packet);
        return status;
    }

    cme_rational time_base{0, 1};
    status = cme_rational_make(1, track.info.media_timescale, &time_base);
    if (status == CME_STATUS_OK) {
        status = cme_packet_set_timing(
            out_packet,
            time_base,
            cme_timestamp_from_value(sample.pts),
            cme_timestamp_from_value(sample.dts),
            cme_timestamp_from_value(sample.duration));
    }
    if (status != CME_STATUS_OK) {
        (void)cme_buffer_clear(destination);
        cme_packet_init(out_packet);
        return status;
    }
    out_packet->payload = destination;
    out_packet->stream_index = track_index;
    out_packet->flags = 0U;
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}
