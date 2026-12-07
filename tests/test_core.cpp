#include "cme/cme.h"

#include <cstdint>
#include <limits>
#include <cstring>
#include <string>
#include <thread>

int main() {
    cme_rational rational{};
    if (cme_rational_make(-6, -8, &rational) != CME_STATUS_OK ||
        rational.numerator != 3 || rational.denominator != 4) {
        return 1;
    }
    if (cme_rational_make(0, std::numeric_limits<std::int64_t>::min(), &rational) != CME_STATUS_OK ||
        rational.numerator != 0 || rational.denominator != 1) {
        return 2;
    }
    if (cme_rational_make(
            std::numeric_limits<std::int64_t>::min(),
            std::numeric_limits<std::int64_t>::min(),
            &rational) != CME_STATUS_OK || rational.numerator != 1 || rational.denominator != 1) {
        return 3;
    }
    if (cme_rational_make(1, 0, &rational) != CME_STATUS_INVALID_ARGUMENT) {
        return 4;
    }

    cme_error error{};
    cme_get_last_error(&error);
    if (error.code != CME_STATUS_INVALID_ARGUMENT || error.message[0] == '\0') {
        return 5;
    }
    if (std::strcmp(cme_status_string(error.code), "invalid argument") != 0) {
        return 6;
    }
    cme_get_last_error(&error);
    if (error.code != CME_STATUS_INVALID_ARGUMENT || error.message[0] == '\0') {
        return 7;
    }

    const std::string main_thread_message = error.message;
    bool worker_thread_diagnostic_ok = false;
    std::thread worker([&worker_thread_diagnostic_ok]() {
        const cme_status worker_status = cme_buffer_reserve(nullptr, 1U);
        cme_error worker_error{};
        cme_get_last_error(&worker_error);
        worker_thread_diagnostic_ok =
            worker_status == CME_STATUS_INVALID_ARGUMENT &&
            worker_error.code == CME_STATUS_INVALID_ARGUMENT &&
            std::strstr(worker_error.message, "buffer") != nullptr;
    });
    worker.join();
    cme_get_last_error(&error);
    if (!worker_thread_diagnostic_ok || error.code != CME_STATUS_INVALID_ARGUMENT ||
        main_thread_message != error.message) {
        return 8;
    }

    const cme_timestamp unknown = cme_timestamp_unknown();
    const cme_timestamp known = cme_timestamp_from_value(-17);
    if (cme_timestamp_is_valid(unknown) != 0 || cme_timestamp_is_valid(known) != 1 ||
        known.value != -17) {
        return 9;
    }

    return 0;
}
