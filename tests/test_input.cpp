#include "cme/cme.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

struct CallbackState {
    std::vector<std::uint8_t> bytes;
    std::uint64_t position{0U};
    std::uint64_t max_chunk{2U};
    bool block_once{false};
    bool return_zero_progress{false};
    bool overreport{false};
    bool throw_on_read{false};
    bool block_until_cancelled{false};
    bool callback_cancelled{false};
    bool callback_entered{false};
    std::mutex mutex;
    std::condition_variable condition;
    int cancel_count{0};
    int close_count{0};
};

cme_status callback_read(
    void* user_data,
    std::uint8_t* destination,
    const std::uint64_t capacity,
    std::uint64_t* out_bytes_read) {
    auto& state = *static_cast<CallbackState*>(user_data);
    *out_bytes_read = 0U;
    if (state.block_until_cancelled) {
        std::unique_lock<std::mutex> lock(state.mutex);
        state.callback_entered = true;
        state.condition.notify_all();
        state.condition.wait(lock, [&state]() { return state.callback_cancelled; });
        return CME_STATUS_CANCELLED;
    }
    if (state.throw_on_read) {
        throw std::runtime_error("intentional callback exception");
    }
    if (state.overreport) {
        *out_bytes_read = capacity + 1U;
        return CME_STATUS_OK;
    }
    if (state.return_zero_progress) {
        return CME_STATUS_OK;
    }
    if (state.block_once) {
        state.block_once = false;
        return CME_STATUS_WOULD_BLOCK;
    }
    if (state.position >= static_cast<std::uint64_t>(state.bytes.size())) {
        return CME_STATUS_END_OF_STREAM;
    }
    const std::uint64_t remaining =
        static_cast<std::uint64_t>(state.bytes.size()) - state.position;
    const std::uint64_t count = std::min({capacity, remaining, state.max_chunk});
    std::memcpy(
        destination,
        state.bytes.data() + static_cast<std::size_t>(state.position),
        static_cast<std::size_t>(count));
    state.position += count;
    *out_bytes_read = count;
    return CME_STATUS_OK;
}

cme_status callback_seek(void* user_data, const std::uint64_t offset) {
    auto& state = *static_cast<CallbackState*>(user_data);
    if (offset > static_cast<std::uint64_t>(state.bytes.size())) {
        return CME_STATUS_OUT_OF_RANGE;
    }
    state.position = offset;
    return CME_STATUS_OK;
}

cme_status callback_tell(void* user_data, std::uint64_t* out_position) {
    const auto& state = *static_cast<CallbackState*>(user_data);
    *out_position = state.position;
    return CME_STATUS_OK;
}

cme_status callback_size(void* user_data, std::uint64_t* out_size) {
    const auto& state = *static_cast<CallbackState*>(user_data);
    *out_size = static_cast<std::uint64_t>(state.bytes.size());
    return CME_STATUS_OK;
}

void callback_cancel(void* user_data) {
    auto& state = *static_cast<CallbackState*>(user_data);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        ++state.cancel_count;
        state.callback_cancelled = true;
    }
    state.condition.notify_all();
}

void callback_close(void* user_data) {
    auto& state = *static_cast<CallbackState*>(user_data);
    ++state.close_count;
}

cme_input_callbacks make_callbacks(CallbackState& state) {
    cme_input_callbacks callbacks{};
    callbacks.struct_size = static_cast<std::uint32_t>(sizeof(callbacks));
    callbacks.user_data = &state;
    callbacks.read = callback_read;
    callbacks.seek = callback_seek;
    callbacks.tell = callback_tell;
    callbacks.size = callback_size;
    callbacks.cancel = callback_cancel;
    callbacks.close = callback_close;
    return callbacks;
}

