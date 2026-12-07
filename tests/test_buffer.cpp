#include "cme/cme.h"

#include <cstdint>

int main() {
    cme_buffer* buffer = nullptr;
    if (cme_buffer_create(8U, &buffer) != CME_STATUS_OK || buffer == nullptr) {
        return 1;
    }
    if (cme_buffer_max_capacity(buffer) != 8U || cme_buffer_size(buffer) != 0U ||
        cme_buffer_data(buffer) != nullptr) {
        cme_buffer_destroy(buffer);
        return 2;
    }

    const std::uint8_t first[] = {1U, 2U, 3U};
    if (cme_buffer_append(buffer, first, sizeof(first)) != CME_STATUS_OK) {
        cme_buffer_destroy(buffer);
        return 3;
    }
    if (cme_buffer_reserve(buffer, 8U) != CME_STATUS_OK || cme_buffer_capacity(buffer) != 8U) {
        cme_buffer_destroy(buffer);
        return 4;
    }
    const std::uint8_t* existing = cme_buffer_const_data(buffer);
    if (cme_buffer_append(buffer, existing + 4, 1U) != CME_STATUS_INVALID_ARGUMENT) {
        cme_buffer_destroy(buffer);
        return 5;
    }
    if (cme_buffer_append(buffer, existing + 1, 2U) != CME_STATUS_OK) {
        cme_buffer_destroy(buffer);
        return 4;
    }
    const std::uint8_t expected[] = {1U, 2U, 3U, 2U, 3U};
    const std::uint8_t* data = cme_buffer_const_data(buffer);
    for (std::uint64_t index = 0U; index < sizeof(expected); ++index) {
        if (data[index] != expected[index]) {
            cme_buffer_destroy(buffer);
            return 5;
        }
    }

    if (cme_buffer_reserve(buffer, 9U) != CME_STATUS_BUFFER_LIMIT_EXCEEDED ||
        cme_buffer_resize(buffer, 9U) != CME_STATUS_BUFFER_LIMIT_EXCEEDED) {
        cme_buffer_destroy(buffer);
        return 6;
    }
    if (cme_buffer_resize(buffer, 7U) != CME_STATUS_OK || cme_buffer_size(buffer) != 7U) {
        cme_buffer_destroy(buffer);
        return 7;
    }
    data = cme_buffer_const_data(buffer);
    if (data[5] != 0U || data[6] != 0U) {
        cme_buffer_destroy(buffer);
        return 8;
    }

    if (cme_buffer_resize(buffer, 2U) != CME_STATUS_OK) {
        cme_buffer_destroy(buffer);
        return 9;
    }
    existing = cme_buffer_const_data(buffer);
    if (cme_buffer_append(buffer, existing, 2U) != CME_STATUS_OK) {
        cme_buffer_destroy(buffer);
        return 10;
    }
    data = cme_buffer_const_data(buffer);
    if (data[0] != 1U || data[1] != 2U || data[2] != 1U || data[3] != 2U) {
        cme_buffer_destroy(buffer);
        return 11;
    }

    if (cme_buffer_clear(buffer) != CME_STATUS_OK || cme_buffer_size(buffer) != 0U ||
        cme_buffer_const_data(buffer) != nullptr) {
        cme_buffer_destroy(buffer);
        return 12;
    }
    cme_buffer_destroy(buffer);

    if (cme_buffer_create(0U, &buffer) != CME_STATUS_INVALID_ARGUMENT || buffer != nullptr) {
        return 13;
    }
    return 0;
}
