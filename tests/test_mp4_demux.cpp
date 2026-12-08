#include "cme/mp4_demux.h"
#include "mp4_test_builder.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {
using namespace cme_test;
#define CHECK(condition) do { if (!(condition)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return false; } } while (false)
constexpr uint64_t kMdat = 8U;

cme_mp4_demux_options demux_limits() {
    cme_mp4_demux_options value{};
    value.struct_size = sizeof(value);
    value.max_samples_per_track = 1000U; value.max_total_samples = 2000U;
    value.max_chunks_per_track = 1000U; value.max_total_chunks = 2000U;
    value.max_sample_descriptions = 16U; value.max_mdat_boxes = 16U;
    value.max_top_level_boxes = 100U; value.max_packet_size = 1024U * 1024U;
    return value;
}
Bytes make_track(const Bytes& stbl, uint32_t handler = CME_MP4_FOURCC('v','i','d','e'), uint32_t id = 1U,
                 const Bytes& data_info = dinf()) {
    return trak(tkhd(0U, id, 1000U, 0U, 0U), mdhd(0U, 1000U, 1000U), hdlr(handler), stbl, data_info);
}
Bytes make_file(const Bytes& media, const Bytes& stbl, const Bytes& data_info = dinf()) {
    return file_with_mdat(media, moov(mvhd(0U, 1000U, 1000U), {make_track(stbl, CME_MP4_FOURCC('v','i','d','e'), 1U, data_info)}));
}
cme_status open_file(const Bytes& bytes, uint64_t moov_offset,
                     const cme_mp4_metadata_options* metadata = nullptr,
                     const cme_mp4_demux_options* options = nullptr, cme_mp4_demux** output = nullptr) {
    cme_input* input = nullptr;
    if (cme_input_open_memory(bytes.data(), bytes.size(), &input) != CME_STATUS_OK) return CME_STATUS_INTERNAL_ERROR;
    cme_mp4_demux* demux = nullptr;
    const cme_mp4_box moov_box = descriptor(bytes, moov_offset);
    const cme_status status = cme_mp4_demux_open(input, &moov_box, metadata, options, &demux);
    uint64_t position = 99U;
    if (cme_input_tell(input, &position) != CME_STATUS_OK || position != 0U) {
        cme_mp4_demux_destroy(demux); cme_input_destroy(input); return CME_STATUS_INTERNAL_ERROR;
    }
    if (output != nullptr) *output = demux;
    else cme_mp4_demux_destroy(demux);
    cme_input_destroy(input);
    return status;
}
cme_status expect_table(const Bytes& stbl, const cme_mp4_demux_options* options = nullptr,
                        const Bytes& data_info = dinf()) {
    const Bytes media(16, 0x5AU);
    return open_file(make_file(media, stbl, data_info), media.size() + 8U, nullptr, options);
}