int test_memory_input() {
    std::array<std::uint8_t, 6> source{10U, 20U, 30U, 40U, 50U, 60U};
    std::array<std::uint8_t, 6> expected = source;
    cme_input* input = nullptr;
    if (cme_input_open_memory(source.data(), source.size(), &input) != CME_STATUS_OK || input == nullptr) {
        return 1;
    }

    /* The source is copied; later caller mutations must not affect the input. */
    source[0] = 99U;
    std::uint64_t size = 0U;
    std::uint64_t position = 99U;
    if (cme_input_get_size(input, &size) != CME_STATUS_OK || size != expected.size() ||
        cme_input_tell(input, &position) != CME_STATUS_OK || position != 0U) {
        cme_input_destroy(input);
        return 2;
    }

    std::array<std::uint8_t, 3> first{};
    std::uint64_t read_count = 0U;
    if (cme_input_read(input, first.data(), first.size(), &read_count) != CME_STATUS_OK ||
        read_count != first.size() || first[0] != expected[0] || first[2] != expected[2]) {
        cme_input_destroy(input);
        return 3;
    }
    if (cme_input_tell(input, &position) != CME_STATUS_OK || position != 3U) {
        cme_input_destroy(input);
        return 4;
    }

    if (cme_input_seek(input, std::numeric_limits<std::uint64_t>::max()) != CME_STATUS_OUT_OF_RANGE ||
        cme_input_tell(input, &position) != CME_STATUS_OK || position != 3U) {
        cme_input_destroy(input);
        return 5;
    }
    if (cme_input_seek(input, size) != CME_STATUS_OK ||
        cme_input_read(input, first.data(), first.size(), &read_count) != CME_STATUS_END_OF_STREAM ||
        read_count != 0U) {
        cme_input_destroy(input);
        return 6;
    }
    if (cme_input_read(input, nullptr, 0U, &read_count) != CME_STATUS_OK || read_count != 0U) {
        cme_input_destroy(input);
        return 7;
    }
    if (cme_input_read(input, first.data(), first.size(), nullptr) != CME_STATUS_INVALID_ARGUMENT) {
        cme_input_destroy(input);
        return 8;
    }
    cme_input_destroy(input);

    input = nullptr;
    if (cme_input_open_memory(nullptr, 1U, &input) != CME_STATUS_INVALID_ARGUMENT || input != nullptr) {
        return 9;
    }
    if (cme_input_open_memory(nullptr, 0U, &input) != CME_STATUS_OK || input == nullptr) {
        return 10;
    }
    if (cme_input_read(input, first.data(), first.size(), &read_count) != CME_STATUS_END_OF_STREAM ||
        read_count != 0U) {
        cme_input_destroy(input);
        return 11;
    }
    cme_input_destroy(input);
    return 0;
}

int test_file_input() {
    const std::filesystem::path path = std::filesystem::temp_directory_path() /
        std::filesystem::path(u8"cme_m2_\u97F3\u89C6\u9891_\u6D4B\u8BD5.bin");
    const std::array<std::uint8_t, 5> payload{0x00U, 0x7FU, 0x80U, 0xFEU, 0xFFU};
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        if (!output.is_open()) {
            return 1;
        }
        output.write(reinterpret_cast<const char*>(payload.data()),
                     static_cast<std::streamsize>(payload.size()));
        if (!output) {
            return 2;
        }
    }

    const auto path_u8 = path.u8string();
    const std::string utf8_path(
        reinterpret_cast<const char*>(path_u8.data()), path_u8.size());
    cme_input* input = nullptr;
    if (cme_input_open_file(utf8_path.c_str(), &input) != CME_STATUS_OK || input == nullptr) {
        std::filesystem::remove(path);
        return 3;
    }

    std::uint64_t size = 0U;
    std::uint64_t position = 0U;
    std::array<std::uint8_t, 8> buffer{};
    std::uint64_t count = 0U;
    const bool metadata_ok =
        cme_input_get_size(input, &size) == CME_STATUS_OK && size == payload.size() &&
        cme_input_tell(input, &position) == CME_STATUS_OK && position == 0U;
    const bool read_ok =
        cme_input_read(input, buffer.data(), buffer.size(), &count) == CME_STATUS_OK &&
        count == payload.size() && std::equal(payload.begin(), payload.end(), buffer.begin());
    const bool eof_ok =
        cme_input_read(input, buffer.data(), buffer.size(), &count) == CME_STATUS_END_OF_STREAM && count == 0U;
    const bool seek_ok = cme_input_seek(input, 2U) == CME_STATUS_OK &&
                         cme_input_read(input, buffer.data(), 2U, &count) == CME_STATUS_OK &&
                         count == 2U && buffer[0] == payload[2] && buffer[1] == payload[3];
    const bool end_seek_ok = cme_input_seek(input, size) == CME_STATUS_OK;
    const bool beyond_end_rejected = cme_input_seek(input, size + 1U) == CME_STATUS_OUT_OF_RANGE;
    cme_input_destroy(input);
    std::filesystem::remove(path);

    if (!metadata_ok) return 4;
    if (!read_ok) return 5;
    if (!eof_ok) return 6;
    if (!seek_ok) return 7;
    if (!end_seek_ok || !beyond_end_rejected) return 8;

    input = nullptr;
    if (cme_input_open_file(nullptr, &input) != CME_STATUS_INVALID_ARGUMENT || input != nullptr) {
        return 9;
    }
    if (cme_input_open_file("", &input) != CME_STATUS_INVALID_ARGUMENT || input != nullptr) {
        return 10;
    }
    const char invalid_utf8_path[] = {static_cast<char>(0xC0), static_cast<char>(0xAF), '\0'};
    if (cme_input_open_file(invalid_utf8_path, &input) != CME_STATUS_INVALID_ARGUMENT || input != nullptr) {
        return 11;
    }
    return 0;
}

