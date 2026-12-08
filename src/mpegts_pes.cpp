#include "cme/mpegts.h"

#include "internal/diagnostics.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <vector>

namespace {

constexpr std::uint64_t kPesHeaderMaximumSize = 264U;
constexpr std::uint64_t kMaximumTsPayloadSize = 184U;

cme_status fail(const cme_status status, const char* message) noexcept {
    return cme::internal::set_diagnostic(status, message);
}

bool is_special_stream_id(const std::uint8_t stream_id) noexcept {
    switch (stream_id) {
        case 0xBCU: /* program_stream_map */
        case 0xBEU: /* padding_stream */
        case 0xBFU: /* private_stream_2 */
        case 0xF0U: /* ECM */
        case 0xF1U: /* EMM */
        case 0xF2U: /* DSM-CC */
        case 0xF8U: /* ITU-T H.222.1 type E */
        case 0xFFU: /* program_stream_directory */
            return true;
        default:
            return false;
    }
}

bool decode_timestamp(const std::uint8_t* bytes, const std::uint8_t expected_prefix,
                      std::uint64_t& value) noexcept {
    if ((bytes[0] >> 4U) != expected_prefix || (bytes[0] & 1U) == 0U ||
        (bytes[2] & 1U) == 0U || (bytes[4] & 1U) == 0U) {
        return false;
    }
    value = (static_cast<std::uint64_t>((bytes[0] >> 1U) & 0x07U) << 30U) |
            (static_cast<std::uint64_t>(bytes[1]) << 22U) |
            (static_cast<std::uint64_t>((bytes[2] >> 1U) & 0x7FU) << 15U) |
            (static_cast<std::uint64_t>(bytes[3]) << 7U) |
            static_cast<std::uint64_t>((bytes[4] >> 1U) & 0x7FU);
    return true;
}

bool take_field(const std::size_t end, const std::size_t cursor,
                const std::size_t count) noexcept {
    return cursor <= end && count <= end - cursor;
}

cme_status parse_pes_header(const std::uint8_t* data, const std::size_t size,
                            cme_mpegts_pes_info& info) noexcept {
    info = {};
    info.pid = CME_MPEGTS_PES_PID_UNSPECIFIED;
    if (size < 6U) return CME_STATUS_WOULD_BLOCK;
    if (data[0] != 0x00U || data[1] != 0x00U || data[2] != 0x01U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PES start code prefix is invalid");
    }

    info.stream_id = data[3];
    info.packet_length = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(data[4]) << 8U) | data[5]);

    if (is_special_stream_id(info.stream_id)) {
        info.header_size = 6U;
        info.payload_size_known = static_cast<std::uint8_t>(info.packet_length != 0U);
        info.payload_size = info.packet_length;
        return CME_STATUS_OK;
    }

    if (size < 9U) return CME_STATUS_WOULD_BLOCK;
    if ((data[6] & 0xC0U) != 0x80U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PES marker bits in byte 6 are invalid");
    }

    info.scrambling_control = static_cast<std::uint8_t>((data[6] >> 4U) & 0x03U);
    info.priority = static_cast<std::uint8_t>((data[6] >> 3U) & 1U);
    info.data_alignment_indicator = static_cast<std::uint8_t>((data[6] >> 2U) & 1U);
    info.copyright_flag = static_cast<std::uint8_t>((data[6] >> 1U) & 1U);
    info.original_or_copy = static_cast<std::uint8_t>(data[6] & 1U);

    info.pts_dts_flags = static_cast<std::uint8_t>((data[7] >> 6U) & 0x03U);
    info.escr_flag = static_cast<std::uint8_t>((data[7] >> 5U) & 1U);
    info.es_rate_flag = static_cast<std::uint8_t>((data[7] >> 4U) & 1U);
    info.dsm_trick_mode_flag = static_cast<std::uint8_t>((data[7] >> 3U) & 1U);
    info.additional_copy_info_flag = static_cast<std::uint8_t>((data[7] >> 2U) & 1U);
    info.crc_flag = static_cast<std::uint8_t>((data[7] >> 1U) & 1U);
    info.extension_flag = static_cast<std::uint8_t>(data[7] & 1U);
    info.header_data_length = data[8];

    if (info.pts_dts_flags == 1U) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PES PTS_DTS_flags value 01 is forbidden");
    }
    if ((info.pts_dts_flags == 2U && info.header_data_length < 5U) ||
        (info.pts_dts_flags == 3U && info.header_data_length < 10U)) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PES header_data_length cannot contain the declared PTS/DTS fields");
    }

    const std::size_t header_end = 9U + static_cast<std::size_t>(info.header_data_length);
    if (info.packet_length != 0U &&
        static_cast<std::uint32_t>(info.packet_length) <
            3U + static_cast<std::uint32_t>(info.header_data_length)) {
        return fail(CME_STATUS_BITSTREAM_ERROR, "PES_packet_length is shorter than its optional header");
    }
    if (size < header_end) return CME_STATUS_WOULD_BLOCK;

    std::size_t cursor = 9U;
    if (info.pts_dts_flags == 2U || info.pts_dts_flags == 3U) {
        const std::uint8_t prefix = info.pts_dts_flags == 2U ? 0x02U : 0x03U;
        if (!decode_timestamp(data + cursor, prefix, info.pts)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES PTS field has invalid prefix or marker bits");
        }
        info.has_pts = 1U;
        cursor += 5U;
    }
    if (info.pts_dts_flags == 3U) {
        if (!decode_timestamp(data + cursor, 0x01U, info.dts)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES DTS field has invalid prefix or marker bits");
        }
        info.has_dts = 1U;
        cursor += 5U;
    }

    if (info.escr_flag != 0U) {
        if (!take_field(header_end, cursor, 6U)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES ESCR field exceeds PES header_data_length");
        }
        const std::uint8_t* p = data + cursor;
        if ((p[0] & 0xC4U) != 0x04U || (p[2] & 0x04U) == 0U ||
            (p[4] & 0x04U) == 0U || (p[5] & 0x01U) == 0U) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES ESCR reserved bits or marker bits are invalid");
        }
        const std::uint16_t escr_extension = static_cast<std::uint16_t>(
            (static_cast<std::uint16_t>(p[4] & 0x03U) << 7U) | (p[5] >> 1U));
        if (escr_extension > 299U) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES ESCR_extension exceeds its defined range");
        }
        cursor += 6U;
    }
    if (info.es_rate_flag != 0U) {
        if (!take_field(header_end, cursor, 3U)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES ES_rate field exceeds PES header_data_length");
        }
        if ((data[cursor] & 0x80U) == 0U || (data[cursor + 2U] & 1U) == 0U) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES ES_rate marker bits are invalid");
        }
        cursor += 3U;
    }
    if (info.dsm_trick_mode_flag != 0U) {
        if (!take_field(header_end, cursor, 1U)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES DSM_trick_mode field exceeds PES header_data_length");
        }
        ++cursor;
    }
    if (info.additional_copy_info_flag != 0U) {
        if (!take_field(header_end, cursor, 1U)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES additional_copy_info field exceeds PES header_data_length");
        }
        if ((data[cursor] & 0x80U) == 0U) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES additional_copy_info marker bit is invalid");
        }
        ++cursor;
    }
    if (info.crc_flag != 0U) {
        if (!take_field(header_end, cursor, 2U)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES previous_PES_packet_CRC field exceeds PES header_data_length");
        }
        cursor += 2U;
    }
    if (info.extension_flag != 0U) {
        if (!take_field(header_end, cursor, 1U)) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES extension flags exceed PES header_data_length");
        }
        const std::uint8_t extension_flags = data[cursor++];
        if ((extension_flags & 0x0EU) != 0x0EU) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES extension reserved bits are invalid");
        }
        if ((extension_flags & 0x80U) != 0U) {
            if (!take_field(header_end, cursor, 16U)) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES private_data exceeds PES header_data_length");
            }
            cursor += 16U;
        }
        if ((extension_flags & 0x40U) != 0U) {
            if (!take_field(header_end, cursor, 1U)) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES pack_header_field_length is missing");
            }
            const std::size_t pack_length = data[cursor++];
            if (!take_field(header_end, cursor, pack_length)) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES pack_header_field exceeds PES header_data_length");
            }
            cursor += pack_length;
        }
        if ((extension_flags & 0x20U) != 0U) {
            if (!take_field(header_end, cursor, 2U)) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES sequence counter exceeds PES header_data_length");
            }
            if ((data[cursor] & 0x80U) == 0U || (data[cursor + 1U] & 0x80U) == 0U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES sequence counter marker bits are invalid");
            }
            cursor += 2U;
        }
        if ((extension_flags & 0x10U) != 0U) {
            if (!take_field(header_end, cursor, 2U)) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES P-STD_buffer exceeds PES header_data_length");
            }
            if ((data[cursor] & 0xC0U) != 0x40U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES P-STD_buffer prefix bits are invalid");
            }
            cursor += 2U;
        }
        if ((extension_flags & 0x01U) != 0U) {
            if (!take_field(header_end, cursor, 1U)) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES extension field length is missing");
            }
            const std::uint8_t extension_length_byte = data[cursor++];
            if ((extension_length_byte & 0x80U) == 0U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES extension field marker bit is invalid");
            }
            const std::size_t extension_length = extension_length_byte & 0x7FU;
            if (extension_length == 0U) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES extension field must contain its stream-id extension flag");
            }
            if (!take_field(header_end, cursor, extension_length)) {
                return fail(CME_STATUS_BITSTREAM_ERROR, "PES extension field exceeds PES header_data_length");
            }
            cursor += extension_length;
        }
    }

    while (cursor < header_end) {
        if (data[cursor] != 0xFFU) {
            return fail(CME_STATUS_BITSTREAM_ERROR, "PES optional-header stuffing byte is not 0xFF");
        }
        ++cursor;
    }

    info.header_size = static_cast<std::uint64_t>(header_end);
    info.payload_size_known = static_cast<std::uint8_t>(info.packet_length != 0U);
    if (info.payload_size_known != 0U) {
        info.payload_size = static_cast<std::uint64_t>(info.packet_length) -
                            (info.header_size - 6U);
    }
    return CME_STATUS_OK;
}