bool stco_ctts_and_packets() {
    const Bytes media{0xA0U,0xA1U,0xA2U,0xB0U,0xB1U,0xC0U};
    const Bytes stbl = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),
        stts({{2U,100U},{1U,200U}}), ctts(0U,{{1U,20},{2U,10}}),
        stsc({{1U,3U,1U}}), stsz(0U,{3U,2U,1U}), chunk_offsets(false,{kMdat}));
    const Bytes bytes = make_file(media, stbl);
    cme_input* input = nullptr;
    CHECK(cme_input_open_memory(bytes.data(), bytes.size(), &input) == CME_STATUS_OK);
    CHECK(cme_input_seek(input, 2U) == CME_STATUS_OK);
    const cme_mp4_box moov_box = descriptor(bytes, media.size() + 8U);
    cme_mp4_demux* demux = nullptr;
    CHECK(cme_mp4_demux_open(input, &moov_box, nullptr, nullptr, &demux) == CME_STATUS_OK);
    uint64_t position = 0U;
    CHECK(cme_input_tell(input, &position) == CME_STATUS_OK && position == 2U);
    uint64_t count = 0U;
    CHECK(cme_mp4_demux_get_sample_count(demux,0U,&count) == CME_STATUS_OK && count == 3U);
    const uint64_t offsets[3]{8U,11U,13U};
    const uint64_t sizes[3]{3U,2U,1U};
    const int64_t dts[3]{0,100,200};
    const int64_t pts[3]{20,110,210};
    const int64_t durations[3]{100,100,200};
    for (uint64_t index = 0U; index < 3U; ++index) {
        cme_mp4_sample_info sample{};
        CHECK(cme_mp4_demux_get_sample_info(demux,0U,index,&sample) == CME_STATUS_OK);
        if (sample.offset != offsets[index] || sample.size != sizes[index]) std::printf("sample %llu offset=%llu size=%llu\n", static_cast<unsigned long long>(index), static_cast<unsigned long long>(sample.offset), static_cast<unsigned long long>(sample.size));
        CHECK(sample.offset == offsets[index] && sample.size == sizes[index]);
        CHECK(sample.dts == dts[index] && sample.pts == pts[index] && sample.duration == durations[index]);
        CHECK(sample.cts_offset == pts[index] - dts[index] && sample.chunk_index == 0U);
        CHECK(sample.sample_description_index == 1U && sample.format == CME_MP4_FOURCC('a','v','c','1'));
        CHECK(sample.data_reference_index == 1U && sample.flags == 0U);
    }
    cme_buffer* buffer = nullptr;
    CHECK(cme_buffer_create(16U,&buffer) == CME_STATUS_OK);
    cme_packet packet;
    CHECK(cme_mp4_demux_read_packet(demux,input,0U,1U,buffer,&packet) == CME_STATUS_OK);
    CHECK(cme_input_tell(input,&position) == CME_STATUS_OK && position == 2U);
    CHECK(cme_buffer_size(buffer) == 2U && cme_buffer_const_data(buffer)[0] == 0xB0U && cme_buffer_const_data(buffer)[1] == 0xB1U);
    CHECK(packet.payload == buffer && packet.stream_index == 0U && packet.flags == 0U);
    CHECK(packet.time_base.numerator == 1 && packet.time_base.denominator == 1000);
    CHECK(packet.pts.value == 110 && packet.dts.value == 100 && packet.duration.value == 100);
    CHECK(cme_packet_validate(&packet) == CME_STATUS_OK);
    cme_buffer_destroy(buffer); cme_mp4_demux_destroy(demux); cme_input_destroy(input);
    return true;
}

bool sample_description_access() {
    const Bytes media{0x10U,0x20U,0x30U,0x40U};
    const Bytes stbl = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),
        stts({{1U,40U}}), {}, stsc({{1U,1U,1U}}), stsz(0U,{2U}), chunk_offsets(false,{kMdat}));
    cme_mp4_demux* demux = nullptr;
    CHECK(open_file(make_file(media,stbl),media.size()+8U,nullptr,nullptr,&demux) == CME_STATUS_OK);

    uint32_t count = 99U;
    CHECK(cme_mp4_demux_get_sample_description_count(demux,0U,&count) == CME_STATUS_OK);
    CHECK(count == 1U);
    cme_mp4_sample_description_info info{};
    CHECK(cme_mp4_demux_get_sample_description_info(demux,0U,1U,&info) == CME_STATUS_OK);
    CHECK(info.format == CME_MP4_FOURCC('a','v','c','1'));
    CHECK(info.data_reference_index == 1U && info.size == 78U);

    cme_buffer* output = nullptr;
    CHECK(cme_buffer_create(128U,&output) == CME_STATUS_OK);
    CHECK(cme_mp4_demux_read_sample_description(demux,0U,1U,output) == CME_STATUS_OK);
    CHECK(cme_buffer_size(output) == info.size);
    const uint8_t* raw = cme_buffer_const_data(output);
    CHECK(raw != nullptr);
    CHECK(raw[0] == 0U && raw[1] == 0U && raw[2] == 0U && raw[3] == 78U);
    CHECK(raw[4] == 'a' && raw[5] == 'v' && raw[6] == 'c' && raw[7] == '1');
    CHECK(raw[14] == 0U && raw[15] == 1U);

    cme_buffer* too_small = nullptr;
    CHECK(cme_buffer_create(16U,&too_small) == CME_STATUS_OK);
    CHECK(cme_mp4_demux_read_sample_description(demux,0U,1U,too_small) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    CHECK(cme_buffer_size(too_small) == 0U);
    CHECK(cme_mp4_demux_read_sample_description(demux,0U,0U,output) == CME_STATUS_OUT_OF_RANGE);
    CHECK(cme_buffer_size(output) == 0U);
    CHECK(cme_mp4_demux_get_sample_description_info(demux,0U,2U,&info) == CME_STATUS_OUT_OF_RANGE);
    CHECK(info.format == 0U && info.size == 0U);
    count = 99U;
    CHECK(cme_mp4_demux_get_sample_description_count(demux,1U,&count) == CME_STATUS_OUT_OF_RANGE);
    CHECK(count == 0U);

    cme_buffer_destroy(too_small);
    cme_buffer_destroy(output);
    cme_mp4_demux_destroy(demux);
    return true;
}

