#include "cme/mp4_fragment.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <cstddef>
#include <initializer_list>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;

void put16(Bytes& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value >> 8U));
    out.push_back(static_cast<uint8_t>(value));
}
void put32(Bytes& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value >> 24U));
    out.push_back(static_cast<uint8_t>(value >> 16U));
    out.push_back(static_cast<uint8_t>(value >> 8U));
    out.push_back(static_cast<uint8_t>(value));
}
void put64(Bytes& out, uint64_t value) {
    put32(out, static_cast<uint32_t>(value >> 32U));
    put32(out, static_cast<uint32_t>(value));
}
void patch32(Bytes& out, size_t offset, uint32_t value) {
    out[offset] = static_cast<uint8_t>(value >> 24U);
    out[offset + 1U] = static_cast<uint8_t>(value >> 16U);
    out[offset + 2U] = static_cast<uint8_t>(value >> 8U);
    out[offset + 3U] = static_cast<uint8_t>(value);
}
Bytes box(uint32_t type, const Bytes& payload) {
    Bytes out;
    put32(out, static_cast<uint32_t>(payload.size() + 8U));
    put32(out, type);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}
Bytes join(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& part : parts) out.insert(out.end(), part.begin(), part.end());
    return out;
}
uint32_t fourcc(char a, char b, char c, char d) {
    return CME_MP4_FOURCC(a, b, c, d);
}
Bytes empty_fullbox(uint32_t type) {
    Bytes payload;
    put32(payload, 0U);
    put32(payload, 0U);
    return box(type, payload);
}
Bytes make_ftyp() {
    Bytes payload;
    put32(payload, fourcc('i','s','o','6'));
    put32(payload, 0U);
    put32(payload, fourcc('i','s','o','6'));
    put32(payload, fourcc('m','p','4','1'));
    return box(fourcc('f','t','y','p'), payload);
}
Bytes make_mvhd() {
    Bytes payload;
    put32(payload, 0U); put32(payload, 0U); put32(payload, 0U);
    put32(payload, 1000U); put32(payload, 0U);
    payload.resize(80U, 0U);
    return box(fourcc('m','v','h','d'), payload);
}
Bytes make_tkhd(uint32_t track_id) {
    Bytes payload;
    put32(payload, 0x00000007U);
    put32(payload, 0U); put32(payload, 0U); put32(payload, track_id);
    put32(payload, 0U); put32(payload, 0U);
    payload.resize(80U, 0U);
    return box(fourcc('t','k','h','d'), payload);
}
Bytes make_mdhd() {
    Bytes payload;
    put32(payload, 0U); put32(payload, 0U); put32(payload, 0U);
    put32(payload, 1000U); put32(payload, 0U);
    payload.resize(24U, 0U);
    return box(fourcc('m','d','h','d'), payload);
}
Bytes make_hdlr() {
    Bytes payload;
    put32(payload, 0U); put32(payload, 0U); put32(payload, fourcc('v','i','d','e'));
    payload.insert(payload.end(), {0U, 0U, 0U, 0U, 'v', 'i', 'd', 'e', 'o', 0U});
    return box(fourcc('h','d','l','r'), payload);
}
Bytes make_stsd(uint16_t data_reference_index = 1U) {
    Bytes entry_payload(6U, 0U);
    put16(entry_payload, data_reference_index); /* data_reference_index */
    const Bytes entry = box(fourcc('a','v','c','1'), entry_payload);
    Bytes payload;
    put32(payload, 0U);
    put32(payload, 1U);
    payload.insert(payload.end(), entry.begin(), entry.end());
    return box(fourcc('s','t','s','d'), payload);
}
Bytes make_dref(bool local = true) {
    Bytes entry_payload;
    put32(entry_payload, local ? 1U : 0U); /* self-contained url flag */
    const Bytes url = box(fourcc('u','r','l',' '), entry_payload);
    Bytes payload;
    put32(payload, 0U);
    put32(payload, 1U);
    payload.insert(payload.end(), url.begin(), url.end());
    return box(fourcc('d','r','e','f'), payload);
}
Bytes make_trak(uint32_t track_id, bool local_dref, uint16_t data_reference_index) {
    const Bytes stbl = box(fourcc('s','t','b','l'), join({
        make_stsd(data_reference_index),
        empty_fullbox(fourcc('s','t','t','s')),
        empty_fullbox(fourcc('s','t','s','c')),
        [&]() { Bytes p; put32(p, 0U); put32(p, 0U); put32(p, 0U); return box(fourcc('s','t','s','z'), p); }(),
        empty_fullbox(fourcc('s','t','c','o'))
    }));
    const Bytes dinf = box(fourcc('d','i','n','f'), make_dref(local_dref));
    const Bytes minf = box(fourcc('m','i','n','f'), join({dinf, stbl}));
    const Bytes mdia = box(fourcc('m','d','i','a'), join({make_mdhd(), make_hdlr(), minf}));
    return box(fourcc('t','r','a','k'), join({make_tkhd(track_id), mdia}));
}
Bytes make_init(bool local_dref = true, bool add_trex = true,
                uint16_t data_reference_index = 1U, uint32_t track_count = 1U) {
    Bytes moov_payload = make_mvhd();
    Bytes mvex_payload;
    for (uint32_t track_id = 1U; track_id <= track_count; ++track_id) {
        const Bytes trak = make_trak(track_id, local_dref, data_reference_index);
        moov_payload.insert(moov_payload.end(), trak.begin(), trak.end());
        if (add_trex) {
            Bytes trex_payload;
            put32(trex_payload, 0U); put32(trex_payload, track_id); put32(trex_payload, 1U);
            put32(trex_payload, 1000U); put32(trex_payload, 4U); put32(trex_payload, 0U);
            const Bytes trex = box(fourcc('t','r','e','x'), trex_payload);
            mvex_payload.insert(mvex_payload.end(), trex.begin(), trex.end());
        }
    }
    const Bytes mvex = box(fourcc('m','v','e','x'), mvex_payload);
    moov_payload.insert(moov_payload.end(), mvex.begin(), mvex.end());
    const Bytes moov = box(fourcc('m','o','o','v'), moov_payload);
    return join({make_ftyp(), moov});
}

