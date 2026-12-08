#include "cme/cme.h"

#include "internal/checked_math.hpp"
#include "internal/diagnostics.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>

namespace {

thread_local cme_error last_error{CME_STATUS_OK, {0}};

void clear_error() noexcept {
    last_error.code = CME_STATUS_OK;
    last_error.message[0] = '\0';
}

cme_status fail(const cme_status status, const char* message) noexcept {
    last_error.code = status;
    const char* source = (message != nullptr) ? message : "Unspecified CME error";
    const std::size_t length = std::min(
        std::strlen(source), static_cast<std::size_t>(CME_ERROR_MESSAGE_CAPACITY - 1U));
    std::memcpy(last_error.message, source, length);
    last_error.message[length] = '\0';
    return status;
}

std::uint64_t unsigned_magnitude(const std::int64_t value) noexcept {
    if (value >= 0) {
        return static_cast<std::uint64_t>(value);
    }
    return static_cast<std::uint64_t>(-(value + 1)) + 1U;
}

std::uint64_t gcd_u64(std::uint64_t left, std::uint64_t right) noexcept {
    while (right != 0U) {
        const std::uint64_t remainder = left % right;
        left = right;
        right = remainder;
    }
    return left;
}

bool make_signed_value(
    const std::uint64_t magnitude,
    const bool negative,
    std::int64_t& output) noexcept {
    const std::uint64_t signed_max =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (!negative) {
        if (magnitude > signed_max) {
            return false;
        }
        output = static_cast<std::int64_t>(magnitude);
        return true;
    }

    if (magnitude > signed_max + 1U) {
        return false;
    }
    if (magnitude == signed_max + 1U) {
        output = std::numeric_limits<std::int64_t>::min();
    } else {
        output = -static_cast<std::int64_t>(magnitude);
    }
    return true;
}

bool valid_time_base(const cme_rational time_base) noexcept {
    if (time_base.numerator <= 0 || time_base.denominator <= 0) {
        return false;
    }
    return gcd_u64(
        static_cast<std::uint64_t>(time_base.numerator),
        static_cast<std::uint64_t>(time_base.denominator)) == 1U;
}

bool valid_timestamp(const cme_timestamp timestamp) noexcept {
    return (timestamp.flags & ~CME_TIMESTAMP_FLAG_VALID) == 0U;
}

bool valid_duration(const cme_timestamp duration) noexcept {
    return valid_timestamp(duration) &&
           (!cme_timestamp_is_valid(duration) || duration.value >= 0);
}

} // namespace

namespace cme::internal {
void clear_diagnostic() noexcept {
    ::clear_error();
}
cme_status set_diagnostic(const cme_status status, const char* message) noexcept {
    return ::fail(status, message);
}
} // namespace cme::internal

struct cme_buffer {
    std::unique_ptr<std::uint8_t[]> storage;
    std::uint64_t size{0U};
    std::uint64_t capacity{0U};
    std::uint64_t max_capacity{0U};
};

namespace {

cme_status ensure_capacity(cme_buffer* buffer, const std::uint64_t required) {
    if (required <= buffer->capacity) {
        return CME_STATUS_OK;
    }

    constexpr std::uint64_t initial_growth = 64U;
    std::uint64_t target = buffer->capacity;
    if (target == 0U) {
        target = std::min(initial_growth, buffer->max_capacity);
    }
    while (target < required) {
        if (target > buffer->max_capacity / 2U) {
            target = buffer->max_capacity;
            break;
        }
        target *= 2U;
    }
    if (target < required) {
        target = required;
    }
    return cme_buffer_reserve(buffer, target);
}

} // namespace

extern "C" CME_API cme_version cme_get_version(void) {
    clear_error();
    return {CME_VERSION_MAJOR, CME_VERSION_MINOR, CME_VERSION_PATCH};
}

extern "C" CME_API const char* cme_get_version_string(void) {
    clear_error();
    return "0.10.0";
}

extern "C" CME_API std::uint32_t cme_get_abi_version(void) {
    clear_error();
    return CME_ABI_VERSION;
}

