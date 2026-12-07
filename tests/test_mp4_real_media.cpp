#include "cme/mp4_demux.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

#define CHECK(condition) do { if (!(condition)) { \
    std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return false; \
} } while (false)

struct ExpectedSample {
    uint64_t offset;
    uint64_t size;
    int64_t timestamp;
    int64_t duration;
};

constexpr std::array<ExpectedSample,4> kVideo{{
    {1998U,210U,0,250}, {2907U,7U,250,250}, {3839U,108U,500,250}, {3947U,7U,750,250}
}};
constexpr std::array<ExpectedSample,5> kAudio{{
    {1488U,510U,0,1024}, {2208U,200U,1024,1024}, {2408U,499U,2048,1024},
    {2914U,400U,3072,1024}, {3314U,525U,4096,928}
}};

int base64_value(const char value) {
    if (value >= 'A' && value <= 'Z') return value-'A';
    if (value >= 'a' && value <= 'z') return value-'a'+26;
    if (value >= '0' && value <= '9') return value-'0'+52;
    if (value == '+') return 62;
    if (value == '/') return 63;
    return -1;
}

bool decode_base64(const std::string& encoded, std::vector<uint8_t>& decoded) {
    std::string compact;
    compact.reserve(encoded.size());
    for (const char value : encoded) {
        if (value != '\n' && value != '\r' && value != ' ' && value != '\t') compact.push_back(value);
    }
    if (compact.empty() || compact.size()%4U != 0U) return false;
    decoded.clear();
    decoded.reserve(compact.size()/4U*3U);
    for (size_t offset = 0U; offset < compact.size(); offset += 4U) {
        const bool last = offset+4U == compact.size();
        const bool pad_two = compact[offset+2U] == '=';
        const bool pad_three = compact[offset+3U] == '=';
        if ((!last && (pad_two || pad_three)) || (pad_two && !pad_three)) return false;
        const int a = base64_value(compact[offset]);
        const int b = base64_value(compact[offset+1U]);
        const int c = pad_two ? 0 : base64_value(compact[offset+2U]);
        const int d = pad_three ? 0 : base64_value(compact[offset+3U]);
        if (a < 0 || b < 0 || c < 0 || d < 0 || (pad_two && (b&15) != 0) ||
            (pad_three && !pad_two && (c&3) != 0)) return false;
        const uint32_t triple = (static_cast<uint32_t>(a) << 18U) |
            (static_cast<uint32_t>(b) << 12U) | (static_cast<uint32_t>(c) << 6U) |
            static_cast<uint32_t>(d);
        decoded.push_back(static_cast<uint8_t>(triple >> 16U));
        if (!pad_two) decoded.push_back(static_cast<uint8_t>(triple >> 8U));
        if (!pad_three) decoded.push_back(static_cast<uint8_t>(triple));
    }
    return true;
}

bool find_moov(cme_input* input, cme_mp4_box& moov) {
    cme_mp4_parser* parser = nullptr;
    CHECK(cme_mp4_open(input,nullptr,&parser) == CME_STATUS_OK);
    bool found = false;
    for (;;) {
        cme_mp4_box box{};
        const cme_status status = cme_mp4_next_box(parser,&box);
        if (status == CME_STATUS_END_OF_STREAM) break;
        if (status != CME_STATUS_OK) {
            cme_mp4_destroy(parser);
            return false;
        }
        if (box.type == CME_MP4_FOURCC('m','o','o','v')) {
            if (found) {
                cme_mp4_destroy(parser);
                return false;
            }
            moov = box;
            found = true;
        }
    }
    cme_mp4_destroy(parser);
    return found;
}