bool co64_negative_ctts_and_multiple_chunks() {
    const Bytes media{1U,2U,3U,4U,5U,6U,7U};
    const Bytes stbl = sample_table(stsd(CME_MP4_FOURCC('m','p','4','a'),36U),
        stts({{3U,40U}}), ctts(1U,{{1U,-5},{2U,10}}),
        stsc({{1U,2U,1U},{2U,1U,1U}}), stsz(0U,{1U,2U,3U}), chunk_offsets(true,{8U,12U}));
    const Bytes bytes = file_with_mdat(media, moov(mvhd(0U,1000U,1000U),
        {make_track(stbl,CME_MP4_FOURCC('s','o','u','n'))}));
    cme_mp4_demux* demux = nullptr;
    CHECK(open_file(bytes,media.size()+8U,nullptr,nullptr,&demux) == CME_STATUS_OK);
    const int64_t expected_dts[3]{0,40,80};
    const int64_t expected_pts[3]{-5,50,90};
    for (uint64_t index=0U; index<3U; ++index) {
        cme_mp4_sample_info sample{};
        CHECK(cme_mp4_demux_get_sample_info(demux,0U,index,&sample) == CME_STATUS_OK);
        CHECK(sample.dts == expected_dts[index] && sample.pts == expected_pts[index]);
        CHECK(sample.chunk_index == (index == 2U ? 1U : 0U));
    }
    cme_mp4_demux_destroy(demux);
    return true;
}

bool uniform_sizes_and_empty_tracks() {
    const Bytes media{1U,2U,3U,4U,5U,6U,7U,8U};
    const Bytes stbl = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),
        stts({{2U,30U}}),{},stsc({{1U,2U,1U}}),stsz(4U,{},2U),chunk_offsets(false,{8U}));
    cme_mp4_demux* demux = nullptr;
    CHECK(open_file(make_file(media,stbl),media.size()+8U,nullptr,nullptr,&demux) == CME_STATUS_OK);
    cme_mp4_sample_info sample{};
    CHECK(cme_mp4_demux_get_sample_info(demux,0U,1U,&sample) == CME_STATUS_OK);
    CHECK(sample.offset == 12U && sample.size == 4U && sample.dts == 30 && sample.pts == 30 && sample.cts_offset == 0);
    cme_mp4_demux_destroy(demux);

    Bytes bytes = file_with_mdat({},moov(mvhd(0U,1000U,1000U),{make_track({})}));
    CHECK(open_file(bytes,8U) == CME_STATUS_OK);
    bytes = file_with_mdat({},moov(mvhd(0U,1000U,1000U),{make_track(default_stbl())}));
    CHECK(open_file(bytes,8U,nullptr,nullptr,&demux) == CME_STATUS_OK);
    uint64_t count = 99U;
    CHECK(cme_mp4_demux_get_sample_count(demux,0U,&count) == CME_STATUS_OK && count == 0U);
    cme_mp4_demux_destroy(demux);
    return true;
}

