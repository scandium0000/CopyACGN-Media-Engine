#include "cme/mpegts.h"

int main(void) {
    const uint8_t pes[] = {
        0x00U, 0x00U, 0x01U, 0xE0U, 0x00U, 0x08U,
        0x80U, 0x80U, 0x05U,
        0x21U, 0x00U, 0x01U, 0x00U, 0x01U
    };
    cme_mpegts_pes_info info = {0};
    if (cme_mpegts_parse_pes_header(pes, sizeof(pes), &info) != CME_STATUS_OK) return 1;
    if (info.pid != CME_MPEGTS_PES_PID_UNSPECIFIED || info.stream_id != 0xE0U ||
        info.packet_length != 8U || info.header_size != 14U || info.has_pts != 1U ||
        info.has_dts != 0U || info.pts != 0U || info.payload_size != 0U ||
        info.payload_size_known != 1U) return 2;

    if (cme_mpegts_parse_pes_header(pes, 5U, &info) != CME_STATUS_WOULD_BLOCK) return 3;
    if (cme_mpegts_parse_pes_header(pes, sizeof(pes), 0) != CME_STATUS_INVALID_ARGUMENT) return 4;
    return 0;
}