struct FragmentBuild { Bytes bytes; size_t trun_data_offset_position{0U}; };
FragmentBuild make_fragment(bool include_tfdt = true, bool include_data_offset = true,
                            bool explicit_base_offset = false, uint32_t description = 0U) {
    Bytes styp_payload;
    put32(styp_payload, fourcc('i','s','o','6')); put32(styp_payload, 0U);
    put32(styp_payload, fourcc('i','s','o','6'));
    const Bytes styp = box(fourcc('s','t','y','p'), styp_payload);

    Bytes mfhd_payload;
    put32(mfhd_payload, 0U); put32(mfhd_payload, 7U);
    const Bytes mfhd = box(fourcc('m','f','h','d'), mfhd_payload);

    Bytes tfhd_payload;
    uint32_t tfhd_flags = 0x020038U;
    if (explicit_base_offset) tfhd_flags |= 0x000001U;
    if (description != 0U) tfhd_flags |= 0x000002U;
    put32(tfhd_payload, tfhd_flags); put32(tfhd_payload, 1U);
    if (explicit_base_offset) put64(tfhd_payload, 0U);
    if (description != 0U) put32(tfhd_payload, description);
    put32(tfhd_payload, 1000U); put32(tfhd_payload, 4U); put32(tfhd_payload, 0U);
    const Bytes tfhd = box(fourcc('t','f','h','d'), tfhd_payload);

    Bytes traf_payload = tfhd;
    if (include_tfdt) {
        Bytes tfdt_payload;
        put32(tfdt_payload, 0x01000000U); put64(tfdt_payload, 90'000U);
        const Bytes tfdt = box(fourcc('t','f','d','t'), tfdt_payload);
        traf_payload.insert(traf_payload.end(), tfdt.begin(), tfdt.end());
    }

    Bytes trun_payload;
    put32(trun_payload, 0x01000F01U); /* version 1, data_offset + per-sample fields */
    put32(trun_payload, 2U);
    const size_t local_data_offset_position = trun_payload.size();
    put32(trun_payload, 0xDEADBEEFU);
    put32(trun_payload, 1000U); put32(trun_payload, 4U); put32(trun_payload, 0U); put32(trun_payload, 0xFFFFFFCEU);
    put32(trun_payload, 2000U); put32(trun_payload, 3U); put32(trun_payload, 0x00010000U); put32(trun_payload, 100U);
    if (!include_data_offset) {
        trun_payload.erase(trun_payload.begin() + static_cast<std::ptrdiff_t>(local_data_offset_position),
                           trun_payload.begin() + static_cast<std::ptrdiff_t>(local_data_offset_position + 4U));
        patch32(trun_payload, 0U, 0x01000F00U);
    }
    const Bytes trun = box(fourcc('t','r','u','n'), trun_payload);
    const size_t trun_offset_in_traf = traf_payload.size();
    traf_payload.insert(traf_payload.end(), trun.begin(), trun.end());
    const Bytes traf = box(fourcc('t','r','a','f'), traf_payload);
    const Bytes moof = box(fourcc('m','o','o','f'), join({mfhd, traf}));

    FragmentBuild built{};
    built.bytes = join({styp, moof});
    if (include_data_offset) {
        /* moof-relative: moof size plus the 8-byte mdat header. */
        const size_t absolute = styp.size() + 8U + mfhd.size() + 8U + trun_offset_in_traf + 8U + 4U + 4U;
        patch32(built.bytes, absolute, static_cast<uint32_t>(moof.size() + 8U));
        built.trun_data_offset_position = absolute;
    }
    const Bytes mdat_payload{0xAAU, 0xBBU, 0xCCU, 0xDDU, 0x11U, 0x22U, 0x33U};
    const Bytes mdat = box(fourcc('m','d','a','t'), mdat_payload);
    built.bytes.insert(built.bytes.end(), mdat.begin(), mdat.end());
    return built;
}

Bytes make_two_run_multi_mdat_fragment() {
    Bytes styp_payload;
    put32(styp_payload, fourcc('i','s','o','6')); put32(styp_payload, 0U);
    put32(styp_payload, fourcc('i','s','o','6'));
    const Bytes styp = box(fourcc('s','t','y','p'), styp_payload);
    Bytes mfhd_payload; put32(mfhd_payload, 0U); put32(mfhd_payload, 8U);
    const Bytes mfhd = box(fourcc('m','f','h','d'), mfhd_payload);
    Bytes tfhd_payload; put32(tfhd_payload, 0x020038U); put32(tfhd_payload, 1U);
    put32(tfhd_payload, 1000U); put32(tfhd_payload, 2U); put32(tfhd_payload, 0U);
    const Bytes tfhd = box(fourcc('t','f','h','d'), tfhd_payload);
    Bytes tfdt_payload; put32(tfdt_payload, 0U); put32(tfdt_payload, 500U);
    const Bytes tfdt = box(fourcc('t','f','d','t'), tfdt_payload);
    Bytes trun1_payload; put32(trun1_payload, 0x00000001U); put32(trun1_payload, 1U);
    put32(trun1_payload, 0xDEADBEEFU);
    const size_t second_offset_field = styp.size() + 8U + mfhd.size() + 8U + tfhd.size() + tfdt.size() + 8U + 4U + 4U;
    const Bytes trun1 = box(fourcc('t','r','u','n'), trun1_payload);
    Bytes trun2_payload; put32(trun2_payload, 0x00000001U); put32(trun2_payload, 1U);
    put32(trun2_payload, 0xCAFEBABEU);
    const size_t second_data_offset_position = styp.size() + 8U + mfhd.size() + 8U + tfhd.size() + tfdt.size() + trun1.size() + 8U + 4U + 4U;
    const Bytes trun2 = box(fourcc('t','r','u','n'), trun2_payload);
    const Bytes traf = box(fourcc('t','r','a','f'), join({tfhd, tfdt, trun1, trun2}));
    const Bytes moof = box(fourcc('m','o','o','f'), join({mfhd, traf}));
    Bytes output = join({styp, moof});
    patch32(output, second_offset_field, static_cast<uint32_t>(moof.size() + 8U));
    const Bytes mdat1 = box(fourcc('m','d','a','t'), Bytes{0xA1U, 0xA2U});
    const Bytes mdat2 = box(fourcc('m','d','a','t'), Bytes{0xB1U, 0xB2U});
    patch32(output, second_data_offset_position,
            static_cast<uint32_t>(moof.size() + mdat1.size() + 8U));
    output.insert(output.end(), mdat1.begin(), mdat1.end());
    output.insert(output.end(), mdat2.begin(), mdat2.end());
    return output;
}

Bytes make_two_track_fragment() {
    Bytes styp_payload; put32(styp_payload, fourcc('i','s','o','6')); put32(styp_payload, 0U);
    put32(styp_payload, fourcc('i','s','o','6'));
    const Bytes styp = box(fourcc('s','t','y','p'), styp_payload);
    Bytes mfhd_payload; put32(mfhd_payload, 0U); put32(mfhd_payload, 9U);
    const Bytes mfhd = box(fourcc('m','f','h','d'), mfhd_payload);
    auto make_traf = [&](uint32_t id, uint32_t decode_time, uint32_t marker) {
        Bytes tfhd_payload; put32(tfhd_payload, 0x020038U); put32(tfhd_payload, id);
        put32(tfhd_payload, 1000U); put32(tfhd_payload, 2U); put32(tfhd_payload, 0U);
        const Bytes tfhd = box(fourcc('t','f','h','d'), tfhd_payload);
        Bytes tfdt_payload; put32(tfdt_payload, 0U); put32(tfdt_payload, decode_time);
        const Bytes tfdt = box(fourcc('t','f','d','t'), tfdt_payload);
        Bytes trun_payload; put32(trun_payload, 1U); put32(trun_payload, 1U); put32(trun_payload, marker);
        const Bytes trun = box(fourcc('t','r','u','n'), trun_payload);
        return join({tfhd, tfdt, trun});
    };
    Bytes traf1_payload = make_traf(1U, 100U, 0xDEADBEEFU);
    Bytes traf2_payload = make_traf(2U, 200U, 0xCAFEBABEU);
    const Bytes traf1 = box(fourcc('t','r','a','f'), traf1_payload);
    const Bytes traf2 = box(fourcc('t','r','a','f'), traf2_payload);
    const Bytes moof = box(fourcc('m','o','o','f'), join({mfhd, traf1, traf2}));
    Bytes output = join({styp, moof});
    const size_t offset1 = styp.size() + 8U + mfhd.size() + 8U + 28U + 16U + 8U + 4U + 4U;
    const size_t offset2 = styp.size() + 8U + mfhd.size() + traf1.size() + 8U + 28U + 16U + 8U + 4U + 4U;
    patch32(output, offset1, static_cast<uint32_t>(moof.size() + 8U));
    patch32(output, offset2, static_cast<uint32_t>(moof.size() + 10U));
    const Bytes mdat = box(fourcc('m','d','a','t'), Bytes{0x31U, 0x32U, 0x41U, 0x42U});
    output.insert(output.end(), mdat.begin(), mdat.end());
    return output;
}

cme_input* make_input(const Bytes& data) {
    cme_input* input = nullptr;
    if (cme_input_open_memory(data.data(), static_cast<uint64_t>(data.size()), &input) != CME_STATUS_OK) return nullptr;
    return input;
}

int valid_fragment_and_packet_read() {
    const Bytes init_bytes = make_init();
    cme_input* init_input = make_input(init_bytes);
    if (init_input == nullptr) return 1;
    if (cme_input_seek(init_input, 5U) != CME_STATUS_OK) { cme_input_destroy(init_input); return 2; }
    cme_mp4_fragment_init* init = nullptr;
    if (cme_mp4_fragment_init_open(init_input, nullptr, &init) != CME_STATUS_OK || init == nullptr) {
        cme_input_destroy(init_input); return 3;
    }
    uint64_t position = 0U;
    if (cme_input_tell(init_input, &position) != CME_STATUS_OK || position != 5U) {
        cme_mp4_fragment_init_destroy(init); cme_input_destroy(init_input); return 4;
    }
    cme_mp4_fragment_init_info init_info{};
    cme_mp4_fragment_track_info init_track{};
    if (cme_mp4_fragment_init_get_info(init, &init_info) != CME_STATUS_OK ||
        init_info.movie.timescale != 1000U || init_info.movie.track_count != 1U ||
        cme_mp4_fragment_init_get_track(init, 0U, &init_track) != CME_STATUS_OK ||
        init_track.track_id != 1U || init_track.media_timescale != 1000U ||
        init_track.sample_description_count != 1U || init_track.default_sample_description_index != 1U) {
        cme_mp4_fragment_init_destroy(init); cme_input_destroy(init_input); return 5;
    }
    cme_input_destroy(init_input);

    FragmentBuild built = make_fragment();
    cme_input* media_input = make_input(built.bytes);
    if (media_input == nullptr) { cme_mp4_fragment_init_destroy(init); return 6; }
    if (cme_input_seek(media_input, 3U) != CME_STATUS_OK) {
        cme_input_destroy(media_input); cme_mp4_fragment_init_destroy(init); return 7;
    }
    cme_mp4_fragment* fragment = nullptr;
    if (cme_mp4_fragment_open(media_input, init, nullptr, &fragment) != CME_STATUS_OK || fragment == nullptr) {
        cme_input_destroy(media_input); cme_mp4_fragment_init_destroy(init); return 8;
    }
    if (cme_input_tell(media_input, &position) != CME_STATUS_OK || position != 3U) {
        cme_mp4_fragment_destroy(fragment); cme_input_destroy(media_input); cme_mp4_fragment_init_destroy(init); return 9;
    }
    cme_mp4_fragment_info info{};
    cme_mp4_track_fragment_info tf{};
    uint32_t count = 0U;
    if (cme_mp4_fragment_get_info(fragment, &info) != CME_STATUS_OK ||
        info.sequence_number != 7U || info.track_fragment_count != 1U ||
        info.sample_count != 2U || info.mdat_count != 1U ||
        cme_mp4_fragment_get_track_fragment(fragment, 0U, &tf) != CME_STATUS_OK ||
        tf.track_index != 0U || tf.track_id != 1U || tf.sample_count != 2U ||
        tf.base_decode_time != 90'000U ||
        cme_mp4_fragment_get_sample_count(fragment, 0U, &count) != CME_STATUS_OK || count != 2U) {
        cme_mp4_fragment_destroy(fragment); cme_input_destroy(media_input); cme_mp4_fragment_init_destroy(init); return 10;
    }
    cme_mp4_fragment_sample_info sample0{};
    cme_mp4_fragment_sample_info sample1{};
    if (cme_mp4_fragment_get_sample_info(fragment, 0U, 0U, &sample0) != CME_STATUS_OK ||
        cme_mp4_fragment_get_sample_info(fragment, 0U, 1U, &sample1) != CME_STATUS_OK ||
        sample0.dts != 90'000 || sample0.pts != 89'950 || sample0.duration != 1000U ||
        sample0.size != 4U || sample1.dts != 91'000 || sample1.pts != 91'100 ||
        sample1.duration != 2000U || sample1.size != 3U ||
        (sample0.sample_flags & 0x00010000U) != 0U ||
        (sample1.sample_flags & 0x00010000U) == 0U) {
        cme_mp4_fragment_destroy(fragment); cme_input_destroy(media_input); cme_mp4_fragment_init_destroy(init); return 11;
    }
    cme_buffer* output = nullptr;
    if (cme_buffer_create(16U, &output) != CME_STATUS_OK || output == nullptr) {
        cme_mp4_fragment_destroy(fragment); cme_input_destroy(media_input); cme_mp4_fragment_init_destroy(init); return 12;
    }
    cme_packet packet{};
    if (cme_mp4_fragment_read_packet(fragment, media_input, 0U, 0U, output, &packet) != CME_STATUS_OK ||
        cme_buffer_size(output) != 4U || cme_buffer_const_data(output)[0] != 0xAAU ||
        packet.payload != output || packet.stream_index != 0U || packet.time_base.numerator != 1 ||
        packet.time_base.denominator != 1000 || packet.pts.value != 89'950 ||
        packet.dts.value != 90'000 || packet.duration.value != 1000 ||
        (packet.flags & CME_PACKET_FLAG_KEY_FRAME) == 0U) {
        cme_buffer_destroy(output); cme_mp4_fragment_destroy(fragment); cme_input_destroy(media_input); cme_mp4_fragment_init_destroy(init); return 13;
    }
    if (cme_mp4_fragment_read_packet(fragment, media_input, 0U, 1U, output, &packet) != CME_STATUS_OK ||
        cme_buffer_size(output) != 3U || cme_buffer_const_data(output)[0] != 0x11U ||
        (packet.flags & CME_PACKET_FLAG_KEY_FRAME) != 0U) {
        cme_buffer_destroy(output); cme_mp4_fragment_destroy(fragment); cme_input_destroy(media_input); cme_mp4_fragment_init_destroy(init); return 14;
    }
    if (cme_input_tell(media_input, &position) != CME_STATUS_OK || position != 3U) {
        cme_buffer_destroy(output); cme_mp4_fragment_destroy(fragment); cme_input_destroy(media_input); cme_mp4_fragment_init_destroy(init); return 15;
    }
    cme_buffer_destroy(output);
    cme_mp4_fragment_destroy(fragment);
    cme_input_destroy(media_input);
    cme_mp4_fragment_init_destroy(init);
    return 0;
}

int rejects_bad_init_and_fragment() {
    cme_mp4_fragment_init* init = nullptr;
    cme_input* bad_init = make_input(make_init(false));
    if (bad_init == nullptr) return 1;
    const cme_status bad_dref = cme_mp4_fragment_init_open(bad_init, nullptr, &init);
    if (init != nullptr) cme_mp4_fragment_init_destroy(init);
    cme_input_destroy(bad_init);
    if (bad_dref != CME_STATUS_UNSUPPORTED) return 2;

    bad_init = make_input(make_init(true, true, 2U));
    if (bad_init == nullptr) return 3;
    init = nullptr;
    const cme_status bad_data_reference_index = cme_mp4_fragment_init_open(bad_init, nullptr, &init);
    if (init != nullptr) cme_mp4_fragment_init_destroy(init);
    cme_input_destroy(bad_init);
    if (bad_data_reference_index != CME_STATUS_BITSTREAM_ERROR) return 4;

    bad_init = make_input(make_init(true, false));
    if (bad_init == nullptr) return 3;
    init = nullptr;
    const cme_status missing_trex = cme_mp4_fragment_init_open(bad_init, nullptr, &init);
    if (init != nullptr) cme_mp4_fragment_init_destroy(init);
    cme_input_destroy(bad_init);
    if (missing_trex != CME_STATUS_BITSTREAM_ERROR) return 4;

    const Bytes good_init = make_init();
    cme_input* input = make_input(good_init);
    if (input == nullptr) return 5;
    if (cme_mp4_fragment_init_open(input, nullptr, &init) != CME_STATUS_OK || init == nullptr) {
        cme_input_destroy(input); return 6;
    }
    cme_input_destroy(input);

    auto expect_fragment_error = [&](FragmentBuild build, cme_status expected) {
        cme_input* media = make_input(build.bytes);
        if (media == nullptr) return false;
        cme_mp4_fragment* fragment = nullptr;
        const cme_status actual = cme_mp4_fragment_open(media, init, nullptr, &fragment);
        if (fragment != nullptr) cme_mp4_fragment_destroy(fragment);
        cme_input_destroy(media);
        return actual == expected;
    };
    if (!expect_fragment_error(make_fragment(false), CME_STATUS_BITSTREAM_ERROR)) {
        cme_mp4_fragment_init_destroy(init); return 7;
    }
    if (!expect_fragment_error(make_fragment(true, false), CME_STATUS_BITSTREAM_ERROR)) {
        cme_mp4_fragment_init_destroy(init); return 8;
    }
    if (!expect_fragment_error(make_fragment(true, true, true), CME_STATUS_UNSUPPORTED)) {
        cme_mp4_fragment_init_destroy(init); return 9;
    }
    if (!expect_fragment_error(make_fragment(true, true, false, 2U), CME_STATUS_BITSTREAM_ERROR)) {
        cme_mp4_fragment_init_destroy(init); return 10;
    }
    FragmentBuild truncated = make_fragment();
    truncated.bytes.pop_back();
    if (!expect_fragment_error(std::move(truncated), CME_STATUS_BITSTREAM_ERROR)) {
        cme_mp4_fragment_init_destroy(init); return 11;
    }
    cme_mp4_fragment_init_destroy(init);
    return 0;
}

int multi_run_multi_mdat_and_multi_track() {
    cme_input* input = make_input(make_init());
    if (input == nullptr) return 1;
    cme_mp4_fragment_init* init = nullptr;
    if (cme_mp4_fragment_init_open(input, nullptr, &init) != CME_STATUS_OK || init == nullptr) {
        cme_input_destroy(input); return 2;
    }
    cme_input_destroy(input);
    cme_input* media = make_input(make_two_run_multi_mdat_fragment());
    if (media == nullptr) { cme_mp4_fragment_init_destroy(init); return 3; }
    cme_mp4_fragment* fragment = nullptr;
    if (cme_mp4_fragment_open(media, init, nullptr, &fragment) != CME_STATUS_OK || fragment == nullptr) {
        cme_input_destroy(media); cme_mp4_fragment_init_destroy(init); return 4;
    }
    cme_mp4_fragment_info info{};
    cme_mp4_fragment_sample_info first{};
    cme_mp4_fragment_sample_info second{};
    if (cme_mp4_fragment_get_info(fragment, &info) != CME_STATUS_OK || info.sample_count != 2U ||
        info.mdat_count != 2U ||
        cme_mp4_fragment_get_sample_info(fragment, 0U, 0U, &first) != CME_STATUS_OK ||
        cme_mp4_fragment_get_sample_info(fragment, 0U, 1U, &second) != CME_STATUS_OK ||
        first.dts != 500 || first.pts != 500 || first.duration != 1000U || first.size != 2U ||
        second.dts != 1500 || second.pts != 1500 || second.duration != 1000U || second.size != 2U) {
        cme_mp4_fragment_destroy(fragment); cme_input_destroy(media); cme_mp4_fragment_init_destroy(init); return 5;
    }
    cme_buffer* output = nullptr;
    if (cme_buffer_create(8U, &output) != CME_STATUS_OK || output == nullptr) {
        cme_mp4_fragment_destroy(fragment); cme_input_destroy(media); cme_mp4_fragment_init_destroy(init); return 6;
    }
    cme_packet packet{};
    if (cme_mp4_fragment_read_packet(fragment, media, 0U, 1U, output, &packet) != CME_STATUS_OK ||
        cme_buffer_size(output) != 2U || cme_buffer_const_data(output)[0] != 0xB1U ||
        packet.time_base.denominator != 1000) {
        cme_buffer_destroy(output); cme_mp4_fragment_destroy(fragment); cme_input_destroy(media); cme_mp4_fragment_init_destroy(init); return 7;
    }
    cme_buffer_destroy(output);
    cme_mp4_fragment_destroy(fragment);
    cme_input_destroy(media);
    cme_mp4_fragment_init_destroy(init);

    input = make_input(make_init(true, true, 1U, 2U));
    if (input == nullptr) return 8;
    init = nullptr;
    if (cme_mp4_fragment_init_open(input, nullptr, &init) != CME_STATUS_OK || init == nullptr) {
        cme_input_destroy(input); return 9;
    }
    cme_input_destroy(input);
    media = make_input(make_two_track_fragment());
    if (media == nullptr) { cme_mp4_fragment_init_destroy(init); return 10; }
    fragment = nullptr;
    if (cme_mp4_fragment_open(media, init, nullptr, &fragment) != CME_STATUS_OK || fragment == nullptr) {
        cme_input_destroy(media); cme_mp4_fragment_init_destroy(init); return 11;
    }
    cme_mp4_track_fragment_info tf{};
    if (cme_mp4_fragment_get_info(fragment, &info) != CME_STATUS_OK ||
        info.track_fragment_count != 2U || info.sample_count != 2U ||
        cme_mp4_fragment_get_track_fragment(fragment, 1U, &tf) != CME_STATUS_OK ||
        tf.track_index != 1U || tf.track_id != 2U || tf.base_decode_time != 200U) {
        cme_mp4_fragment_destroy(fragment); cme_input_destroy(media); cme_mp4_fragment_init_destroy(init); return 12;
    }
    if (cme_buffer_create(8U, &output) != CME_STATUS_OK || output == nullptr) {
        cme_mp4_fragment_destroy(fragment); cme_input_destroy(media); cme_mp4_fragment_init_destroy(init); return 13;
    }
    if (cme_mp4_fragment_read_packet(fragment, media, 1U, 0U, output, &packet) != CME_STATUS_OK ||
        packet.stream_index != 1U || cme_buffer_const_data(output)[0] != 0x41U) {
        cme_buffer_destroy(output); cme_mp4_fragment_destroy(fragment); cme_input_destroy(media); cme_mp4_fragment_init_destroy(init); return 14;
    }
    cme_buffer_destroy(output);
    cme_mp4_fragment_destroy(fragment);
    cme_input_destroy(media);
    cme_mp4_fragment_init_destroy(init);
    return 0;
}

int rejects_out_of_mdat_and_bad_options() {
    const Bytes init_bytes = make_init();
    cme_input* init_input = make_input(init_bytes);
    if (init_input == nullptr) return 1;
    cme_mp4_fragment_init* init = nullptr;
    if (cme_mp4_fragment_init_open(init_input, nullptr, &init) != CME_STATUS_OK || init == nullptr) {
        cme_input_destroy(init_input); return 2;
    }
    cme_input_destroy(init_input);
    FragmentBuild built = make_fragment();
    /* The data_offset value points beyond the only mdat payload. */
    const size_t marker_pos = built.trun_data_offset_position;
    const uint32_t current = (static_cast<uint32_t>(built.bytes[marker_pos]) << 24U) |
                             (static_cast<uint32_t>(built.bytes[marker_pos + 1U]) << 16U) |
                             (static_cast<uint32_t>(built.bytes[marker_pos + 2U]) << 8U) |
                             static_cast<uint32_t>(built.bytes[marker_pos + 3U]);
    patch32(built.bytes, marker_pos, current + 100U);
    cme_input* media = make_input(built.bytes);
    if (media == nullptr) { cme_mp4_fragment_init_destroy(init); return 3; }
    cme_mp4_fragment* fragment = nullptr;
    const cme_status out_of_mdat = cme_mp4_fragment_open(media, init, nullptr, &fragment);
    if (fragment != nullptr) cme_mp4_fragment_destroy(fragment);
    cme_input_destroy(media);
    if (out_of_mdat != CME_STATUS_BITSTREAM_ERROR) { cme_mp4_fragment_init_destroy(init); return 4; }

    cme_mp4_fragment_options options{};
    options.struct_size = sizeof(options);
    options.max_media_segment_size = 16U;
    options.max_sample_size = 8U;
    media = make_input(make_fragment().bytes);
    if (media == nullptr) { cme_mp4_fragment_init_destroy(init); return 5; }
    fragment = nullptr;
    const cme_status limited = cme_mp4_fragment_open(media, init, &options, &fragment);
    if (fragment != nullptr) cme_mp4_fragment_destroy(fragment);
    cme_input_destroy(media);
    cme_mp4_fragment_init_destroy(init);
    return limited == CME_STATUS_BUFFER_LIMIT_EXCEEDED ? 0 : 6;
}
}

int main() {
    const int first = valid_fragment_and_packet_read(); if (first != 0) return 10 + first;
    const int second = rejects_bad_init_and_fragment(); if (second != 0) return 40 + second;
    const int third = multi_run_multi_mdat_and_multi_track(); if (third != 0) return 70 + third;
    const int fourth = rejects_out_of_mdat_and_bad_options(); if (fourth != 0) return 100 + fourth;
    return 0;
}
