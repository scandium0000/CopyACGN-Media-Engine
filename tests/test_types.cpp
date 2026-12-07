#include "cme/cme.h"

#include <cstdint>

int main() {
    cme_buffer* payload = nullptr;
    if (cme_buffer_create(32U, &payload) != CME_STATUS_OK) {
        return 1;
    }
    const std::uint8_t bytes[] = {0x10U, 0x20U};
    if (cme_buffer_append(payload, bytes, sizeof(bytes)) != CME_STATUS_OK) {
        cme_buffer_destroy(payload);
        return 2;
    }

    cme_rational time_base{};
    if (cme_rational_make(1, 90000, &time_base) != CME_STATUS_OK) {
        cme_buffer_destroy(payload);
        return 3;
    }

    cme_packet packet{};
    cme_packet_init(&packet);
    if (cme_packet_validate(&packet) != CME_STATUS_INVALID_STATE) {
        cme_buffer_destroy(payload);
        return 4;
    }
    packet.payload = payload; /* borrowed reference */
    packet.stream_index = 2U;
    if (cme_packet_set_timing(
            &packet,
            cme_rational{2, 180000},
            cme_timestamp_unknown(),
            cme_timestamp_unknown(),
            cme_timestamp_unknown()) != CME_STATUS_INVALID_ARGUMENT) {
        cme_buffer_destroy(payload);
        return 6;
    }
    if (cme_packet_set_timing(
            &packet,
            time_base,
            cme_timestamp_from_value(9000),
            cme_timestamp_from_value(8990),
            cme_timestamp_from_value(3003)) != CME_STATUS_OK ||
        cme_packet_validate(&packet) != CME_STATUS_OK) {
        cme_buffer_destroy(payload);
        return 5;
    }
    if (cme_packet_set_timing(
            &packet,
            time_base,
            cme_timestamp_unknown(),
            cme_timestamp_unknown(),
            cme_timestamp_from_value(-1)) != CME_STATUS_INVALID_ARGUMENT) {
        cme_buffer_destroy(payload);
        return 7;
    }

    cme_frame frame{};
    cme_frame_init(&frame);
    frame.data = payload; /* borrowed reference */
    if (cme_frame_set_timing(
            &frame,
            time_base,
            cme_timestamp_from_value(9000),
            cme_timestamp_from_value(3003)) != CME_STATUS_OK ||
        cme_frame_validate(&frame) != CME_STATUS_OK) {
        cme_buffer_destroy(payload);
        return 8;
    }

    cme_buffer_destroy(payload);
    return 0;
}
