#include "cme/mpegts.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {
void encode_timestamp(std::vector<std::uint8_t>& out, const std::uint64_t value,
                      const std::uint8_t prefix) {
    out.push_back(static_cast<std::uint8_t>((static_cast<std::uint64_t>(prefix) << 4U) |
        (((value >> 30U) & 7U) << 1U) | 1U));
    out.push_back(static_cast<std::uint8_t>(value >> 22U));
    out.push_back(static_cast<std::uint8_t>((((value >> 15U) & 0x7FU) << 1U) | 1U));
    out.push_back(static_cast<std::uint8_t>(value >> 7U));
    out.push_back(static_cast<std::uint8_t>(((value & 0x7FU) << 1U) | 1U));
}

std::vector<std::uint8_t> make_pes(const std::uint8_t flags,
                                   const std::vector<std::uint8_t>& payload,
                                   const std::uint64_t pts, const std::uint64_t dts,
                                   const bool specified_length = true) {
    std::vector<std::uint8_t> bytes{0x00U, 0x00U, 0x01U, 0xE0U, 0x00U, 0x00U,
                                    0x80U, flags, 0x00U};
    std::vector<std::uint8_t> optional;
    if (flags == 0x80U) encode_timestamp(optional, pts, 0x02U);
    if (flags == 0xC0U) {
        encode_timestamp(optional, pts, 0x03U);
        encode_timestamp(optional, dts, 0x01U);
    }
    bytes[8] = static_cast<std::uint8_t>(optional.size());
    bytes.insert(bytes.end(), optional.begin(), optional.end());
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    if (specified_length) {
        const std::size_t length = bytes.size() - 6U;
        bytes[4] = static_cast<std::uint8_t>(length >> 8U);
        bytes[5] = static_cast<std::uint8_t>(length);
    }
    return bytes;
}

std::array<std::uint8_t, CME_MPEGTS_PACKET_SIZE> make_ts_packet(
    const std::uint16_t pid, const std::uint8_t cc, const bool pusi,
    const std::vector<std::uint8_t>& payload) {
    std::array<std::uint8_t, CME_MPEGTS_PACKET_SIZE> packet{};
    packet.fill(0xFFU);
    packet[0] = 0x47U;
    packet[1] = static_cast<std::uint8_t>((pusi ? 0x40U : 0U) | ((pid >> 8U) & 0x1FU));
    packet[2] = static_cast<std::uint8_t>(pid);
    if (payload.size() == 184U) {
        packet[3] = static_cast<std::uint8_t>(0x10U | (cc & 0x0FU));
        std::memcpy(packet.data() + 4U, payload.data(), payload.size());
    } else {
        packet[3] = static_cast<std::uint8_t>(0x30U | (cc & 0x0FU));
        const std::size_t adaptation_length = 183U - payload.size();
        packet[4] = static_cast<std::uint8_t>(adaptation_length);
        if (adaptation_length > 0U) packet[5] = 0U;
        const std::size_t payload_offset = 5U + adaptation_length;
        if (!payload.empty()) std::memcpy(packet.data() + payload_offset, payload.data(), payload.size());
    }
    return packet;
}

void append_packet(std::vector<std::uint8_t>& stream,
                   const std::array<std::uint8_t, CME_MPEGTS_PACKET_SIZE>& packet) {
    stream.insert(stream.end(), packet.begin(), packet.end());
}

std::uint32_t mpeg2_crc32(const std::vector<std::uint8_t>& bytes) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const std::uint8_t byte : bytes) {
        crc ^= static_cast<std::uint32_t>(byte) << 24U;
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            crc = (crc & 0x80000000U) != 0U
                ? static_cast<std::uint32_t>((crc << 1U) ^ 0x04C11DB7U)
                : static_cast<std::uint32_t>(crc << 1U);
        }
    }
    return crc;
}

void append_crc(std::vector<std::uint8_t>& section) {
    const std::uint32_t crc = mpeg2_crc32(section);
    section.push_back(static_cast<std::uint8_t>(crc >> 24U));
    section.push_back(static_cast<std::uint8_t>(crc >> 16U));
    section.push_back(static_cast<std::uint8_t>(crc >> 8U));
    section.push_back(static_cast<std::uint8_t>(crc));
}