bool inconsistent_tables() {
    const Bytes sd = stsd(CME_MP4_FOURCC('a','v','c','1'),78U);
    CHECK(expect_table(sample_table(sd,stts({{1U,10U}}),{},stsc({{1U,2U,1U}}),stsz(0U,{1U,1U}),chunk_offsets(false,{8U}))) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(sample_table(sd,stts({{2U,10U}}),ctts(0U,{{1U,0}}),stsc({{1U,2U,1U}}),stsz(0U,{1U,1U}),chunk_offsets(false,{8U}))) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(sample_table(sd,stts({{1U,10U}}),{},stsc({{1U,2U,1U}}),stsz(0U,{1U}),chunk_offsets(false,{8U}))) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(sample_table(sd,stts({{2U,10U}}),{},stsc({{1U,1U,1U}}),stsz(0U,{1U,1U}),chunk_offsets(false,{8U}))) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(sample_table(sd,stts({{1U,10U}}),{},stsc({{1U,1U,2U}}),stsz(0U,{1U}),chunk_offsets(false,{8U}))) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(sample_table(sd,stts({{1U,10U}}),{},stsc({{2U,1U,1U}}),stsz(0U,{1U}),chunk_offsets(false,{8U}))) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(sample_table(sd,stts({{1U,0U}}),{},stsc({{1U,1U,1U}}),stsz(0U,{1U}),chunk_offsets(false,{8U}))) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(sample_table(sd,stts({{1U,10U}}),{},stsc({{1U,1U,1U}}),stsz(0U,{1U},2U),chunk_offsets(false,{8U}))) == CME_STATUS_BITSTREAM_ERROR);
    return true;
}

bool invalid_descriptions_offsets_and_duplicates() {
    const Bytes timing = stts({{1U,10U}});
    const Bytes mapping = stsc({{1U,1U,1U}});
    const Bytes sizes = stsz(0U,{1U});
    CHECK(expect_table(sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),16U),timing,{},mapping,sizes,chunk_offsets(false,{8U}))) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),timing,{},mapping,sizes,chunk_offsets(false,{100U}))) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),timing,{},mapping,sizes,chunk_offsets(true,{UINT64_MAX}))) == CME_STATUS_OVERFLOW);

    const Bytes sd = stsd(CME_MP4_FOURCC('a','v','c','1'),78U);
    Bytes duplicate = container(CME_MP4_FOURCC('s','t','b','l'),{sd,sd,timing,mapping,sizes,chunk_offsets(false,{8U})});
    CHECK(expect_table(duplicate) == CME_STATUS_BITSTREAM_ERROR);
    Bytes both = container(CME_MP4_FOURCC('s','t','b','l'),{sd,timing,mapping,sizes,chunk_offsets(false,{8U}),chunk_offsets(true,{8U})});
    CHECK(expect_table(both) == CME_STATUS_BITSTREAM_ERROR);
    Bytes compact = container(CME_MP4_FOURCC('s','t','b','l'),{sd,timing,mapping,sizes,chunk_offsets(false,{8U}),box(CME_MP4_FOURCC('s','t','z','2'),{})});
    CHECK(expect_table(compact) == CME_STATUS_UNSUPPORTED);
    CHECK(expect_table(sample_table(sd,timing,ctts(2U,{{1U,0}}),mapping,sizes,chunk_offsets(false,{8U}))) == CME_STATUS_UNSUPPORTED);
    Bytes missing = container(CME_MP4_FOURCC('s','t','b','l'),{sd,mapping,sizes,chunk_offsets(false,{8U})});
    CHECK(expect_table(missing) == CME_STATUS_BITSTREAM_ERROR);
    return true;
}

