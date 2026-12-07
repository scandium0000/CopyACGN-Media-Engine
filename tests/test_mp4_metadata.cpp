#include "cme/mp4_metadata.h"
#include "mp4_test_builder.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
using namespace cme_test;

#define CHECK(condition) do { if (!(condition)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return false; } } while (false)

Bytes good_moov(uint8_t version = 0U) {
    return moov(mvhd(version, 1000U, version == 0U ? 5000U : UINT64_C(0x100000001)),
        {trak(tkhd(version, 1U, 5000U, 1920U << 16U, 1080U << 16U),
              mdhd(version, 90000U, version == 0U ? 450000U : UINT64_C(0x100000002)), hdlr(CME_MP4_FOURCC('v','i','d','e')))});
}

cme_mp4_metadata_options limits() {
    cme_mp4_metadata_options value{};
    value.struct_size = sizeof(value);
    value.max_tracks = 16U;
    value.max_nesting_depth = 4U;
    value.max_nested_boxes = 1000U;
    value.max_metadata_bytes = 1024U * 1024U;
    return value;
}

cme_status open_status(const Bytes& bytes, const cme_mp4_metadata_options* options = nullptr,
                       cme_mp4_movie** output = nullptr) {
    cme_input* input = nullptr;
    if (cme_input_open_memory(bytes.data(), bytes.size(), &input) != CME_STATUS_OK) return CME_STATUS_INTERNAL_ERROR;
    cme_mp4_movie* movie = nullptr;
    const cme_mp4_box moov_box = descriptor(bytes);
    const cme_status status = cme_mp4_movie_open(input, &moov_box, options, &movie);
    uint64_t position = 99U;
    if (cme_input_tell(input, &position) != CME_STATUS_OK || position != 0U) {
        cme_mp4_movie_destroy(movie); cme_input_destroy(input); return CME_STATUS_INTERNAL_ERROR;
    }
    if (output != nullptr) *output = movie;
    else cme_mp4_movie_destroy(movie);
    cme_input_destroy(input);
    return status;
}

bool normal_multi_track() {
    Bytes bytes = moov(mvhd(0U, 1000U, 8000U, 0xABCDU), {
        trak(tkhd(0U, 7U, 8000U, 0x12345678U, 0x00018000U, 0x10203U),
             mdhd(0U, 90000U, 720000U, language('u','n','d')), hdlr(CME_MP4_FOURCC('v','i','d','e'))),
        trak(tkhd(0U, 9U, 8000U, 0U, 0U), mdhd(0U, 48000U, 384000U), hdlr(CME_MP4_FOURCC('s','o','u','n')))
    });
    cme_input* input = nullptr;
    CHECK(cme_input_open_memory(bytes.data(), bytes.size(), &input) == CME_STATUS_OK);
    CHECK(cme_input_seek(input, 3U) == CME_STATUS_OK);
    cme_mp4_movie* movie = nullptr;
    const cme_mp4_box moov_box = descriptor(bytes);
    CHECK(cme_mp4_movie_open(input, &moov_box, nullptr, &movie) == CME_STATUS_OK);
    uint64_t position = 0U;
    CHECK(cme_input_tell(input, &position) == CME_STATUS_OK && position == 3U);
    cme_input_destroy(input);

    cme_mp4_movie_info info{};
    CHECK(cme_mp4_movie_get_info(movie, &info) == CME_STATUS_OK);
    CHECK(info.timescale == 1000U && info.duration == 8000U && info.track_count == 2U);
    CHECK(info.version == 0U && info.flags == 0xABCDU);
    cme_mp4_track_info track{};
    CHECK(cme_mp4_movie_get_track(movie, 0U, &track) == CME_STATUS_OK);
    CHECK(track.track_id == 7U && track.handler_type == CME_MP4_FOURCC('v','i','d','e'));
    CHECK(track.track_flags == 0x10203U && track.track_version == 0U && track.media_version == 0U);
    CHECK(track.media_timescale == 90000U && track.language == language('u','n','d'));
    CHECK(track.width_16_16 == 0x12345678U && track.height_16_16 == 0x00018000U);
    CHECK(track.movie_duration == 8000U && track.media_duration == 720000U);
    CHECK(cme_mp4_movie_get_track(movie, 1U, &track) == CME_STATUS_OK);
    CHECK(track.track_id == 9U && track.handler_type == CME_MP4_FOURCC('s','o','u','n') && track.media_timescale == 48000U);
    cme_mp4_movie_destroy(movie);
    return true;
}