std::array<std::uint8_t, CME_MPEGTS_PACKET_SIZE> make_psi_packet(
    const std::uint16_t pid, const std::vector<std::uint8_t>& section) {
    std::array<std::uint8_t, CME_MPEGTS_PACKET_SIZE> packet{};
    packet.fill(0xFFU);
    packet[0] = 0x47U;
    packet[1] = static_cast<std::uint8_t>(0x40U | ((pid >> 8U) & 0x1FU));
    packet[2] = static_cast<std::uint8_t>(pid);
    packet[3] = 0x10U;
    packet[4] = 0U; /* pointer_field */
    std::memcpy(packet.data() + 5U, section.data(), section.size());
    return packet;
}

std::vector<std::uint8_t> make_pat() {
    std::vector<std::uint8_t> section{0x00U, 0xB0U, 0x0DU, 0x00U, 0x01U,
                                      0xC1U, 0x00U, 0x00U, 0x00U, 0x01U,
                                      0xF0U, 0x00U};
    append_crc(section);
    return section;
}

std::vector<std::uint8_t> make_pmt() {
    std::vector<std::uint8_t> section{0x02U, 0xB0U, 0x12U, 0x00U, 0x01U,
                                      0xC1U, 0x00U, 0x00U, 0xE1U, 0x01U,
                                      0xF0U, 0x00U, 0x1BU, 0xE1U, 0x01U,
                                      0xF0U, 0x00U};
    append_crc(section);
    return section;
}

cme_input* make_input(const std::vector<std::uint8_t>& bytes) {
    cme_input* input = nullptr;
    if (cme_input_open_memory(bytes.data(), bytes.size(), &input) != CME_STATUS_OK) return nullptr;
    return input;
}

int header_pts_dts_and_optional_fields() {
    std::vector<std::uint8_t> payload{0x11U, 0x22U, 0x33U};
    const auto pes = make_pes(0xC0U, payload, 90'000U, 45'000U);
    cme_mpegts_pes_info info{};
    if (cme_mpegts_parse_pes_header(pes.data(), pes.size(), &info) != CME_STATUS_OK) return 1;
    if (info.pid != CME_MPEGTS_PES_PID_UNSPECIFIED || info.stream_id != 0xE0U ||
        info.packet_length != 16U || info.pts_dts_flags != 3U || info.has_pts != 1U ||
        info.has_dts != 1U || info.pts != 90'000U || info.dts != 45'000U ||
        info.header_size != 19U || info.payload_size != payload.size() ||
        info.payload_size_known != 1U) return 2;

    const std::uint64_t pts_max = (1ULL << 33U) - 1U;
    const auto maximum_pts_pes = make_pes(0x80U, {}, pts_max, 0U);
    if (cme_mpegts_parse_pes_header(maximum_pts_pes.data(), maximum_pts_pes.size(), &info) !=
        CME_STATUS_OK || info.has_pts != 1U || info.pts != pts_max || info.has_dts != 0U) return 3;

    const std::uint8_t truncated[] = {0x00U, 0x00U, 0x01U, 0xE0U, 0x00U};
    if (cme_mpegts_parse_pes_header(truncated, sizeof(truncated), &info) != CME_STATUS_WOULD_BLOCK) return 4;

    const std::uint8_t special[] = {0x00U, 0x00U, 0x01U, 0xBEU, 0x00U, 0x03U, 0xAAU, 0xBBU, 0xCCU};
    if (cme_mpegts_parse_pes_header(special, sizeof(special), &info) != CME_STATUS_OK ||
        info.stream_id != 0xBEU || info.header_size != 6U ||
        info.payload_size != 3U || info.payload_size_known != 1U) return 5;

    /* Exercise every optional-field family and the PES-extension reserved bits. */
    std::vector<std::uint8_t> optional_pes{
        0x00U, 0x00U, 0x01U, 0xE0U, 0x00U, 0x11U,
        0x80U, 0x3FU, 0x0EU,
        0x04U, 0x00U, 0x04U, 0x00U, 0x04U, 0x01U, /* ESCR */
        0x80U, 0x00U, 0x01U, /* ES_rate */
        0x00U, /* DSM_trick_mode */
        0x80U, /* additional_copy_info */
        0x00U, 0x00U, /* PES CRC */
        0x0EU /* extension flags: reserved bits 111, extension_flag_2=0 */
    };
    if (cme_mpegts_parse_pes_header(optional_pes.data(), optional_pes.size(), &info) != CME_STATUS_OK ||
        info.escr_flag != 1U || info.es_rate_flag != 1U || info.dsm_trick_mode_flag != 1U ||
        info.additional_copy_info_flag != 1U || info.crc_flag != 1U || info.extension_flag != 1U ||
        info.header_size != 23U || info.payload_size != 0U) return 6;

    optional_pes[9] = 0xC4U; /* ESCR reserved bits must be zero. */
    if (cme_mpegts_parse_pes_header(optional_pes.data(), optional_pes.size(), &info) !=
        CME_STATUS_BITSTREAM_ERROR) return 7;
    optional_pes[9] = 0x04U;
    optional_pes[13] = 0x06U;
    optional_pes[14] = 0x59U; /* ESCR_extension = 300, outside its allowed range. */
    if (cme_mpegts_parse_pes_header(optional_pes.data(), optional_pes.size(), &info) !=
        CME_STATUS_BITSTREAM_ERROR) return 8;
    optional_pes[13] = 0x04U;
    optional_pes[14] = 0x01U;
    optional_pes[22] = 0x00U; /* Reserved PES extension bits are no longer 111. */
    if (cme_mpegts_parse_pes_header(optional_pes.data(), optional_pes.size(), &info) !=
        CME_STATUS_BITSTREAM_ERROR) return 9;

    const std::uint8_t empty_extension_field[] = {
        0x00U, 0x00U, 0x01U, 0xE0U, 0x00U, 0x05U,
        0x80U, 0x01U, 0x02U, 0x0FU, 0x80U
    };
    if (cme_mpegts_parse_pes_header(empty_extension_field, sizeof(empty_extension_field), &info) !=
        CME_STATUS_BITSTREAM_ERROR) return 10;

    /* Exercise all four PES extension flags plus extension_flag_2. */
    std::vector<std::uint8_t> extended_pes{
        0x00U, 0x00U, 0x01U, 0xE0U, 0x00U, 0x1CU,
        0x80U, 0x01U, 0x19U, 0xFFU
    };
    extended_pes.insert(extended_pes.end(), 16U, 0x00U); /* PES_private_data */
    extended_pes.insert(extended_pes.end(), {0x01U, 0xAAU}); /* pack header field */
    extended_pes.insert(extended_pes.end(), {0x80U, 0x80U}); /* sequence counter */
    extended_pes.insert(extended_pes.end(), {0x40U, 0x00U}); /* P-STD buffer */
    extended_pes.insert(extended_pes.end(), {0x81U, 0x00U}); /* extension2: one-byte field */
    if (cme_mpegts_parse_pes_header(extended_pes.data(), extended_pes.size(), &info) !=
        CME_STATUS_OK || info.header_size != 34U || info.payload_size != 0U) return 11;
    return 0;
}