extern "C" CME_API const char* cme_status_string(const cme_status status) {
    switch (status) {
        case CME_STATUS_OK: return "ok";
        case CME_STATUS_INVALID_ARGUMENT: return "invalid argument";
        case CME_STATUS_INVALID_STATE: return "invalid state";
        case CME_STATUS_OUT_OF_RANGE: return "out of range";
        case CME_STATUS_OVERFLOW: return "integer overflow";
        case CME_STATUS_OUT_OF_MEMORY: return "out of memory";
        case CME_STATUS_BUFFER_LIMIT_EXCEEDED: return "buffer limit exceeded";
        case CME_STATUS_END_OF_STREAM: return "end of stream";
        case CME_STATUS_BITSTREAM_ERROR: return "invalid bitstream";
        case CME_STATUS_UNSUPPORTED: return "unsupported operation";
        case CME_STATUS_INTERNAL_ERROR: return "internal error";
        case CME_STATUS_IO_ERROR: return "I/O error";
        case CME_STATUS_CANCELLED: return "cancelled";
        case CME_STATUS_WOULD_BLOCK: return "would block";
        default: return "unknown status";
    }
}

extern "C" CME_API void cme_get_last_error(cme_error* out_error) {
    if (out_error == nullptr) {
        return;
    }
    *out_error = last_error;
}

extern "C" CME_API cme_status cme_rational_make(
    const std::int64_t numerator,
    const std::int64_t denominator,
    cme_rational* out_value) {
    clear_error();
    if (out_value == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "out_value must not be null");
    }
    if (denominator == 0) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "rational denominator must not be zero");
    }

    if (numerator == 0) {
        *out_value = {0, 1};
        return CME_STATUS_OK;
    }

    const std::uint64_t numerator_magnitude = unsigned_magnitude(numerator);
    const std::uint64_t denominator_magnitude = unsigned_magnitude(denominator);
    const std::uint64_t divisor = gcd_u64(numerator_magnitude, denominator_magnitude);
    const std::uint64_t reduced_numerator = numerator_magnitude / divisor;
    const std::uint64_t reduced_denominator = denominator_magnitude / divisor;

    std::int64_t normalized_numerator = 0;
    const bool negative = (numerator < 0) != (denominator < 0);
    if (reduced_denominator >
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) ||
        !make_signed_value(reduced_numerator, negative, normalized_numerator)) {
        return fail(CME_STATUS_OVERFLOW, "normalized rational does not fit in int64_t");
    }

    out_value->numerator = normalized_numerator;
    out_value->denominator = static_cast<std::int64_t>(reduced_denominator);
    return CME_STATUS_OK;
}

extern "C" CME_API cme_timestamp cme_timestamp_unknown(void) {
    clear_error();
    return {0, 0U};
}

extern "C" CME_API cme_timestamp cme_timestamp_from_value(const std::int64_t value) {
    clear_error();
    return {value, CME_TIMESTAMP_FLAG_VALID};
}

extern "C" CME_API std::int32_t cme_timestamp_is_valid(const cme_timestamp timestamp) {
    clear_error();
    return ((timestamp.flags & CME_TIMESTAMP_FLAG_VALID) != 0U) ? 1 : 0;
}

extern "C" CME_API cme_status cme_buffer_create(
    const std::uint64_t max_capacity,
    cme_buffer** out_buffer) {
    clear_error();
    if (out_buffer == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "out_buffer must not be null");
    }
    *out_buffer = nullptr;
    if (max_capacity == 0U) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "max_capacity must be greater than zero");
    }
    if (!cme::internal::fits_size_t(max_capacity)) {
        return fail(CME_STATUS_OVERFLOW, "max_capacity does not fit size_t");
    }

    cme_buffer* created = new (std::nothrow) cme_buffer{};
    if (created == nullptr) {
        return fail(CME_STATUS_OUT_OF_MEMORY, "failed to allocate buffer handle");
    }
    created->max_capacity = max_capacity;
    *out_buffer = created;
    return CME_STATUS_OK;
}

extern "C" CME_API void cme_buffer_destroy(cme_buffer* buffer) {
    clear_error();
    delete buffer;
}

