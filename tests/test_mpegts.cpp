#include "cme/mpegts.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {
void put16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 8U));
    out.push_back(static_cast<std::uint8_t>(value));
}
std::uint32_t crc32_mpeg2(const std::vector<std::uint8_t>& data) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const std::uint8_t byte : data) {
        crc ^= static_cast<std::uint32_t>(byte) << 24U;
        for (unsigned i = 0U; i < 8U; ++i) {
            crc = (crc & 0x80000000U) != 0U
                ? static_cast<std::uint32_t>((crc << 1U) ^ 0x04C11DB7U)
                : static_cast<std::uint32_t>(crc << 1U);
        }
    }
    return crc;
}
void append_crc(std::vector<std::uint8_t>& section) {
    const std::uint32_t crc = crc32_mpeg2(section);
    section.push_back(static_cast<std::uint8_t>(crc >> 24U));
    section.push_back(static_cast<std::uint8_t>(crc >> 16U));
    section.push_back(static_cast<std::uint8_t>(crc >> 8U));
    section.push_back(static_cast<std::uint8_t>(crc));
}
std::vector<std::uint8_t> make_pat() {
    std::vector<std::uint8_t> section{0x00U, 0xB0U, 0x0DU};
    put16(section, 1U); /* transport_stream_id */
    section.insert(section.end(), {0xC1U, 0x00U, 0x00U});
    put16(section, 1U); /* program_number */
    section.push_back(0xF0U); section.push_back(0x00U); /* PMT PID 0x1000 */
    section[10] = 0xF0U;
    section[11] = 0x00U;
    append_crc(section);
    return section;
}
std::vector<std::uint8_t> make_split_pmt() {
    std::vector<std::uint8_t> section{0x02U, 0xB0U, 0xD0U}; /* 208-byte section_length */
    put16(section, 1U);
    section.insert(section.end(), {0xC1U, 0x00U, 0x00U});
    section.push_back(0xE1U); section.push_back(0x01U);
    section.push_back(0xF0U); section.push_back(0xBEU); /* 190-byte program descriptor loop */
    section.insert(section.end(), 190U, 0xFFU); /* opaque descriptor bytes; parser bounds-checks only */
    section.push_back(0x1BU);
    section.push_back(0xE1U); section.push_back(0x01U);
    section.push_back(0xF0U); section.push_back(0x00U);
    append_crc(section);
    return section;
}
std::array<std::uint8_t, 188> make_pcr_packet(const std::uint16_t pid,
                                               const std::uint8_t cc,
                                               const std::uint64_t base) {
    std::array<std::uint8_t, 188> packet{};
    packet.fill(0xFFU);
    packet[0] = 0x47U;
    packet[1] = static_cast<std::uint8_t>((pid >> 8U) & 0x1FU);
    packet[2] = static_cast<std::uint8_t>(pid);
    packet[3] = static_cast<std::uint8_t>(0x30U | (cc & 0x0FU)); /* adaptation + payload */
    packet[4] = 7U;
    packet[5] = 0x50U; /* random_access_indicator + PCR_flag */
    packet[6] = static_cast<std::uint8_t>(base >> 25U);
    packet[7] = static_cast<std::uint8_t>(base >> 17U);
    packet[8] = static_cast<std::uint8_t>(base >> 9U);
    packet[9] = static_cast<std::uint8_t>(base >> 1U);
    packet[10] = static_cast<std::uint8_t>(((base & 1U) << 7U) | 0x7EU);
    packet[11] = 0U;
    packet[12] = 0xAAU;
    return packet;
}
std::array<std::uint8_t, 188> make_payload_packet(
    const std::uint16_t pid, const std::uint8_t cc, const bool pusi,
    const std::vector<std::uint8_t>& payload) {
    std::array<std::uint8_t, 188> packet{};
    packet.fill(0xFFU);
    packet[0] = 0x47U;
    packet[1] = static_cast<std::uint8_t>(((pusi ? 1U : 0U) << 6U) | ((pid >> 8U) & 0x1FU));
    packet[2] = static_cast<std::uint8_t>(pid);
    packet[3] = static_cast<std::uint8_t>(0x10U | (cc & 0x0FU));
    std::size_t offset = 4U;
    if (pusi) packet[offset++] = 0U; /* pointer_field */
    for (const auto byte : payload) {
        if (offset >= packet.size()) break;
        packet[offset++] = byte;
    }
    return packet;
}
std::array<std::uint8_t, 188> make_adaptation_only_packet(const std::uint16_t pid,
                                                          const std::uint8_t cc) {
    std::array<std::uint8_t, 188> packet{};
    packet.fill(0xFFU);
    packet[0] = 0x47U;
    packet[1] = static_cast<std::uint8_t>((pid >> 8U) & 0x1FU);
    packet[2] = static_cast<std::uint8_t>(pid);
    packet[3] = static_cast<std::uint8_t>(0x20U | (cc & 0x0FU));
    packet[4] = 183U;
    packet[5] = 0U;
    return packet;
}
void append_packet(std::vector<std::uint8_t>& stream, const std::array<std::uint8_t, 188>& packet) {
    stream.insert(stream.end(), packet.begin(), packet.end());
}
cme_input* make_input(const std::vector<std::uint8_t>& bytes) {
    cme_input* input = nullptr;
    if (cme_input_open_memory(bytes.data(), bytes.size(), &input) != CME_STATUS_OK) return nullptr;
    return input;
}