int malformed_pes_headers() {
    std::vector<std::uint8_t> payload{};
    auto pes = make_pes(0x80U, payload, 1U, 0U);
    pes[9] ^= 0x01U; /* PTS marker bit. */
    cme_mpegts_pes_info info{};
    if (cme_mpegts_parse_pes_header(pes.data(), pes.size(), &info) != CME_STATUS_BITSTREAM_ERROR) return 1;

    pes = make_pes(0x80U, payload, 1U, 0U);
    pes[7] = 0x40U; /* Forbidden PTS_DTS_flags = 01. */
    if (cme_mpegts_parse_pes_header(pes.data(), pes.size(), &info) != CME_STATUS_BITSTREAM_ERROR) return 2;

    pes = make_pes(0xC0U, payload, 1U, 0U);
    pes[5] = 0x08U; /* Declared packet length is shorter than its optional header. */
    if (cme_mpegts_parse_pes_header(pes.data(), pes.size(), &info) != CME_STATUS_BITSTREAM_ERROR) return 3;
    if (cme_mpegts_parse_pes_header(pes.data(), 9U, &info) != CME_STATUS_BITSTREAM_ERROR) return 5;

    const std::uint8_t bad_prefix[] = {0x00U, 0x00U, 0x02U, 0xE0U, 0x00U, 0x00U};
    if (cme_mpegts_parse_pes_header(bad_prefix, sizeof(bad_prefix), &info) != CME_STATUS_BITSTREAM_ERROR) return 4;
    return 0;
}