extern "C" CME_API cme_status cme_buffer_reserve(
    cme_buffer* buffer,
    const std::uint64_t capacity) {
    clear_error();
    if (buffer == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "buffer must not be null");
    }
    if (capacity > buffer->max_capacity) {
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "requested capacity exceeds buffer limit");
    }
    if (capacity <= buffer->capacity) {
        return CME_STATUS_OK;
    }
    if (!cme::internal::fits_size_t(capacity)) {
        return fail(CME_STATUS_OVERFLOW, "requested capacity does not fit size_t");
    }

    std::unique_ptr<std::uint8_t[]> replacement(
        new (std::nothrow) std::uint8_t[static_cast<std::size_t>(capacity)]);
    if (!replacement) {
        return fail(CME_STATUS_OUT_OF_MEMORY, "failed to reserve buffer storage");
    }
    if (buffer->size > 0U) {
        std::memcpy(replacement.get(), buffer->storage.get(), static_cast<std::size_t>(buffer->size));
    }
    buffer->storage = std::move(replacement);
    buffer->capacity = capacity;
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_buffer_resize(
    cme_buffer* buffer,
    const std::uint64_t size) {
    clear_error();
    if (buffer == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "buffer must not be null");
    }
    if (size > buffer->max_capacity) {
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "requested size exceeds buffer limit");
    }
    if (!cme::internal::fits_size_t(size)) {
        return fail(CME_STATUS_OVERFLOW, "requested size does not fit size_t");
    }
    if (size > buffer->capacity) {
        const cme_status reserve_status = ensure_capacity(buffer, size);
        if (reserve_status != CME_STATUS_OK) {
            return reserve_status;
        }
    }
    if (size > buffer->size) {
        std::memset(
            buffer->storage.get() + static_cast<std::size_t>(buffer->size),
            0,
            static_cast<std::size_t>(size - buffer->size));
    }
    buffer->size = size;
    clear_error();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_buffer_append(
    cme_buffer* buffer,
    const std::uint8_t* data,
    const std::uint64_t size) {
    clear_error();
    if (buffer == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "buffer must not be null");
    }
    if (size == 0U) {
        return CME_STATUS_OK;
    }
    if (data == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "data must not be null when size is non-zero");
    }

    std::uint64_t new_size = 0U;
    if (!cme::internal::checked_add_u64(buffer->size, size, new_size)) {
        return fail(CME_STATUS_OVERFLOW, "buffer size addition overflowed uint64_t");
    }
    if (new_size > buffer->max_capacity) {
        return fail(CME_STATUS_BUFFER_LIMIT_EXCEEDED, "append would exceed buffer limit");
    }
    if (!cme::internal::fits_size_t(size) || !cme::internal::fits_size_t(new_size)) {
        return fail(CME_STATUS_OVERFLOW, "append size does not fit size_t");
    }

    std::unique_ptr<std::uint8_t[]> alias_copy;
    const std::uint8_t* source = data;
    if (buffer->storage && buffer->size > 0U) {
        const auto source_address = reinterpret_cast<std::uintptr_t>(data);
        const auto storage_address = reinterpret_cast<std::uintptr_t>(buffer->storage.get());
        if (source_address >= storage_address) {
            const std::uintptr_t offset = source_address - storage_address;
            if (offset < buffer->capacity) {
                if (offset >= buffer->size ||
                    size > buffer->size - static_cast<std::uint64_t>(offset)) {
                    return fail(CME_STATUS_INVALID_ARGUMENT, "aliased append range exceeds current buffer data");
                }
                alias_copy.reset(new (std::nothrow) std::uint8_t[static_cast<std::size_t>(size)]);
                if (!alias_copy) {
                    return fail(CME_STATUS_OUT_OF_MEMORY, "failed to copy aliased append source");
                }
                std::memcpy(alias_copy.get(), data, static_cast<std::size_t>(size));
                source = alias_copy.get();
            }
        }
    }

    if (new_size > buffer->capacity) {
        const cme_status reserve_status = ensure_capacity(buffer, new_size);
        if (reserve_status != CME_STATUS_OK) {
            return reserve_status;
        }
    }
    std::memcpy(
        buffer->storage.get() + static_cast<std::size_t>(buffer->size),
        source,
        static_cast<std::size_t>(size));
    buffer->size = new_size;
    clear_error();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_buffer_clear(cme_buffer* buffer) {
    clear_error();
    if (buffer == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "buffer must not be null");
    }
    buffer->size = 0U;
    return CME_STATUS_OK;
}

extern "C" CME_API std::uint64_t cme_buffer_size(const cme_buffer* buffer) {
    if (buffer == nullptr) {
        (void)fail(CME_STATUS_INVALID_ARGUMENT, "buffer must not be null");
        return 0U;
    }
    clear_error();
    return buffer->size;
}

extern "C" CME_API std::uint64_t cme_buffer_capacity(const cme_buffer* buffer) {
    if (buffer == nullptr) {
        (void)fail(CME_STATUS_INVALID_ARGUMENT, "buffer must not be null");
        return 0U;
    }
    clear_error();
    return buffer->capacity;
}

