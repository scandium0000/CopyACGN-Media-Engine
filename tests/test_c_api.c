#include "cme/cme.h"

#include <string.h>

int main(void) {
    cme_rational time_base = {0, 0};
    if (cme_rational_make(1, 1000, &time_base) != CME_STATUS_OK) {
        return 1;
    }
    if (time_base.numerator != 1 || time_base.denominator != 1000) {
        return 2;
    }

    cme_buffer* buffer = 0;
    if (cme_buffer_create(16, &buffer) != CME_STATUS_OK || buffer == 0) {
        return 3;
    }
    {
        const uint8_t payload[] = {0x41, 0x42, 0x43};
        if (cme_buffer_append(buffer, payload, sizeof(payload)) != CME_STATUS_OK) {
            cme_buffer_destroy(buffer);
            return 4;
        }
    }

    cme_packet packet;
    cme_packet_init(&packet);
    packet.payload = buffer;
    if (cme_packet_set_timing(
            &packet,
            time_base,
            cme_timestamp_from_value(0),
            cme_timestamp_unknown(),
            cme_timestamp_from_value(40)) != CME_STATUS_OK ||
        cme_packet_validate(&packet) != CME_STATUS_OK) {
        cme_buffer_destroy(buffer);
        return 5;
    }

    if (strcmp(cme_get_version_string(), "0.2.0") != 0) {
        cme_buffer_destroy(buffer);
        return 6;
    }
    cme_buffer_destroy(buffer);
    return 0;
}