int valid_pat_pmt_and_packets() {
    std::vector<std::uint8_t> stream;
    append_packet(stream, make_payload_packet(0x0000U, 0U, true, make_pat()));
    const auto split_pmt = make_split_pmt();
    append_packet(stream, make_payload_packet(0x1000U, 0U, true,
        std::vector<std::uint8_t>(split_pmt.begin(), split_pmt.begin() + 183)));
    append_packet(stream, make_payload_packet(0x1000U, 1U, false,
        std::vector<std::uint8_t>(split_pmt.begin() + 183, split_pmt.end())));
    append_packet(stream, make_payload_packet(0x0101U, 0U, false, {0x00U,0x00U,0x01U,0xE0U,0x00U,0x00U}));
    append_packet(stream, make_payload_packet(0x0101U, 2U, false, {0x11U,0x22U,0x33U}));
    append_packet(stream, make_adaptation_only_packet(0x0101U, 2U));
    append_packet(stream, make_pcr_packet(0x0101U, 3U, 90'000U));

    /* A non-zero original cursor must survive both open and packet reads. */
    cme_input* input = make_input(stream);
    if (input == nullptr) return 1;
    if (cme_input_seek(input, 9U) != CME_STATUS_OK) { cme_input_destroy(input); return 2; }
    cme_mpegts_parser* parser = nullptr;
    if (cme_mpegts_open(input, nullptr, &parser) != CME_STATUS_OK || parser == nullptr) {
        cme_input_destroy(input); return 3;
    }
    std::uint64_t position = 0U;
    if (cme_input_tell(input, &position) != CME_STATUS_OK || position != 9U) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 4;
    }
    cme_mpegts_info info{};
    if (cme_mpegts_get_info(parser, &info) != CME_STATUS_OK ||
        info.packet_count != 7U || info.packet_size != 188U ||
        info.sync_offset != 0U || info.program_count != 1U ||
        info.total_stream_count != 1U || info.continuity_error_count != 1U) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 5;
    }
    cme_mpegts_program_info program{};
    if (cme_mpegts_get_program(parser, 0U, &program) != CME_STATUS_OK ||
        program.program_number != 1U || program.pmt_pid != 0x1000U ||
        program.pcr_pid != 0x0101U || program.stream_count != 1U) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 6;
    }
    cme_mpegts_stream_info stream_info{};
    if (cme_mpegts_get_stream(parser, 0U, 0U, &stream_info) != CME_STATUS_OK ||
        stream_info.elementary_pid != 0x0101U || stream_info.stream_type != 0x1BU) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 7;
    }
    cme_buffer* payload = nullptr;
    if (cme_buffer_create(1024U, &payload) != CME_STATUS_OK) {
        cme_mpegts_destroy(parser); cme_input_destroy(input); return 8;
    }
    cme_mpegts_packet_info packet{};
    if (cme_mpegts_read_packet(parser, input, 3U, &packet, payload) != CME_STATUS_OK ||
        packet.pid != 0x0101U || packet.packet_index != 3U ||
        packet.continuity_error != 0U || packet.payload_size != 184U ||
        cme_buffer_size(payload) != 184U || cme_buffer_const_data(payload)[0] != 0x00U) {
        cme_buffer_destroy(payload); cme_mpegts_destroy(parser); cme_input_destroy(input); return 9;
    }
    if (cme_input_tell(input, &position) != CME_STATUS_OK || position != 9U) {
        cme_buffer_destroy(payload); cme_mpegts_destroy(parser); cme_input_destroy(input); return 10;
    }
    if (cme_mpegts_read_packet(parser, input, 4U, &packet, payload) != CME_STATUS_OK ||
        packet.continuity_error != 1U) {
        cme_buffer_destroy(payload); cme_mpegts_destroy(parser); cme_input_destroy(input); return 11;
    }
    if (cme_mpegts_read_packet(parser, input, 5U, &packet, payload) != CME_STATUS_OK ||
        packet.has_payload != 0U || packet.payload_size != 0U || cme_buffer_size(payload) != 0U) {
        cme_buffer_destroy(payload); cme_mpegts_destroy(parser); cme_input_destroy(input); return 12;
    }
    if (cme_mpegts_read_packet(parser, input, 6U, &packet, payload) != CME_STATUS_OK ||
        packet.has_pcr != 1U || packet.pcr_base != 90'000U ||
        packet.random_access_indicator != 1U || packet.payload_size != 176U) {
        cme_buffer_destroy(payload); cme_mpegts_destroy(parser); cme_input_destroy(input); return 13;
    }
    const cme_status range_status = cme_mpegts_read_packet(parser, input, 7U, &packet, payload);
    cme_buffer_destroy(payload);
    cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    return range_status == CME_STATUS_OUT_OF_RANGE ? 0 : 14;
}