int assemble_length_delimited_pes() {
    std::vector<std::uint8_t> elementary(220U);
    for (std::size_t i = 0U; i < elementary.size(); ++i)
        elementary[i] = static_cast<std::uint8_t>((i * 13U) & 0xFFU);
    const auto pes = make_pes(0xC0U, elementary, 180'000U, 150'000U);
    std::vector<std::uint8_t> stream;
    append_packet(stream, make_ts_packet(0x0101U, 0U, true,
        std::vector<std::uint8_t>(pes.begin(), pes.begin() + 184)));
    append_packet(stream, make_ts_packet(0x0101U, 1U, false,
        std::vector<std::uint8_t>(pes.begin() + 184, pes.end())));

    cme_input* input = make_input(stream);
    if (input == nullptr) return 1;
    if (cme_input_seek(input, 17U) != CME_STATUS_OK) { cme_input_destroy(input); return 2; }
    cme_mpegts_parser* parser = nullptr;
    if (cme_mpegts_open(input, nullptr, &parser) != CME_STATUS_OK || parser == nullptr) {
        cme_input_destroy(input); return 3;
    }
    cme_buffer* output = nullptr;
    if (cme_buffer_create(1024U, &output) != CME_STATUS_OK || output == nullptr) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 4;
    }
    cme_mpegts_pes_info info{};
    cme_packet packet{};
    std::uint64_t next_index = 0U;
    const cme_status status = cme_mpegts_read_pes(parser, input, 0U, &info, output, &packet, &next_index);
    std::uint64_t position = 0U;
    const bool cursor_ok = cme_input_tell(input, &position) == CME_STATUS_OK && position == 17U;
    const bool data_ok = cme_buffer_size(output) == elementary.size() &&
        std::memcmp(cme_buffer_const_data(output), elementary.data(), elementary.size()) == 0;
    const bool info_ok = info.pid == 0x0101U && info.has_pts == 1U && info.has_dts == 1U &&
        info.pts == 180'000U && info.dts == 150'000U && info.payload_size == elementary.size() &&
        info.payload_size_known == 1U && next_index == 2U && packet.payload == output &&
        packet.time_base.numerator == 1 && packet.time_base.denominator == 90'000 &&
        cme_timestamp_is_valid(packet.pts) == 1 && packet.pts.value == 180'000 &&
        cme_timestamp_is_valid(packet.dts) == 1 && packet.dts.value == 150'000 &&
        cme_timestamp_is_valid(packet.duration) == 0 &&
        packet.stream_index == CME_MPEGTS_STREAM_INDEX_UNKNOWN;
    cme_buffer_destroy(output);
    cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    return status == CME_STATUS_OK && cursor_ok && data_ok && info_ok ? 0 : 5;
}

int map_elementary_pid_to_common_packet_stream_index() {
    const auto pes = make_pes(0x80U, {0x61U, 0x62U, 0x63U}, 12'345U, 0U);
    std::vector<std::uint8_t> stream;
    append_packet(stream, make_psi_packet(0x0000U, make_pat()));
    append_packet(stream, make_psi_packet(0x1000U, make_pmt()));
    append_packet(stream, make_ts_packet(0x0101U, 0U, true, pes));

    cme_input* input = make_input(stream);
    if (input == nullptr) return 1;
    cme_mpegts_parser* parser = nullptr;
    if (cme_mpegts_open(input, nullptr, &parser) != CME_STATUS_OK || parser == nullptr) {
        cme_input_destroy(input); return 2;
    }
    cme_buffer* output = nullptr;
    if (cme_buffer_create(128U, &output) != CME_STATUS_OK || output == nullptr) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 3;
    }
    cme_mpegts_pes_info info{};
    cme_packet packet{};
    std::uint64_t next_index = 0U;
    const cme_status status = cme_mpegts_read_pes(
        parser, input, 2U, &info, output, &packet, &next_index);
    const bool valid = status == CME_STATUS_OK && info.pid == 0x0101U &&
        packet.stream_index == 0U && packet.payload == output && packet.pts.value == 12'345 &&
        cme_timestamp_is_valid(packet.dts) == 0 && next_index == 3U && cme_buffer_size(output) == 3U;
    cme_buffer_destroy(output);
    cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    return valid ? 0 : 4;
}