bool self_contained_data_references() {
    const Bytes stbl = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U,2U),stts({{1U,10U}}),{},
        stsc({{1U,1U,1U}}),stsz(0U,{1U}),chunk_offsets(false,{8U}));
    const Bytes references = dinf({url_data_reference(),url_data_reference()});
    const Bytes media(16,0x5AU);
    cme_mp4_demux* demux = nullptr;
    CHECK(open_file(make_file(media,stbl,references),media.size()+8U,nullptr,nullptr,&demux) == CME_STATUS_OK);
    cme_mp4_sample_info sample{};
    CHECK(cme_mp4_demux_get_sample_info(demux,0U,0U,&sample) == CME_STATUS_OK);
    CHECK(sample.data_reference_index == 2U && sample.offset == 8U && sample.size == 1U);
    cme_mp4_demux_destroy(demux);
    return true;
}

bool invalid_data_references() {
    const Bytes valid_description = stsd(CME_MP4_FOURCC('a','v','c','1'),78U);
    const Bytes stbl = sample_table(valid_description,stts({{1U,10U}}),{},
        stsc({{1U,1U,1U}}),stsz(0U,{1U}),chunk_offsets(false,{8U}));
    CHECK(expect_table(stbl,nullptr,{}) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(stbl,nullptr,container(CME_MP4_FOURCC('d','i','n','f'),{})) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(stbl,nullptr,dinf({url_data_reference(0U)})) == CME_STATUS_UNSUPPORTED);
    CHECK(expect_table(stbl,nullptr,dinf({box(CME_MP4_FOURCC('u','r','n',' '),fullbox(0U,0U,{}))})) == CME_STATUS_UNSUPPORTED);

    const Bytes bad_index = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U,2U),stts({{1U,10U}}),{},
        stsc({{1U,1U,1U}}),stsz(0U,{1U}),chunk_offsets(false,{8U}));
    CHECK(expect_table(bad_index) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(stbl,nullptr,dinf({})) == CME_STATUS_BITSTREAM_ERROR);

    Bytes duplicate_dinf = dinf();
    const Bytes second_dinf = dinf();
    duplicate_dinf.insert(duplicate_dinf.end(),second_dinf.begin(),second_dinf.end());
    CHECK(expect_table(stbl,nullptr,duplicate_dinf) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(stbl,nullptr,container(CME_MP4_FOURCC('d','i','n','f'),{dref({url_data_reference()}),dref({url_data_reference()})})) == CME_STATUS_BITSTREAM_ERROR);

    Bytes fewer = dref({url_data_reference()});
    fewer[15] = 2U;
    CHECK(expect_table(stbl,nullptr,container(CME_MP4_FOURCC('d','i','n','f'),{fewer})) == CME_STATUS_BITSTREAM_ERROR);
    Bytes more = dref({url_data_reference()});
    more[15] = 0U;
    CHECK(expect_table(stbl,nullptr,container(CME_MP4_FOURCC('d','i','n','f'),{more})) == CME_STATUS_BITSTREAM_ERROR);

    CHECK(expect_table(stbl,nullptr,dinf({url_data_reference(1U,{0U})})) == CME_STATUS_BITSTREAM_ERROR);
    CHECK(expect_table(stbl,nullptr,dinf({box(CME_MP4_FOURCC('u','r','l',' '),{})})) == CME_STATUS_BITSTREAM_ERROR);
    Bytes dref_version = dref({url_data_reference()});
    dref_version[8] = 1U;
    CHECK(expect_table(stbl,nullptr,container(CME_MP4_FOURCC('d','i','n','f'),{dref_version})) == CME_STATUS_UNSUPPORTED);
    Bytes url_version = url_data_reference();
    url_version[8] = 1U;
    CHECK(expect_table(stbl,nullptr,dinf({url_version})) == CME_STATUS_UNSUPPORTED);
    return true;
}