int leading_prefix_and_limits() {
    std::vector<std::uint8_t> stream{0x49U, 0x44U, 0x33U};
    append_packet(stream, make_payload_packet(0x1FFFU, 0U, false, {}));
    append_packet(stream, make_payload_packet(0x1FFFU, 1U, false, {}));
    append_packet(stream, make_payload_packet(0x1FFFU, 2U, false, {}));
    cme_input* input = make_input(stream);
    if (input == nullptr) return 1;
    cme_mpegts_options options{};
    options.struct_size = sizeof(options);
    options.max_packets = 2U;
    cme_mpegts_parser* parser = nullptr;
    const cme_status limited = cme_mpegts_open(input, &options, &parser);
    if (parser != nullptr) cme_mpegts_destroy(parser);
    if (limited != CME_STATUS_BUFFER_LIMIT_EXCEEDED) { cme_input_destroy(input); return 2; }
    options.max_packets = 3U;
    if (cme_mpegts_open(input, &options, &parser) != CME_STATUS_OK || parser == nullptr) {
        cme_input_destroy(input); return 3;
    }
    cme_mpegts_info info{};
    const bool valid = cme_mpegts_get_info(parser, &info) == CME_STATUS_OK &&
                       info.sync_offset == 3U && info.packet_count == 3U &&
                       info.program_count == 0U;
    cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    return valid ? 0 : 4;
}

int malformed_packets_and_crc() {
    std::vector<std::uint8_t> invalid;
    auto bad_packet = make_payload_packet(0x0000U, 0U, false, {});
    bad_packet[3] = 0x00U; /* reserved adaptation_field_control */
    append_packet(invalid, bad_packet);
    cme_input* input = make_input(invalid);
    if (input == nullptr) return 1;
    cme_mpegts_parser* parser = nullptr;
    const cme_status malformed = cme_mpegts_open(input, nullptr, &parser);
    if (parser != nullptr) cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    if (malformed != CME_STATUS_BITSTREAM_ERROR) return 2;

    std::vector<std::uint8_t> bad_crc_stream;
    auto pat = make_pat();
    pat.back() ^= 0x01U;
    append_packet(bad_crc_stream, make_payload_packet(0x0000U, 0U, true, pat));
    input = make_input(bad_crc_stream);
    if (input == nullptr) return 3;
    parser = nullptr;
    const cme_status crc_status = cme_mpegts_open(input, nullptr, &parser);
    if (parser != nullptr) cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    return crc_status == CME_STATUS_BITSTREAM_ERROR ? 0 : 4;
}
}

int main() {
    const int first = valid_pat_pmt_and_packets(); if (first != 0) return 10 + first;
    const int second = leading_prefix_and_limits(); if (second != 0) return 30 + second;
    const int third = malformed_packets_and_crc(); if (third != 0) return 50 + third;
    return 0;
}