int assemble_zero_length_pes_until_next_start() {
    std::vector<std::uint8_t> first_payload(23U, 0x5AU);
    const auto first_pes = make_pes(0x80U, first_payload, 27'000U, 0U, false);
    const auto second_pes = make_pes(0x80U, {0x99U, 0x88U}, 54'000U, 0U, true);

    std::vector<std::uint8_t> stream;
    const auto first_packet = make_ts_packet(0x0101U, 0U, true, first_pes);
    append_packet(stream, first_packet);
    append_packet(stream, first_packet); /* Valid duplicate: must not duplicate ES bytes. */
    append_packet(stream, make_ts_packet(0x0120U, 0U, false, {0x01U, 0x02U, 0x03U}));
    append_packet(stream, make_ts_packet(0x0101U, 1U, true, second_pes));

    cme_input* input = make_input(stream);
    if (input == nullptr) return 1;
    cme_mpegts_parser* parser = nullptr;
    if (cme_mpegts_open(input, nullptr, &parser) != CME_STATUS_OK || parser == nullptr) {
        cme_input_destroy(input); return 2;
    }
    cme_buffer* output = nullptr;
    if (cme_buffer_create(256U, &output) != CME_STATUS_OK || output == nullptr) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 3;
    }
    cme_mpegts_pes_info info{};
    cme_packet packet{};
    std::uint64_t next_index = 0U;
    const cme_status status = cme_mpegts_read_pes(parser, input, 0U, &info, output, &packet, &next_index);
    const bool valid = status == CME_STATUS_OK && info.packet_length == 0U &&
        info.has_pts == 1U && info.pts == 27'000U && info.payload_size == first_payload.size() &&
        cme_buffer_size(output) == first_payload.size() &&
        std::memcmp(cme_buffer_const_data(output), first_payload.data(), first_payload.size()) == 0 &&
        next_index == 3U && packet.payload == output && cme_timestamp_is_valid(packet.pts) == 1 &&
        packet.pts.value == 27'000U;
    cme_buffer_destroy(output);
    cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    return valid ? 0 : 4;
}

int reject_truncated_and_undersized_destination() {
    const auto pes = make_pes(0x80U, std::vector<std::uint8_t>(40U, 0xA5U), 9'000U, 0U);
    std::vector<std::uint8_t> stream;
    append_packet(stream, make_ts_packet(0x0101U, 0U, true,
        std::vector<std::uint8_t>(pes.begin(), pes.begin() + 20)));
    cme_input* input = make_input(stream);
    if (input == nullptr) return 1;
    cme_mpegts_parser* parser = nullptr;
    if (cme_mpegts_open(input, nullptr, &parser) != CME_STATUS_OK || parser == nullptr) {
        cme_input_destroy(input); return 2;
    }
    cme_buffer* output = nullptr;
    if (cme_buffer_create(64U, &output) != CME_STATUS_OK || output == nullptr) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 3;
    }
    cme_mpegts_pes_info info{};
    cme_packet packet{};
    std::uint64_t next_index = 0U;
    const cme_status truncated = cme_mpegts_read_pes(parser, input, 0U, &info, output, &packet, &next_index);
    cme_buffer_destroy(output);
    if (truncated != CME_STATUS_BITSTREAM_ERROR) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 4;
    }
    if (cme_buffer_create(8U, &output) != CME_STATUS_OK || output == nullptr) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 5;
    }
    const cme_status limited = cme_mpegts_read_pes(parser, input, 0U, &info, output, &packet, &next_index);
    cme_buffer_destroy(output);
    cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    if (limited != CME_STATUS_BUFFER_LIMIT_EXCEEDED) return 6;

    /* A declared PES end may be followed by TS stuffing, not arbitrary bytes. */
    auto short_pes = make_pes(0x80U, {0x11U, 0x22U}, 9'000U, 0U);
    std::vector<std::uint8_t> padded_payload(184U, 0xFFU);
    std::memcpy(padded_payload.data(), short_pes.data(), short_pes.size());
    auto padded_packet = make_ts_packet(0x0101U, 0U, true, padded_payload);
    padded_packet[4U + short_pes.size()] = 0x00U; /* Corrupt the first byte after the declared PES. */
    std::vector<std::uint8_t> padded_stream;
    append_packet(padded_stream, padded_packet);
    input = make_input(padded_stream);
    if (input == nullptr) return 7;
    parser = nullptr;
    if (cme_mpegts_open(input, nullptr, &parser) != CME_STATUS_OK || parser == nullptr) {
        cme_input_destroy(input); return 8;
    }
    if (cme_buffer_create(64U, &output) != CME_STATUS_OK || output == nullptr) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 9;
    }
    const cme_status bad_stuffing = cme_mpegts_read_pes(
        parser, input, 0U, &info, output, &packet, &next_index);
    cme_buffer_destroy(output);
    cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    return bad_stuffing == CME_STATUS_BITSTREAM_ERROR ? 0 : 10;
}
} // namespace

int main() {
    const int first = header_pts_dts_and_optional_fields(); if (first != 0) return 10 + first;
    const int second = malformed_pes_headers(); if (second != 0) return 20 + second;
    const int third = assemble_length_delimited_pes(); if (third != 0) return 30 + third;
    const int fourth = map_elementary_pid_to_common_packet_stream_index(); if (fourth != 0) return 40 + fourth;
    const int fifth = assemble_zero_length_pes_until_next_start(); if (fifth != 0) return 50 + fifth;
    const int sixth = reject_truncated_and_undersized_destination(); if (sixth != 0) return 60 + sixth;
    return 0;
}