bool forged_moov_descriptors() {
    const Bytes media(16,0x5AU);
    const Bytes stbl = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),stts({{1U,10U}}),{},
        stsc({{1U,1U,1U}}),stsz(0U,{1U}),chunk_offsets(false,{8U}));
    const Bytes valid = make_file(media,stbl);
    const uint64_t moov_offset = media.size()+8U;
    CHECK(open_file(valid,moov_offset+8U) == CME_STATUS_INVALID_ARGUMENT);

    Bytes wrong_type = box(CME_MP4_FOURCC('m','d','a','t'),media);
    const Bytes wrong_box = box(CME_MP4_FOURCC('f','r','e','e'),{1U,2U,3U,4U});
    const Bytes movie = moov(mvhd(0U,1000U,1000U),{make_track(stbl)});
    wrong_type.insert(wrong_type.end(),wrong_box.begin(),wrong_box.end());
    wrong_type.insert(wrong_type.end(),movie.begin(),movie.end());
    CHECK(open_file(wrong_type,media.size()+8U) == CME_STATUS_INVALID_ARGUMENT);
    return true;
}

bool sample_resource_limits() {
    const Bytes media(16,1U);
    const Bytes three = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),stts({{3U,10U}}),{},
        stsc({{1U,3U,1U}}),stsz(0U,{1U,1U,1U}),chunk_offsets(false,{8U}));
    auto options = demux_limits(); options.max_samples_per_track = 2U;
    CHECK(expect_table(three,&options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    const Bytes large_packets = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),stts({{1U,10U}}),{},
        stsc({{1U,1U,1U}}),stsz(0U,{3U}),chunk_offsets(false,{8U}));
    options = demux_limits(); options.max_packet_size = 2U;
    CHECK(expect_table(large_packets,&options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    options = demux_limits(); options.max_packet_size = 0U;
    CHECK(expect_table(three,&options) == CME_STATUS_INVALID_ARGUMENT);

    const Bytes two_chunks = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),stts({{2U,10U}}),{},
        stsc({{1U,1U,1U},{2U,1U,1U}}),stsz(0U,{1U,1U}),chunk_offsets(false,{8U,9U}));
    options = demux_limits(); options.max_chunks_per_track = 1U;
    CHECK(expect_table(two_chunks,&options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);

    const Bytes one = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),stts({{1U,10U}}),{},
        stsc({{1U,1U,1U}}),stsz(0U,{1U}),chunk_offsets(false,{8U}));
    options = demux_limits(); options.max_packet_size = 0U;
    (void)one;
    options = demux_limits(); options.max_total_samples = 1U;
    Bytes tracks = file_with_mdat(media,moov(mvhd(0U,1000U,1000U),{
        make_track(one,CME_MP4_FOURCC('v','i','d','e'),1U),make_track(one,CME_MP4_FOURCC('v','i','d','e'),2U)}));
    CHECK(open_file(tracks,media.size()+8U,nullptr,&options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);

    options = demux_limits(); options.max_sample_descriptions = 1U;
    CHECK(expect_table(one,&options,dinf({url_data_reference(),url_data_reference()})) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);

    options = demux_limits(); options.max_top_level_boxes = 1U;
    CHECK(open_file(make_file(media,one),media.size()+8U,nullptr,&options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    Bytes two_mdat = box(CME_MP4_FOURCC('m','d','a','t'),{1U});
    const Bytes second_mdat = box(CME_MP4_FOURCC('m','d','a','t'),{2U});
    two_mdat.insert(two_mdat.end(),second_mdat.begin(),second_mdat.end());
    const uint64_t two_mdat_size = two_mdat.size();
    const Bytes two_mdat_moov = moov(mvhd(0U,1000U,1000U),{make_track(one)});
    two_mdat.insert(two_mdat.end(),two_mdat_moov.begin(),two_mdat_moov.end());
    options = demux_limits(); options.max_mdat_boxes = 1U;
    CHECK(open_file(two_mdat,two_mdat_size,nullptr,&options) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    cme_mp4_metadata_options metadata{};
    metadata.struct_size=sizeof(metadata); metadata.max_tracks=4U; metadata.max_nesting_depth=3U;
    metadata.max_nested_boxes=1000U; metadata.max_metadata_bytes=1024U*1024U;
    CHECK(open_file(make_file(media,one),media.size()+8U,&metadata,nullptr) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    return true;
}

bool packet_failures_and_queries() {
    const Bytes media{1U,2U,3U};
    const Bytes stbl = sample_table(stsd(CME_MP4_FOURCC('a','v','c','1'),78U),stts({{1U,10U}}),{},
        stsc({{1U,1U,1U}}),stsz(0U,{3U}),chunk_offsets(false,{8U}));
    const Bytes bytes = make_file(media,stbl);
    cme_input* input = nullptr;
    CHECK(cme_input_open_memory(bytes.data(),bytes.size(),&input) == CME_STATUS_OK);
    const cme_mp4_box moov_box = descriptor(bytes,media.size()+8U);
    cme_mp4_demux* demux = nullptr;
    CHECK(cme_mp4_demux_open(input,&moov_box,nullptr,nullptr,&demux) == CME_STATUS_OK);
    cme_mp4_sample_info sample{}; std::memset(&sample,0xFF,sizeof(sample));
    CHECK(cme_mp4_demux_get_sample_info(demux,0U,1U,&sample) == CME_STATUS_OUT_OF_RANGE && sample.offset == 0U);
    uint64_t count = 99U;
    CHECK(cme_mp4_demux_get_sample_count(demux,1U,&count) == CME_STATUS_OUT_OF_RANGE && count == 0U);

    cme_buffer* small = nullptr;
    CHECK(cme_buffer_create(1U,&small) == CME_STATUS_OK);
    cme_packet packet;
    CHECK(cme_mp4_demux_read_packet(demux,input,0U,0U,small,&packet) == CME_STATUS_BUFFER_LIMIT_EXCEEDED);
    CHECK(cme_buffer_size(small) == 0U && packet.payload == nullptr);
    cme_buffer_destroy(small);

    cme_buffer* output = nullptr;
    CHECK(cme_buffer_create(8U,&output) == CME_STATUS_OK);
    Bytes other_bytes = bytes; other_bytes.push_back(0U);
    cme_input* other = nullptr;
    CHECK(cme_input_open_memory(other_bytes.data(),other_bytes.size(),&other) == CME_STATUS_OK);
    CHECK(cme_mp4_demux_read_packet(demux,other,0U,0U,output,&packet) == CME_STATUS_INVALID_STATE);
    CHECK(cme_buffer_size(output) == 0U && packet.payload == nullptr);
    cme_input_destroy(other); cme_buffer_destroy(output); cme_mp4_demux_destroy(demux); cme_input_destroy(input);
    return true;
}
} // namespace

int main() {
    const std::vector<std::pair<const char*,bool(*)()>> tests = {
        {"stco_ctts_and_packets",stco_ctts_and_packets},
        {"sample_description_access",sample_description_access},
        {"co64_negative_ctts_and_multiple_chunks",co64_negative_ctts_and_multiple_chunks},
        {"uniform_sizes_and_empty_tracks",uniform_sizes_and_empty_tracks},
        {"inconsistent_tables",inconsistent_tables},
        {"invalid_descriptions_offsets_and_duplicates",invalid_descriptions_offsets_and_duplicates},
        {"self_contained_data_references",self_contained_data_references},
        {"invalid_data_references",invalid_data_references},
        {"forged_moov_descriptors",forged_moov_descriptors},
        {"sample_resource_limits",sample_resource_limits},
        {"packet_failures_and_queries",packet_failures_and_queries}
    };
    for (const auto& test : tests) {
        if (!test.second()) { std::printf("FAILED: %s\n",test.first); return 1; }
    }
    std::printf("MP4 demux tests passed (%zu groups)\n",tests.size());
    return 0;
}