template <size_t N>
bool check_track(cme_mp4_demux* demux, cme_input* input, cme_buffer* buffer,
                 const std::vector<uint8_t>& file_bytes, const uint32_t track_index,
                 const uint32_t format, const std::array<ExpectedSample,N>& expected) {
    uint64_t count = 0U;
    CHECK(cme_mp4_demux_get_sample_count(demux,track_index,&count) == CME_STATUS_OK && count == N);
    for (size_t index = 0U; index < N; ++index) {
        cme_mp4_sample_info sample{};
        CHECK(cme_mp4_demux_get_sample_info(demux,track_index,index,&sample) == CME_STATUS_OK);
        CHECK(sample.offset == expected[index].offset && sample.size == expected[index].size);
        CHECK(sample.dts == expected[index].timestamp && sample.pts == expected[index].timestamp);
        CHECK(sample.cts_offset == 0 && sample.duration == expected[index].duration);
        CHECK(sample.sample_description_index == 1U && sample.data_reference_index == 1U);
        CHECK(sample.format == format && sample.flags == 0U);
        CHECK(expected[index].offset + expected[index].size <= file_bytes.size());

        cme_packet packet{};
        CHECK(cme_mp4_demux_read_packet(demux,input,track_index,index,buffer,&packet) == CME_STATUS_OK);
        CHECK(cme_buffer_size(buffer) == expected[index].size);
        CHECK(std::memcmp(cme_buffer_const_data(buffer),file_bytes.data()+expected[index].offset,
                          static_cast<size_t>(expected[index].size)) == 0);
        CHECK(packet.pts.value == expected[index].timestamp && packet.dts.value == expected[index].timestamp);
        CHECK(packet.duration.value == expected[index].duration && packet.stream_index == track_index);
    }
    return true;
}

bool run() {
    const std::string path = std::string(CME_TEST_FIXTURE_DIR) + "/independent_av.mp4.base64";
    std::ifstream stream(path,std::ios::binary);
    CHECK(stream.good());
    const std::string encoded{std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>()};
    std::vector<uint8_t> file_bytes;
    CHECK(decode_base64(encoded,file_bytes));
    CHECK(file_bytes.size() == 3954U);

    cme_input* input = nullptr;
    CHECK(cme_input_open_memory(file_bytes.data(),file_bytes.size(),&input) == CME_STATUS_OK);
    cme_mp4_box moov{};
    CHECK(find_moov(input,moov));
    uint64_t initial_position = 0U;
    CHECK(cme_input_tell(input,&initial_position) == CME_STATUS_OK);

    cme_mp4_movie* movie = nullptr;
    CHECK(cme_mp4_movie_open(input,&moov,nullptr,&movie) == CME_STATUS_OK);
    cme_mp4_movie_info info{};
    CHECK(cme_mp4_movie_get_info(movie,&info) == CME_STATUS_OK);
    CHECK(info.timescale == 1000U && info.duration == 1000U && info.track_count == 2U);
    cme_mp4_track_info track{};
    CHECK(cme_mp4_movie_get_track(movie,0U,&track) == CME_STATUS_OK);
    CHECK(track.track_id == 1U && track.handler_type == CME_MP4_FOURCC('v','i','d','e'));
    CHECK(track.media_timescale == 1000U && track.width_16_16 == (16U << 16U));
    CHECK(track.height_16_16 == (16U << 16U));
    CHECK(cme_mp4_movie_get_track(movie,1U,&track) == CME_STATUS_OK);
    CHECK(track.track_id == 2U && track.handler_type == CME_MP4_FOURCC('s','o','u','n'));
    CHECK(track.media_timescale == 8000U);
    cme_mp4_movie_destroy(movie);

    cme_mp4_demux* demux = nullptr;
    CHECK(cme_mp4_demux_open(input,&moov,nullptr,nullptr,&demux) == CME_STATUS_OK);
    cme_buffer* buffer = nullptr;
    CHECK(cme_buffer_create(1024U,&buffer) == CME_STATUS_OK);
    CHECK(check_track(demux,input,buffer,file_bytes,0U,CME_MP4_FOURCC('m','p','4','v'),kVideo));
    CHECK(check_track(demux,input,buffer,file_bytes,1U,CME_MP4_FOURCC('m','p','4','a'),kAudio));

    uint64_t position = 99U;
    CHECK(cme_input_tell(input,&position) == CME_STATUS_OK && position == initial_position);
    cme_buffer_destroy(buffer);
    cme_mp4_demux_destroy(demux);
    cme_input_destroy(input);
    std::puts("Independent FFmpeg-generated MP4 metadata and all 9 compressed packets verified");
    return true;
}

} // namespace

int main() {
    return run() ? 0 : 1;
}