bool version_one_and_unknown_boxes() {
    Bytes unknown = box(CME_MP4_FOURCC('u','u','i','d'), {1U,2U,3U});
    Bytes track = container(CME_MP4_FOURCC('t','r','a','k'), {
        unknown, tkhd(1U, 42U, UINT64_C(0x100000003), 1U, 2U),
        container(CME_MP4_FOURCC('m','d','i','a'), {
            mdhd(1U, 48000U, UINT64_C(0x100000004)), unknown, hdlr(CME_MP4_FOURCC('m','e','t','a'))})
    });
    Bytes bytes = container(CME_MP4_FOURCC('m','o','o','v'), {unknown, mvhd(1U, 90000U, UINT64_C(0x100000005)), track});
    cme_mp4_movie* movie = nullptr;
    CHECK(open_status(bytes, nullptr, &movie) == CME_STATUS_OK && movie != nullptr);
    cme_mp4_movie_info info{};
    cme_mp4_track_info track_info{};
    CHECK(cme_mp4_movie_get_info(movie, &info) == CME_STATUS_OK && info.version == 1U && info.duration == UINT64_C(0x100000005));
    CHECK(cme_mp4_movie_get_track(movie, 0U, &track_info) == CME_STATUS_OK);
    CHECK(track_info.track_version == 1U && track_info.media_version == 1U);
    CHECK(track_info.movie_duration == UINT64_C(0x100000003) && track_info.media_duration == UINT64_C(0x100000004));
    CHECK(track_info.handler_type == CME_MP4_FOURCC('m','e','t','a'));
    cme_mp4_movie_destroy(movie);
    return true;
}

bool duplicate_and_missing_fields() {
    const Bytes track_header = tkhd(0U, 1U, 10U, 0U, 0U);
    const Bytes media_header = mdhd(0U, 1000U, 10U);
    const Bytes handler = hdlr(CME_MP4_FOURCC('v','i','d','e'));
    std::vector<Bytes> cases;
    cases.push_back(container(CME_MP4_FOURCC('m','o','o','v'), {mvhd(0U,1000U,10U), mvhd(0U,1000U,10U)}));
    cases.push_back(moov(mvhd(0U,1000U,10U), {container(CME_MP4_FOURCC('t','r','a','k'), {
        track_header, track_header, container(CME_MP4_FOURCC('m','d','i','a'), {media_header, handler})})}));
    cases.push_back(moov(mvhd(0U,1000U,10U), {container(CME_MP4_FOURCC('t','r','a','k'), {
        track_header, container(CME_MP4_FOURCC('m','d','i','a'), {media_header, media_header, handler})})}));
    cases.push_back(moov(mvhd(0U,1000U,10U), {container(CME_MP4_FOURCC('t','r','a','k'), {
        track_header, container(CME_MP4_FOURCC('m','d','i','a'), {media_header, handler, handler})})}));
    cases.push_back(container(CME_MP4_FOURCC('m','o','o','v'), {}));
    cases.push_back(moov(mvhd(0U,1000U,10U), {container(CME_MP4_FOURCC('t','r','a','k'), {})}));
    for (size_t index = 0U; index < cases.size(); ++index) {
        const cme_status status = open_status(cases[index]);
        if (status != CME_STATUS_BITSTREAM_ERROR) std::printf("duplicate case %zu returned %d\n", index, static_cast<int>(status));
        CHECK(status == CME_STATUS_BITSTREAM_ERROR);
    }
    return true;
}

