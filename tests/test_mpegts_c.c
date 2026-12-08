#include "cme/mpegts.h"

#include <stdint.h>

int main(void) {
    uint8_t bytes[CME_MPEGTS_PACKET_SIZE];
    for (uint32_t i = 0U; i < CME_MPEGTS_PACKET_SIZE; ++i) bytes[i] = 0xFFU;
    bytes[0] = 0x47U;
    bytes[1] = 0x1FU;
    bytes[2] = 0xFFU;
    bytes[3] = 0x10U; /* null PID, payload only */

    cme_input* input = 0;
    if (cme_input_open_memory(bytes, sizeof(bytes), &input) != CME_STATUS_OK || input == 0) return 1;
    cme_mpegts_parser* parser = 0;
    if (cme_mpegts_open(input, 0, &parser) != CME_STATUS_OK || parser == 0) {
        cme_input_destroy(input);
        return 2;
    }
    cme_mpegts_info info = {0};
    if (cme_mpegts_get_info(parser, &info) != CME_STATUS_OK || info.packet_count != 1U ||
        info.program_count != 0U || info.packet_size != CME_MPEGTS_PACKET_SIZE) {
        cme_mpegts_destroy(parser);
        cme_input_destroy(input);
        return 3;
    }
    cme_buffer* payload = 0;
    if (cme_buffer_create(184U, &payload) != CME_STATUS_OK || payload == 0) {
        cme_mpegts_destroy(parser);
        cme_input_destroy(input);
        return 4;
    }
    cme_mpegts_packet_info packet = {0};
    if (cme_mpegts_read_packet(parser, input, 0U, &packet, payload) != CME_STATUS_OK ||
        packet.pid != CME_MPEGTS_NULL_PID || packet.payload_size != 184U ||
        cme_buffer_size(payload) != 184U) {
        cme_buffer_destroy(payload);
        cme_mpegts_destroy(parser);
        cme_input_destroy(input);
        return 5;
    }
    cme_buffer_destroy(payload);
    cme_mpegts_destroy(parser);
    cme_input_destroy(input);
    return 0;
}