int test_callback_input() {
    CallbackState state;
    state.bytes = {1U, 2U, 3U, 4U, 5U, 6U};
    cme_input_callbacks callbacks = make_callbacks(state);
    cme_input* input = nullptr;
    if (cme_input_open_callbacks(&callbacks, &input) != CME_STATUS_OK || input == nullptr) {
        return 1;
    }

    std::uint64_t size = 0U;
    std::uint64_t position = 0U;
    std::array<std::uint8_t, 4> buffer{};
    std::uint64_t count = 0U;
    if (cme_input_get_size(input, &size) != CME_STATUS_OK || size != 6U ||
        cme_input_tell(input, &position) != CME_STATUS_OK || position != 0U) {
        cme_input_destroy(input);
        return 2;
    }
    if (cme_input_read(input, buffer.data(), buffer.size(), &count) != CME_STATUS_OK ||
        count != 2U || buffer[0] != 1U || buffer[1] != 2U) {
        cme_input_destroy(input);
        return 3;
    }
    if (cme_input_tell(input, &position) != CME_STATUS_OK || position != 2U ||
        cme_input_seek(input, 5U) != CME_STATUS_OK) {
        cme_input_destroy(input);
        return 4;
    }
    if (cme_input_read(input, buffer.data(), buffer.size(), &count) != CME_STATUS_OK ||
        count != 1U || buffer[0] != 6U) {
        cme_input_destroy(input);
        return 5;
    }
    if (cme_input_read(input, buffer.data(), buffer.size(), &count) != CME_STATUS_END_OF_STREAM || count != 0U) {
        cme_input_destroy(input);
        return 6;
    }
    cme_input_destroy(input);
    if (state.close_count != 1) {
        return 7;
    }

    CallbackState stream_state;
    stream_state.bytes = {7U, 8U, 9U};
    stream_state.block_once = true;
    cme_input_callbacks stream_callbacks = make_callbacks(stream_state);
    stream_callbacks.seek = nullptr;
    stream_callbacks.tell = nullptr;
    stream_callbacks.size = nullptr;
    if (cme_input_open_callbacks(&stream_callbacks, &input) != CME_STATUS_OK || input == nullptr) {
        return 8;
    }
    if (cme_input_get_size(input, &size) != CME_STATUS_UNSUPPORTED || size != 0U ||
        cme_input_tell(input, &position) != CME_STATUS_UNSUPPORTED || position != 0U ||
        cme_input_seek(input, 0U) != CME_STATUS_UNSUPPORTED) {
        cme_input_destroy(input);
        return 9;
    }
    if (cme_input_read(input, buffer.data(), buffer.size(), &count) != CME_STATUS_WOULD_BLOCK || count != 0U) {
        cme_input_destroy(input);
        return 10;
    }
    if (cme_input_read(input, buffer.data(), buffer.size(), &count) != CME_STATUS_OK || count != 2U ||
        buffer[0] != 7U || buffer[1] != 8U) {
        cme_input_destroy(input);
        return 11;
    }
    if (cme_input_cancel(input) != CME_STATUS_OK || stream_state.cancel_count != 1 ||
        cme_input_cancel(input) != CME_STATUS_OK || stream_state.cancel_count != 1) {
        cme_input_destroy(input);
        return 12;
    }
    if (cme_input_read(input, buffer.data(), buffer.size(), &count) != CME_STATUS_CANCELLED || count != 0U ||
        cme_input_read(input, nullptr, 0U, &count) != CME_STATUS_CANCELLED || count != 0U ||
        cme_input_tell(input, &position) != CME_STATUS_CANCELLED || position != 0U) {
        cme_input_destroy(input);
        return 13;
    }
    cme_input_destroy(input);
    if (stream_state.close_count != 1) {
        return 14;
    }

    CallbackState malformed_state;
    cme_input_callbacks malformed = make_callbacks(malformed_state);
    malformed.tell = nullptr; /* seek/tell must be paired */
    if (cme_input_open_callbacks(&malformed, &input) != CME_STATUS_INVALID_ARGUMENT || input != nullptr ||
        malformed_state.close_count != 0) {
        return 15;
    }

    /* A forward-compatible shorter callback table must ignore fields beyond struct_size. */
    CallbackState short_table_state;
    auto short_table = make_callbacks(short_table_state);
    short_table.struct_size = static_cast<std::uint32_t>(
        offsetof(cme_input_callbacks, read) + sizeof(cme_input_read_callback));
    if (cme_input_open_callbacks(&short_table, &input) != CME_STATUS_OK || input == nullptr ||
        cme_input_seek(input, 0U) != CME_STATUS_UNSUPPORTED) {
        if (input != nullptr) cme_input_destroy(input);
        return 25;
    }
    cme_input_destroy(input);
    if (short_table_state.close_count != 0) {
        return 26;
    }

    /* When size is unknown, the callback owns seek bounds and must preserve state on failure. */
    CallbackState failed_seek_state;
    failed_seek_state.bytes = {3U, 4U, 5U};
    auto failed_seek_callbacks = make_callbacks(failed_seek_state);
    failed_seek_callbacks.size = nullptr;
    if (cme_input_open_callbacks(&failed_seek_callbacks, &input) != CME_STATUS_OK || input == nullptr) {
        return 27;
    }
    std::uint64_t failed_seek_position = 99U;
    if (cme_input_seek(input, 99U) != CME_STATUS_OUT_OF_RANGE ||
        cme_input_tell(input, &failed_seek_position) != CME_STATUS_OK || failed_seek_position != 0U) {
        cme_input_destroy(input);
        return 28;
    }
    cme_input_destroy(input);
    if (failed_seek_state.close_count != 1) {
        return 29;
    }

    CallbackState blocking_state;
    blocking_state.block_until_cancelled = true;
    auto blocking_callbacks = make_callbacks(blocking_state);
    blocking_callbacks.seek = nullptr;
    blocking_callbacks.tell = nullptr;
    blocking_callbacks.size = nullptr;
    if (cme_input_open_callbacks(&blocking_callbacks, &input) != CME_STATUS_OK) {
        return 16;
    }
    std::array<std::uint8_t, 4> blocking_buffer{};
    std::uint64_t blocking_count = 0U;
    std::atomic<cme_status> blocking_status{CME_STATUS_INTERNAL_ERROR};
    std::thread reader([&]() {
        blocking_status.store(
            cme_input_read(input, blocking_buffer.data(), blocking_buffer.size(), &blocking_count),
            std::memory_order_release);
    });
    {
        std::unique_lock<std::mutex> lock(blocking_state.mutex);
        blocking_state.condition.wait(lock, [&blocking_state]() { return blocking_state.callback_entered; });
    }
    const cme_status cancel_status = cme_input_cancel(input);
    reader.join();
    if (cancel_status != CME_STATUS_OK ||
        blocking_status.load(std::memory_order_acquire) != CME_STATUS_CANCELLED ||
        blocking_count != 0U || blocking_state.cancel_count != 1) {
        cme_input_destroy(input);
        return 17;
    }
    cme_input_destroy(input);
    if (blocking_state.close_count != 1) {
        return 18;
    }

    CallbackState zero_state;
    zero_state.return_zero_progress = true;
    auto zero_callbacks = make_callbacks(zero_state);
    zero_callbacks.seek = nullptr;
    zero_callbacks.tell = nullptr;
    zero_callbacks.size = nullptr;
    if (cme_input_open_callbacks(&zero_callbacks, &input) != CME_STATUS_OK) {
        return 19;
    }
    if (cme_input_read(input, buffer.data(), buffer.size(), &count) != CME_STATUS_IO_ERROR || count != 0U) {
        cme_input_destroy(input);
        return 20;
    }
    cme_input_destroy(input);

    CallbackState overreport_state;
    overreport_state.overreport = true;
    auto overreport_callbacks = make_callbacks(overreport_state);
    overreport_callbacks.seek = nullptr;
    overreport_callbacks.tell = nullptr;
    overreport_callbacks.size = nullptr;
    if (cme_input_open_callbacks(&overreport_callbacks, &input) != CME_STATUS_OK) {
        return 21;
    }
    if (cme_input_read(input, buffer.data(), buffer.size(), &count) != CME_STATUS_INTERNAL_ERROR || count != 0U) {
        cme_input_destroy(input);
        return 22;
    }
    cme_input_destroy(input);

    CallbackState throwing_state;
    throwing_state.throw_on_read = true;
    auto throwing_callbacks = make_callbacks(throwing_state);
    throwing_callbacks.seek = nullptr;
    throwing_callbacks.tell = nullptr;
    throwing_callbacks.size = nullptr;
    if (cme_input_open_callbacks(&throwing_callbacks, &input) != CME_STATUS_OK) {
        return 23;
    }
    if (cme_input_read(input, buffer.data(), buffer.size(), &count) != CME_STATUS_IO_ERROR || count != 0U) {
        cme_input_destroy(input);
        return 24;
    }
    cme_input_destroy(input);
    return 0;
}

} // namespace

int main() {
    const int memory_result = test_memory_input();
    if (memory_result != 0) return 10 + memory_result;
    const int file_result = test_file_input();
    if (file_result != 0) return 40 + file_result;
    const int callback_result = test_callback_input();
    if (callback_result != 0) return 70 + callback_result;
    return 0;
}