bool is_transport_stuffing(const std::uint8_t* bytes, const std::size_t size) noexcept {
    for (std::size_t i = 0U; i < size; ++i) {
        if (bytes[i] != 0xFFU) return false;
    }
    return true;
}

cme_status append_pes_bytes(std::vector<std::uint8_t>& destination,
                            const std::uint8_t* source, const std::size_t count,
                            const std::uint64_t maximum_size) {
    if (count == 0U) return CME_STATUS_OK;
    if (destination.size() > maximum_size ||
        static_cast<std::uint64_t>(count) > maximum_size - destination.size()) {
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "assembled PES exceeds the destination buffer limit");
    }
    destination.insert(destination.end(), source, source + count);
    return CME_STATUS_OK;
}

} // namespace

extern "C" CME_API cme_status cme_mpegts_parse_pes_header(
    const std::uint8_t* pes_data, const std::uint64_t pes_data_size,
    cme_mpegts_pes_info* out_info) {
    cme::internal::clear_diagnostic();
    if (out_info == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "out_info must not be null");
    }
    *out_info = {};
    out_info->pid = CME_MPEGTS_PES_PID_UNSPECIFIED;
    if (pes_data == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "pes_data must not be null");
    }
    if (pes_data_size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return fail(CME_STATUS_OVERFLOW, "PES input size does not fit size_t");
    }
    const cme_status status = parse_pes_header(
        pes_data, static_cast<std::size_t>(pes_data_size), *out_info);
    if (status == CME_STATUS_WOULD_BLOCK) {
        *out_info = {};
        out_info->pid = CME_MPEGTS_PES_PID_UNSPECIFIED;
        return status;
    }
    if (status != CME_STATUS_OK) {
        *out_info = {};
        out_info->pid = CME_MPEGTS_PES_PID_UNSPECIFIED;
        return status;
    }
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_mpegts_read_pes(
    const cme_mpegts_parser* parser, cme_input* input,
    const std::uint64_t first_packet_index, cme_mpegts_pes_info* out_info,
    cme_buffer* payload_destination, cme_packet* out_packet,
    std::uint64_t* out_next_packet_index) {
    cme::internal::clear_diagnostic();
    if (out_info != nullptr) *out_info = {};
    if (out_packet != nullptr) *out_packet = {};
    if (out_next_packet_index != nullptr) *out_next_packet_index = 0U;
    if (payload_destination != nullptr) (void)cme_buffer_clear(payload_destination);
    if (out_info == nullptr || out_packet == nullptr || out_next_packet_index == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "PES output pointers must not be null");
    }
    if (parser == nullptr || input == nullptr || payload_destination == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "parser, input, and payload_destination are required");
    }

    cme_mpegts_info ts_info{};
    cme_status status = cme_mpegts_get_info(parser, &ts_info);
    if (status != CME_STATUS_OK) return status;
    *out_next_packet_index = ts_info.packet_count;
    if (first_packet_index >= ts_info.packet_count) {
        return fail(CME_STATUS_OUT_OF_RANGE, "first PES packet index is out of range");
    }

    const std::uint64_t destination_limit = cme_buffer_max_capacity(payload_destination);
    constexpr std::uint64_t kIntermediateOverhead =
        kPesHeaderMaximumSize + kMaximumTsPayloadSize;
    const std::uint64_t requested_maximum_total = destination_limit >
        std::numeric_limits<std::uint64_t>::max() - kIntermediateOverhead
        ? std::numeric_limits<std::uint64_t>::max()
        : destination_limit + kIntermediateOverhead;

    cme_buffer* ts_payload = nullptr;
    status = cme_buffer_create(CME_MPEGTS_PACKET_SIZE, &ts_payload);
    if (status != CME_STATUS_OK) return status;

    std::vector<std::uint8_t> pes_bytes;
    const std::uint64_t maximum_total = std::min<std::uint64_t>(
        requested_maximum_total, static_cast<std::uint64_t>(pes_bytes.max_size()));
    cme_mpegts_pes_info parsed{};
    bool header_ready = false;
    bool complete = false;
    std::uint64_t expected_total = 0U;
    std::uint16_t target_pid = CME_MPEGTS_NULL_PID;
    std::uint64_t next_index = ts_info.packet_count;
    bool have_last_payload_packet = false;
    std::uint8_t last_continuity_counter = 0U;
    std::uint8_t last_payload_unit_start = 0U;
    std::uint8_t last_discontinuity_indicator = 0U;
    std::vector<std::uint8_t> last_ts_payload;

    try {
        for (std::uint64_t index = first_packet_index; index < ts_info.packet_count; ++index) {
            cme_mpegts_packet_info packet{};
            status = cme_mpegts_read_packet(parser, input, index, &packet, ts_payload);
            if (status != CME_STATUS_OK) break;

            if (index == first_packet_index) {
                if (packet.payload_unit_start_indicator == 0U || packet.has_payload == 0U ||
                    packet.payload_size == 0U) {
                    status = fail(CME_STATUS_BITSTREAM_ERROR, "first PES packet must contain a payload-unit start");
                    break;
                }
                target_pid = packet.pid;
                if (target_pid == CME_MPEGTS_NULL_PID || packet.transport_error_indicator != 0U ||
                    packet.continuity_error != 0U) {
                    status = fail(CME_STATUS_BITSTREAM_ERROR, "first PES packet PID, transport, or continuity status is invalid");
                    break;
                }
                if (packet.transport_scrambling_control != 0U) {
                    status = fail(CME_STATUS_UNSUPPORTED, "scrambled MPEG-TS PES payload is not supported");
                    break;
                }
            } else if (packet.pid != target_pid) {
                continue;
            } else {
                /* M3-A accepts byte-equivalent duplicate TS packets without
                 * reporting a continuity error. Do not append a retransmitted
                 * payload twice to the PES byte stream. PCR/OPCR may differ
                 * between otherwise equivalent duplicates, so compare the
                 * payload and PUSI metadata exposed by the packet API.
                 */
                if (packet.has_payload != 0U && have_last_payload_packet &&
                    packet.continuity_counter == last_continuity_counter &&
                    packet.payload_unit_start_indicator == last_payload_unit_start &&
                    packet.discontinuity_indicator == last_discontinuity_indicator &&
                    packet.transport_error_indicator == 0U && packet.continuity_error == 0U &&
                    packet.transport_scrambling_control == 0U &&
                    packet.payload_size != 0U && packet.payload_size == last_ts_payload.size()) {
                    const std::uint8_t* current_payload = cme_buffer_const_data(ts_payload);
                    if (current_payload != nullptr &&
                        std::memcmp(current_payload, last_ts_payload.data(), last_ts_payload.size()) == 0) {
                        continue;
                    }
                }
                if (packet.has_payload != 0U && packet.payload_unit_start_indicator != 0U) {
                    if (!header_ready || parsed.packet_length != 0U) {
                        status = fail(CME_STATUS_BITSTREAM_ERROR, "a new PES start interrupted an incomplete PES packet");
                        break;
                    }
                    next_index = index;
                    complete = true;
                    status = CME_STATUS_OK;
                    break;
                }
                if (packet.transport_error_indicator != 0U || packet.continuity_error != 0U ||
                    packet.discontinuity_indicator != 0U) {
                    status = fail(CME_STATUS_BITSTREAM_ERROR, "transport or continuity error interrupted a PES packet");
                    break;
                }
                if (packet.transport_scrambling_control != 0U) {
                    status = fail(CME_STATUS_UNSUPPORTED, "scrambled MPEG-TS PES payload is not supported");
                    break;
                }
            }

            if (packet.has_payload == 0U || packet.payload_size == 0U) continue;
            const std::uint8_t* bytes = cme_buffer_const_data(ts_payload);
            if (bytes == nullptr) {
                status = fail(CME_STATUS_INTERNAL_ERROR, "MPEG-TS payload buffer is unexpectedly empty");
                break;
            }
            std::size_t take = static_cast<std::size_t>(packet.payload_size);
            if (header_ready && expected_total != 0U) {
                if (pes_bytes.size() >= expected_total) {
                    complete = true;
                    next_index = index;
                    status = CME_STATUS_OK;
                    break;
                }
                take = std::min<std::size_t>(take,
                    static_cast<std::size_t>(expected_total - pes_bytes.size()));
                if (take < packet.payload_size &&
                    !is_transport_stuffing(bytes + take,
                        static_cast<std::size_t>(packet.payload_size) - take)) {
                    status = fail(CME_STATUS_BITSTREAM_ERROR,
                        "non-stuffing bytes follow the declared PES_packet_length");
                    break;
                }
            }
            status = append_pes_bytes(pes_bytes, bytes, take, maximum_total);
            if (status != CME_STATUS_OK) break;
            last_ts_payload.assign(bytes, bytes + packet.payload_size);
            last_continuity_counter = packet.continuity_counter;
            last_payload_unit_start = packet.payload_unit_start_indicator;
            last_discontinuity_indicator = packet.discontinuity_indicator;
            have_last_payload_packet = true;

            if (!header_ready) {
                status = parse_pes_header(pes_bytes.data(), pes_bytes.size(), parsed);
                if (status == CME_STATUS_WOULD_BLOCK) {
                    status = CME_STATUS_OK;
                    continue;
                }
                if (status != CME_STATUS_OK) break;
                header_ready = true;
                parsed.pid = target_pid;
                if (parsed.scrambling_control != 0U) {
                    status = fail(CME_STATUS_UNSUPPORTED, "scrambled PES elementary payload is not supported");
                    break;
                }
                if (parsed.packet_length != 0U) {
                    expected_total = 6U + parsed.packet_length;
                    if (expected_total < parsed.header_size) {
                        status = fail(CME_STATUS_BITSTREAM_ERROR, "PES_packet_length is shorter than the parsed header");
                        break;
                    }
                    if (parsed.payload_size > destination_limit) {
                        status = fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "PES elementary payload exceeds the destination buffer limit");
                        break;
                    }
                    if (pes_bytes.size() > expected_total) {
                        const std::size_t excess_offset = static_cast<std::size_t>(expected_total);
                        const std::size_t excess_size = pes_bytes.size() - excess_offset;
                        if (!is_transport_stuffing(pes_bytes.data() + excess_offset, excess_size)) {
                            status = fail(CME_STATUS_BITSTREAM_ERROR,
                                "non-stuffing bytes follow the declared PES_packet_length");
                            break;
                        }
                        pes_bytes.resize(excess_offset);
                    }
                }
            }

            if (header_ready && expected_total == 0U && pes_bytes.size() > parsed.header_size &&
                static_cast<std::uint64_t>(pes_bytes.size()) - parsed.header_size > destination_limit) {
                status = fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED,
                    "PES elementary payload exceeds the destination buffer limit");
                break;
            }

            if (header_ready && expected_total != 0U && pes_bytes.size() == expected_total) {
                complete = true;
                next_index = index + 1U;
                status = CME_STATUS_OK;
                break;
            }
        }

        if (status == CME_STATUS_OK && !complete) {
            if (!header_ready) {
                status = fail(CME_STATUS_BITSTREAM_ERROR, "input ended before a complete PES header was available");
            } else if (expected_total != 0U && pes_bytes.size() < expected_total) {
                status = fail(CME_STATUS_BITSTREAM_ERROR, "input ended before the declared PES_packet_length");
            } else {
                complete = true; /* PES_packet_length == 0: EOF terminates the final PES in this input. */
                next_index = ts_info.packet_count;
            }
        }

        if (status == CME_STATUS_OK && complete) {
            if (pes_bytes.size() < parsed.header_size) {
                status = fail(CME_STATUS_BITSTREAM_ERROR, "PES header extends beyond assembled packet data");
            } else {
                const std::size_t payload_size = pes_bytes.size() - static_cast<std::size_t>(parsed.header_size);
                if (static_cast<std::uint64_t>(payload_size) > destination_limit) {
                    status = fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "PES elementary payload exceeds the destination buffer limit");
                } else {
                    status = cme_buffer_resize(payload_destination, payload_size);
                    if (status == CME_STATUS_OK && payload_size != 0U) {
                        std::memcpy(cme_buffer_data(payload_destination),
                            pes_bytes.data() + static_cast<std::size_t>(parsed.header_size), payload_size);
                    }
                    if (status == CME_STATUS_OK) {
                        parsed.payload_size = static_cast<std::uint64_t>(payload_size);
                        parsed.payload_size_known = 1U;
                        cme_rational time_base{1, 90'000};
                        const cme_timestamp pts = parsed.has_pts != 0U
                            ? cme_timestamp_from_value(static_cast<std::int64_t>(parsed.pts))
                            : cme_timestamp_unknown();
                        const cme_timestamp dts = parsed.has_dts != 0U
                            ? cme_timestamp_from_value(static_cast<std::int64_t>(parsed.dts))
                            : cme_timestamp_unknown();
                        status = cme_packet_set_timing(
                            out_packet, time_base, pts, dts, cme_timestamp_unknown());
                        if (status == CME_STATUS_OK) {
                            std::uint32_t flat_stream_index = 0U;
                            bool stream_found = false;
                            std::uint32_t program_count = 0U;
                            status = cme_mpegts_get_program_count(parser, &program_count);
                            for (std::uint32_t program_index = 0U;
                                 status == CME_STATUS_OK && program_index < program_count && !stream_found;
                                 ++program_index) {
                                std::uint32_t stream_count = 0U;
                                status = cme_mpegts_get_stream_count(parser, program_index, &stream_count);
                                for (std::uint32_t stream_index = 0U;
                                     status == CME_STATUS_OK && stream_index < stream_count;
                                     ++stream_index, ++flat_stream_index) {
                                    cme_mpegts_stream_info stream{};
                                    status = cme_mpegts_get_stream(parser, program_index, stream_index, &stream);
                                    if (status == CME_STATUS_OK && stream.elementary_pid == target_pid) {
                                        out_packet->stream_index = flat_stream_index;
                                        stream_found = true;
                                        break;
                                    }
                                }
                            }
                            if (status == CME_STATUS_OK) {
                                if (!stream_found) out_packet->stream_index = CME_MPEGTS_STREAM_INDEX_UNKNOWN;
                                out_packet->payload = payload_destination;
                                out_packet->flags = 0U;
                                *out_info = parsed;
                                *out_next_packet_index = next_index;
                            }
                        }
                    }
                }
            }
        }
    } catch (const std::bad_alloc&) {
        status = fail(CME_STATUS_OUT_OF_MEMORY, "allocation failed while assembling MPEG-TS PES");
    } catch (...) {
        status = fail(CME_STATUS_INTERNAL_ERROR, "unexpected failure while assembling MPEG-TS PES");
    }

    cme_buffer_destroy(ts_payload);
    if (status != CME_STATUS_OK) {
        (void)cme_buffer_clear(payload_destination);
        *out_info = {};
        *out_packet = {};
        *out_next_packet_index = ts_info.packet_count;
        return status;
    }
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}