bool invalid_track_and_timescale() {
    CHECK(open_status(moov(mvhd(0U,0U,10U), {})) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(open_status(good_moov()) == CME_STATUS_OK);
    Bytes zero_id = moov(mvhd(0U,1000U,10U), {trak(tkhd(0U,0U,10U,0U,0U), mdhd(0U,1000U,10U), hdlr(CME_MP4_FOURCC('v','i','d','e')))});
    CHECK(open_status(zero_id) == CME_STATUS_BITSTREAM_ERROR);
    Bytes zero_media = moov(mvhd(0U,1000U,10U), {trak(tkhd(0U,1U,10U,0U,0U), mdhd(0U,0U,10U), hdlr(CME_MP4_FOURCC('v','i','d','e')))});
    CHECK(open_status(zero_media) == CME_STATUS_BITSTREAM_ERROR);
    Bytes duplicate = moov(mvhd(0U,1000U,10U), {
        trak(tkhd(0U,1U,10U,0U,0U), mdhd(0U,1000U,10U), hdlr(CME_MP4_FOURCC('v','i','d','e'))),
        trak(tkhd(0U,1U,10U,0U,0U), mdhd(0U,1000U,10U), hdlr(CME_MP4_FOURCC('s','o','u','n')))});
    CHECK(open_status(duplicate) == CME_STATUS_BITSTREAM_ERROR);
    return true;
}

bool truncated_and_unknown_versions() {
    const std::vector<Bytes> truncated = {
        box(CME_MP4_FOURCC('m','v','h','d'), {0U,0U,0U,0U}),
        box(CME_MP4_FOURCC('t','k','h','d'), {0U,0U,0U,0U}),
        box(CME_MP4_FOURCC('m','d','h','d'), {0U,0U,0U,0U}),
        box(CME_MP4_FOURCC('h','d','l','r'), {0U,0U,0U,0U})
    };
    CHECK(open_status(container(CME_MP4_FOURCC('m','o','o','v'), {truncated[0]})) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(open_status(moov(mvhd(0U,1000U,10U), {trak(truncated[1], mdhd(0U,1000U,10U), hdlr(CME_MP4_FOURCC('v','i','d','e')))})) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(open_status(moov(mvhd(0U,1000U,10U), {trak(tkhd(0U,1U,10U,0U,0U), truncated[2], hdlr(CME_MP4_FOURCC('v','i','d','e')))})) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(open_status(moov(mvhd(0U,1000U,10U), {trak(tkhd(0U,1U,10U,0U,0U), mdhd(0U,1000U,10U), truncated[3])})) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(open_status(container(CME_MP4_FOURCC('m','o','o','v'), {box(CME_MP4_FOURCC('m','v','h','d'), {2U,0U,0U,0U})})) == CME_STATUS_UNSUPPORTED);
    CHECK(open_status(moov(mvhd(0U,1000U,10U), {trak(box(CME_MP4_FOURCC('t','k','h','d'), {2U,0U,0U,0U}), mdhd(0U,1000U,10U), hdlr(CME_MP4_FOURCC('v','i','d','e')))})) == CME_STATUS_UNSUPPORTED);
    CHECK(open_status(moov(mvhd(0U,1000U,10U), {trak(tkhd(0U,1U,10U,0U,0U), box(CME_MP4_FOURCC('m','d','h','d'), {2U,0U,0U,0U}), hdlr(CME_MP4_FOURCC('v','i','d','e')))})) == CME_STATUS_UNSUPPORTED);
    return true;
}

bool reserved_language_fields() {
    Bytes bad_pad = moov(mvhd(0U,1000U,10U), {trak(tkhd(0U,1U,10U,0U,0U), mdhd(0U,1000U,10U,0x8000U), hdlr(CME_MP4_FOURCC('v','i','d','e')))});
    Bytes bad_pre = moov(mvhd(0U,1000U,10U), {trak(tkhd(0U,1U,10U,0U,0U), mdhd(0U,1000U,10U,language('e','n','g'),1U), hdlr(CME_MP4_FOURCC('v','i','d','e')))});
    CHECK(open_status(bad_pad) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(open_status(bad_pre) == CME_STATUS_BITSTREAM_ERROR);
    return true;
}

bool nested_box_boundaries() {
    std::vector<Bytes> payloads(3);
    put32(payloads[0], 4U); put32(payloads[0], CME_MP4_FOURCC('f','r','e','e'));
    put32(payloads[1], 100U); put32(payloads[1], CME_MP4_FOURCC('f','r','e','e'));
    put32(payloads[2], 1U); put32(payloads[2], CME_MP4_FOURCC('f','r','e','e')); put64(payloads[2], UINT64_MAX);
    CHECK(open_status(box(CME_MP4_FOURCC('m','o','o','v'), payloads[0])) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(open_status(box(CME_MP4_FOURCC('m','o','o','v'), payloads[1])) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(open_status(box(CME_MP4_FOURCC('m','o','o','v'), payloads[2])) == CME_STATUS_OVERFLOW);
    Bytes size_zero;
    put32(size_zero, 0U); put32(size_zero, CME_MP4_FOURCC('f','r','e','e'));
    CHECK(open_status(box(CME_MP4_FOURCC('m','o','o','v'), size_zero)) == CME_STATUS_BITSTREAM_ERROR);
    return true;
}

bool resource_limits() {
    auto options = limits();
    options.max_tracks = 1U;
    Bytes two = moov(mvhd(0U,1000U,10U), {
        trak(tkhd(0U,1U,10U,0U,0U),mdhd(0U,1000U,10U),hdlr(CME_MP4_FOURCC('v','i','d','e'))),
        trak(tkhd(0U,2U,10U,0U,0U),mdhd(0U,1000U,10U),hdlr(CME_MP4_FOURCC('s','o','u','n')))});
    CHECK(open_status(two, &options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    options = limits(); options.max_nested_boxes = 1U;
    CHECK(open_status(good_moov(), &options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    options = limits(); options.max_nesting_depth = 1U;
    CHECK(open_status(good_moov(), &options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    options = limits(); options.max_metadata_bytes = 8U;
    CHECK(open_status(good_moov(), &options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    options = limits(); options.max_tracks = 0U;
    CHECK(open_status(good_moov(), &options) == CME_STATUS_INVALID_ARGUMENT);
    cme_mp4_metadata_options short_options{};
    short_options.struct_size = offsetof(cme_mp4_metadata_options, max_nesting_depth);
    short_options.max_tracks = 1U;
    CHECK(open_status(good_moov(), &short_options) == CME_STATUS_OK);
    return true;
}

bool descriptor_and_queries() {
    Bytes bytes = good_moov();
    cme_input* input = nullptr;
    CHECK(cme_input_open_memory(bytes.data(), bytes.size(), &input) == CME_STATUS_OK);
    cme_mp4_box bad = descriptor(bytes);
    cme_mp4_movie* movie = reinterpret_cast<cme_mp4_movie*>(uintptr_t{1U});
    bad.type = CME_MP4_FOURCC('f','r','e','e');
    CHECK(cme_mp4_movie_open(input, &bad, nullptr, &movie) == CME_STATUS_INVALID_ARGUMENT && movie == nullptr);
    bad = descriptor(bytes); bad.payload_offset++;
    movie = reinterpret_cast<cme_mp4_movie*>(uintptr_t{1U});
    CHECK(cme_mp4_movie_open(input, &bad, nullptr, &movie) == CME_STATUS_INVALID_ARGUMENT && movie == nullptr);
    bad = descriptor(bytes); bad.size = bytes.size() + 1U;
    CHECK(cme_mp4_movie_open(input, &bad, nullptr, &movie) == CME_STATUS_INVALID_ARGUMENT && movie == nullptr);
    const cme_mp4_box good = descriptor(bytes);
    CHECK(cme_mp4_movie_open(input, &good, nullptr, &movie) == CME_STATUS_OK);
    cme_mp4_track_info track{};
    std::memset(&track, 0xFF, sizeof(track));
    CHECK(cme_mp4_movie_get_track(movie, 1U, &track) == CME_STATUS_OUT_OF_RANGE);
    CHECK(track.track_id == 0U && track.media_duration == 0U);
    CHECK(cme_mp4_movie_get_info(nullptr, reinterpret_cast<cme_mp4_movie_info*>(&track)) == CME_STATUS_INVALID_ARGUMENT);
    cme_mp4_movie_destroy(movie);
    cme_input_destroy(input);
    return true;
}

bool forged_moov_descriptors() {
    const Bytes movie = good_moov();
    Bytes wrong_type = box(CME_MP4_FOURCC('f','r','e','e'), {1U,2U,3U,4U});
    wrong_type.insert(wrong_type.end(), movie.begin(), movie.end());
    CHECK(open_status(wrong_type) == CME_STATUS_INVALID_ARGUMENT);

    cme_input* input = nullptr;
    CHECK(cme_input_open_memory(movie.data(), movie.size(), &input) == CME_STATUS_OK);
    const cme_mp4_box nested = descriptor(movie, 8U);
    cme_mp4_movie* result = nullptr;
    CHECK(cme_mp4_movie_open(input, &nested, nullptr, &result) == CME_STATUS_INVALID_ARGUMENT);
    CHECK(result == nullptr);
    uint64_t position = 99U;
    CHECK(cme_input_tell(input, &position) == CME_STATUS_OK && position == 0U);
    cme_input_destroy(input);
    return true;
}

struct CallbackState {
    const Bytes* bytes{};
    uint64_t position{0U};
    bool fail_restore{false};
    unsigned seeks{0U};
};
cme_status callback_read(void* opaque, uint8_t* out, uint64_t capacity, uint64_t* count) {
    auto& state = *static_cast<CallbackState*>(opaque);
    if (state.position >= state.bytes->size()) return CME_STATUS_END_OF_STREAM;
    const uint64_t amount = std::min<uint64_t>(capacity, state.bytes->size() - state.position);
    std::memcpy(out, state.bytes->data() + state.position, static_cast<size_t>(amount));
    state.position += amount; *count = amount; return CME_STATUS_OK;
}
cme_status callback_seek(void* opaque, uint64_t offset) {
    auto& state = *static_cast<CallbackState*>(opaque);
    if (state.fail_restore && state.seeks > 1U && offset == 1U) return CME_STATUS_IO_ERROR;
    ++state.seeks;
    if (offset > state.bytes->size()) return CME_STATUS_OUT_OF_RANGE;
    state.position = offset; return CME_STATUS_OK;
}
cme_status callback_tell(void* opaque, uint64_t* position) {
    *position = static_cast<CallbackState*>(opaque)->position; return CME_STATUS_OK;
}
cme_status callback_size(void* opaque, uint64_t* size) {
    *size = static_cast<CallbackState*>(opaque)->bytes->size(); return CME_STATUS_OK;
}

bool callback_capabilities_and_restore() {
    Bytes bytes = good_moov();
    CallbackState state{&bytes};
    cme_input_callbacks callbacks{};
    callbacks.struct_size = sizeof(callbacks); callbacks.user_data = &state; callbacks.read = callback_read;
    cme_input* input = nullptr;
    CHECK(cme_input_open_callbacks(&callbacks, &input) == CME_STATUS_OK);
    const cme_mp4_box moov_box = descriptor(bytes);
    cme_mp4_movie* movie = nullptr;
    CHECK(cme_mp4_movie_open(input, &moov_box, nullptr, &movie) == CME_STATUS_UNSUPPORTED && movie == nullptr);
    cme_input_destroy(input);

    callbacks.seek = callback_seek; callbacks.tell = callback_tell;
    state = CallbackState{&bytes};
    CHECK(cme_input_open_callbacks(&callbacks, &input) == CME_STATUS_OK);
    CHECK(cme_mp4_movie_open(input, &moov_box, nullptr, &movie) == CME_STATUS_UNSUPPORTED && movie == nullptr);
    cme_input_destroy(input);

    callbacks.size = callback_size; state = CallbackState{&bytes}; state.fail_restore = true;
    CHECK(cme_input_open_callbacks(&callbacks, &input) == CME_STATUS_OK);
    CHECK(cme_input_seek(input, 1U) == CME_STATUS_OK);
    CHECK(cme_mp4_movie_open(input, &moov_box, nullptr, &movie) == CME_STATUS_IO_ERROR && movie == nullptr);
    cme_input_destroy(input);
    return true;
}
} // namespace

int main() {
    const std::vector<std::pair<const char*, bool(*)()>> tests = {
        {"normal_multi_track", normal_multi_track}, {"version_one_and_unknown_boxes", version_one_and_unknown_boxes},
        {"duplicate_and_missing_fields", duplicate_and_missing_fields}, {"invalid_track_and_timescale", invalid_track_and_timescale},
        {"truncated_and_unknown_versions", truncated_and_unknown_versions}, {"reserved_language_fields", reserved_language_fields},
        {"nested_box_boundaries", nested_box_boundaries}, {"resource_limits", resource_limits},
        {"descriptor_and_queries", descriptor_and_queries}, {"forged_moov_descriptors", forged_moov_descriptors},
        {"callback_capabilities_and_restore", callback_capabilities_and_restore}
    };
    for (const auto& test : tests) {
        if (!test.second()) { std::printf("FAILED: %s\n", test.first); return 1; }
    }
    std::printf("MP4 metadata tests passed (%zu groups)\n", tests.size());
    return 0;
}