extern "C" CME_API std::uint64_t cme_buffer_max_capacity(const cme_buffer* buffer) {
    if (buffer == nullptr) {
        (void)fail(CME_STATUS_INVALID_ARGUMENT, "buffer must not be null");
        return 0U;
    }
    clear_error();
    return buffer->max_capacity;
}

extern "C" CME_API std::uint8_t* cme_buffer_data(cme_buffer* buffer) {
    if (buffer == nullptr) {
        (void)fail(CME_STATUS_INVALID_ARGUMENT, "buffer must not be null");
        return nullptr;
    }
    clear_error();
    return (buffer->size == 0U) ? nullptr : buffer->storage.get();
}

extern "C" CME_API const std::uint8_t* cme_buffer_const_data(const cme_buffer* buffer) {
    if (buffer == nullptr) {
        (void)fail(CME_STATUS_INVALID_ARGUMENT, "buffer must not be null");
        return nullptr;
    }
    clear_error();
    return (buffer->size == 0U) ? nullptr : buffer->storage.get();
}

extern "C" CME_API void cme_packet_init(cme_packet* packet) {
    if (packet == nullptr) {
        (void)fail(CME_STATUS_INVALID_ARGUMENT, "packet must not be null");
        return;
    }
    clear_error();
    packet->payload = nullptr;
    packet->pts = {0, 0U};
    packet->dts = {0, 0U};
    packet->duration = {0, 0U};
    packet->time_base = {0, 1};
    packet->stream_index = 0U;
    packet->flags = 0U;
}

extern "C" CME_API cme_status cme_packet_set_timing(
    cme_packet* packet,
    const cme_rational time_base,
    const cme_timestamp pts,
    const cme_timestamp dts,
    const cme_timestamp duration) {
    clear_error();
    if (packet == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "packet must not be null");
    }
    if (!valid_time_base(time_base)) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "packet time base must be positive");
    }
    if (!valid_timestamp(pts) || !valid_timestamp(dts) || !valid_duration(duration)) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "packet contains an invalid timestamp");
    }
    packet->time_base = time_base;
    packet->pts = pts;
    packet->dts = dts;
    packet->duration = duration;
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_packet_validate(const cme_packet* packet) {
    clear_error();
    if (packet == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "packet must not be null");
    }
    if (packet->payload == nullptr) {
        return fail(CME_STATUS_INVALID_STATE, "packet payload has not been assigned");
    }
    if (!valid_time_base(packet->time_base) || !valid_timestamp(packet->pts) ||
        !valid_timestamp(packet->dts) || !valid_duration(packet->duration)) {
        return fail(CME_STATUS_INVALID_STATE, "packet timing metadata is invalid");
    }
    return CME_STATUS_OK;
}

extern "C" CME_API void cme_frame_init(cme_frame* frame) {
    if (frame == nullptr) {
        (void)fail(CME_STATUS_INVALID_ARGUMENT, "frame must not be null");
        return;
    }
    clear_error();
    frame->data = nullptr;
    frame->pts = {0, 0U};
    frame->duration = {0, 0U};
    frame->time_base = {0, 1};
    frame->stream_index = 0U;
    frame->flags = 0U;
}

extern "C" CME_API cme_status cme_frame_set_timing(
    cme_frame* frame,
    const cme_rational time_base,
    const cme_timestamp pts,
    const cme_timestamp duration) {
    clear_error();
    if (frame == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "frame must not be null");
    }
    if (!valid_time_base(time_base)) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "frame time base must be positive");
    }
    if (!valid_timestamp(pts) || !valid_duration(duration)) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "frame contains an invalid timestamp");
    }
    frame->time_base = time_base;
    frame->pts = pts;
    frame->duration = duration;
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_frame_validate(const cme_frame* frame) {
    clear_error();
    if (frame == nullptr) {
        return fail(CME_STATUS_INVALID_ARGUMENT, "frame must not be null");
    }
    if (frame->data == nullptr) {
        return fail(CME_STATUS_INVALID_STATE, "frame data has not been assigned");
    }
    if (!valid_time_base(frame->time_base) || !valid_timestamp(frame->pts) ||
        !valid_duration(frame->duration)) {
        return fail(CME_STATUS_INVALID_STATE, "frame timing metadata is invalid");
    }
    return CME_STATUS_OK;
}
