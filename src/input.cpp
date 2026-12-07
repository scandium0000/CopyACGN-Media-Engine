#include "cme/cme.h"

#include "internal/checked_math.hpp"
#include "internal/diagnostics.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace cme::internal {
namespace {

class InputBackend {
public:
    virtual ~InputBackend() = default;

    virtual cme_status read(
        std::uint8_t* destination,
        std::uint64_t capacity,
        std::uint64_t& bytes_read) = 0;
    virtual bool can_seek() const noexcept = 0;
    virtual cme_status seek(std::uint64_t absolute_offset) = 0;
    virtual cme_status tell(std::uint64_t& position) = 0;
    virtual cme_status get_size(std::uint64_t& size) = 0;
    virtual void cancel() noexcept {}
};

class MemoryInputBackend final : public InputBackend {
public:
    explicit MemoryInputBackend(std::vector<std::uint8_t> bytes) noexcept
        : bytes_(std::move(bytes)) {}

    cme_status read(
        std::uint8_t* destination,
        const std::uint64_t capacity,
        std::uint64_t& bytes_read) override {
        bytes_read = 0U;
        if (position_ >= static_cast<std::uint64_t>(bytes_.size())) {
            return CME_STATUS_END_OF_STREAM;
        }

        const std::uint64_t remaining = static_cast<std::uint64_t>(bytes_.size()) - position_;
        const std::uint64_t count = std::min(capacity, remaining);
        const auto count_size = static_cast<std::size_t>(count);
        std::memcpy(destination, bytes_.data() + static_cast<std::size_t>(position_), count_size);
        position_ += count;
        bytes_read = count;
        return CME_STATUS_OK;
    }

    bool can_seek() const noexcept override { return true; }

    cme_status seek(const std::uint64_t absolute_offset) override {
        if (absolute_offset > static_cast<std::uint64_t>(bytes_.size())) {
            return CME_STATUS_OUT_OF_RANGE;
        }
        position_ = absolute_offset;
        return CME_STATUS_OK;
    }

    cme_status tell(std::uint64_t& position) override {
        position = position_;
        return CME_STATUS_OK;
    }

    cme_status get_size(std::uint64_t& size) override {
        size = static_cast<std::uint64_t>(bytes_.size());
        return CME_STATUS_OK;
    }

private:
    std::vector<std::uint8_t> bytes_;
    std::uint64_t position_{0U};
};

class FileInputBackend final : public InputBackend {
public:
    FileInputBackend(std::ifstream stream, const std::uint64_t size) noexcept
        : stream_(std::move(stream)), size_(size) {}

    cme_status read(
        std::uint8_t* destination,
        const std::uint64_t capacity,
        std::uint64_t& bytes_read) override {
        bytes_read = 0U;
        if (position_ >= size_) {
            return CME_STATUS_END_OF_STREAM;
        }

        const auto max_stream_count = static_cast<std::uint64_t>(
            std::numeric_limits<std::streamsize>::max());
        const std::uint64_t remaining = size_ - position_;
        const auto max_size_count = static_cast<std::uint64_t>(
            std::numeric_limits<std::size_t>::max());
        const std::uint64_t count = std::min(
            {capacity, max_stream_count, max_size_count, remaining});
        stream_.read(reinterpret_cast<char*>(destination), static_cast<std::streamsize>(count));
        const std::streamsize actual = stream_.gcount();
        if (actual > 0) {
            const auto actual_u64 = static_cast<std::uint64_t>(actual);
            if (actual_u64 > std::numeric_limits<std::uint64_t>::max() - position_) {
                return CME_STATUS_OVERFLOW;
            }
            position_ += actual_u64;
            bytes_read = actual_u64;
            return CME_STATUS_OK;
        }
        if (stream_.eof()) {
            return CME_STATUS_END_OF_STREAM;
        }
        return CME_STATUS_IO_ERROR;
    }

    bool can_seek() const noexcept override { return true; }

    cme_status seek(const std::uint64_t absolute_offset) override {
        if (absolute_offset > size_) {
            return CME_STATUS_OUT_OF_RANGE;
        }
        if (absolute_offset > static_cast<std::uint64_t>(
                std::numeric_limits<std::streamoff>::max())) {
            return CME_STATUS_OUT_OF_RANGE;
        }

        stream_.clear();
        stream_.seekg(static_cast<std::streamoff>(absolute_offset), std::ios::beg);
        if (!stream_) {
            return CME_STATUS_IO_ERROR;
        }
        position_ = absolute_offset;
        return CME_STATUS_OK;
    }

    cme_status tell(std::uint64_t& position) override {
        position = position_;
        return CME_STATUS_OK;
    }

    cme_status get_size(std::uint64_t& size) override {
        size = size_;
        return CME_STATUS_OK;
    }

private:
    std::ifstream stream_;
    std::uint64_t size_{0U};
    std::uint64_t position_{0U};
};

class CallbackInputBackend final : public InputBackend {
public:
    explicit CallbackInputBackend(const cme_input_callbacks& callbacks) noexcept
        : callbacks_(callbacks) {}

    ~CallbackInputBackend() override {
        if (owns_user_data_ && callbacks_.close != nullptr) {
            try {
                callbacks_.close(callbacks_.user_data);
            } catch (...) {
                /* Exceptions must never escape a C ABI destruction path. */
            }
        }
    }

    void activate_ownership() noexcept { owns_user_data_ = true; }

    cme_status read(
        std::uint8_t* destination,
        const std::uint64_t capacity,
        std::uint64_t& bytes_read) override {
        try {
            return callbacks_.read(callbacks_.user_data, destination, capacity, &bytes_read);
        } catch (...) {
            bytes_read = 0U;
            return CME_STATUS_IO_ERROR;
        }
    }

    bool can_seek() const noexcept override { return callbacks_.seek != nullptr; }

    cme_status seek(const std::uint64_t absolute_offset) override {
        if (callbacks_.seek == nullptr) {
            return CME_STATUS_UNSUPPORTED;
        }
        try {
            return callbacks_.seek(callbacks_.user_data, absolute_offset);
        } catch (...) {
            return CME_STATUS_IO_ERROR;
        }
    }

    cme_status tell(std::uint64_t& position) override {
        if (callbacks_.tell == nullptr) {
            return CME_STATUS_UNSUPPORTED;
        }
        position = 0U;
        try {
            return callbacks_.tell(callbacks_.user_data, &position);
        } catch (...) {
            return CME_STATUS_IO_ERROR;
        }
    }

    cme_status get_size(std::uint64_t& size) override {
        if (callbacks_.size == nullptr) {
            return CME_STATUS_UNSUPPORTED;
        }
        size = 0U;
        try {
            return callbacks_.size(callbacks_.user_data, &size);
        } catch (...) {
            return CME_STATUS_IO_ERROR;
        }
    }

    void cancel() noexcept override {
        if (callbacks_.cancel != nullptr) {
            try {
                callbacks_.cancel(callbacks_.user_data);
            } catch (...) {
                /* Cancellation is best-effort; the atomic flag still takes effect. */
            }
        }
    }

private:
    cme_input_callbacks callbacks_{};
    bool owns_user_data_{false};
};

bool is_valid_utf8(const char* value) noexcept {
    const auto* cursor = reinterpret_cast<const unsigned char*>(value);
    while (*cursor != 0U) {
        const unsigned char first = *cursor;
        if (first <= 0x7FU) {
            ++cursor;
            continue;
        }
        if (first >= 0xC2U && first <= 0xDFU) {
            if (cursor[1] == 0U || (cursor[1] & 0xC0U) != 0x80U) return false;
            cursor += 2;
            continue;
        }
        if (first >= 0xE0U && first <= 0xEFU) {
            if (cursor[1] == 0U || cursor[2] == 0U ||
                (cursor[1] & 0xC0U) != 0x80U || (cursor[2] & 0xC0U) != 0x80U) {
                return false;
            }
            if ((first == 0xE0U && cursor[1] < 0xA0U) ||
                (first == 0xEDU && cursor[1] >= 0xA0U)) {
                return false;
            }
            cursor += 3;
            continue;
        }
        if (first >= 0xF0U && first <= 0xF4U) {
            if (cursor[1] == 0U || cursor[2] == 0U || cursor[3] == 0U ||
                (cursor[1] & 0xC0U) != 0x80U || (cursor[2] & 0xC0U) != 0x80U ||
                (cursor[3] & 0xC0U) != 0x80U) {
                return false;
            }
            if ((first == 0xF0U && cursor[1] < 0x90U) ||
                (first == 0xF4U && cursor[1] > 0x8FU)) {
                return false;
            }
            cursor += 4;
            continue;
        }
        return false;
    }
    return true;
}

cme_status operational_status(const cme_status status) noexcept {
    if (status == CME_STATUS_END_OF_STREAM || status == CME_STATUS_WOULD_BLOCK ||
        status == CME_STATUS_CANCELLED) {
        clear_diagnostic();
        return status;
    }
    return status;
}

cme_status report_backend_error(const cme_status status, const char* operation) noexcept {
    switch (status) {
        case CME_STATUS_OK:
            clear_diagnostic();
            return CME_STATUS_OK;
        case CME_STATUS_END_OF_STREAM:
        case CME_STATUS_WOULD_BLOCK:
        case CME_STATUS_CANCELLED:
            return operational_status(status);
        case CME_STATUS_INVALID_ARGUMENT:
        case CME_STATUS_INVALID_STATE:
        case CME_STATUS_OUT_OF_RANGE:
        case CME_STATUS_OVERFLOW:
        case CME_STATUS_OUT_OF_MEMORY:
        case CME_STATUS_BUFFER_LIMIT_EXCEEDED:
        case CME_STATUS_BITSTREAM_ERROR:
        case CME_STATUS_UNSUPPORTED:
        case CME_STATUS_INTERNAL_ERROR:
        case CME_STATUS_IO_ERROR:
            return set_diagnostic(status, operation);
        default:
            return set_diagnostic(CME_STATUS_INTERNAL_ERROR, "input backend returned an unknown status");
    }
}

cme_status create_input(
    std::unique_ptr<InputBackend> backend,
    cme_input** out_input) noexcept;

} // namespace
} // namespace cme::internal

struct cme_input {
    std::unique_ptr<cme::internal::InputBackend> backend;
    std::atomic<bool> cancelled{false};
};

namespace cme::internal {
namespace {

cme_status create_input(
    std::unique_ptr<InputBackend> backend,
    cme_input** out_input) noexcept {
    try {
        std::unique_ptr<cme_input> created(new (std::nothrow) cme_input{});
        if (!created) {
            return set_diagnostic(CME_STATUS_OUT_OF_MEMORY, "failed to allocate input handle");
        }
        created->backend = std::move(backend);
        *out_input = created.release();
        return CME_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return set_diagnostic(CME_STATUS_OUT_OF_MEMORY, "failed to allocate input handle");
    } catch (...) {
        return set_diagnostic(CME_STATUS_INTERNAL_ERROR, "unexpected input handle creation failure");
    }
}

bool input_cancelled(const cme_input* input) noexcept {
    return input->cancelled.load(std::memory_order_acquire);
}

} // namespace
} // namespace cme::internal

extern "C" CME_API cme_status cme_input_open_memory(
    const std::uint8_t* data,
    const std::uint64_t size,
    cme_input** out_input) {
    cme::internal::clear_diagnostic();
    if (out_input == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "out_input must not be null");
    }
    *out_input = nullptr;
    if (size > 0U && data == nullptr) {
        return cme::internal::set_diagnostic(
            CME_STATUS_INVALID_ARGUMENT, "data must not be null when size is non-zero");
    }
    if (!cme::internal::fits_size_t(size) ||
        size > static_cast<std::uint64_t>(std::vector<std::uint8_t>().max_size())) {
        return cme::internal::set_diagnostic(CME_STATUS_OVERFLOW, "memory input size does not fit size_t");
    }

    try {
        std::vector<std::uint8_t> copy;
        if (size > 0U) {
            copy.assign(data, data + static_cast<std::size_t>(size));
        }
        auto backend = std::make_unique<cme::internal::MemoryInputBackend>(std::move(copy));
        return cme::internal::create_input(std::move(backend), out_input);
    } catch (const std::bad_alloc&) {
        return cme::internal::set_diagnostic(CME_STATUS_OUT_OF_MEMORY, "failed to copy memory input");
    } catch (...) {
        return cme::internal::set_diagnostic(CME_STATUS_INTERNAL_ERROR, "unexpected memory input creation failure");
    }
}

extern "C" CME_API cme_status cme_input_open_file(
    const char* utf8_path,
    cme_input** out_input) {
    cme::internal::clear_diagnostic();
    if (out_input == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "out_input must not be null");
    }
    *out_input = nullptr;
    if (utf8_path == nullptr || utf8_path[0] == '\0') {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "utf8_path must not be null or empty");
    }
    if (!cme::internal::is_valid_utf8(utf8_path)) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "utf8_path is not valid UTF-8");
    }

    try {
        std::u8string path_utf8;
        for (const auto* cursor = reinterpret_cast<const unsigned char*>(utf8_path);
             *cursor != 0U; ++cursor) {
            path_utf8.push_back(static_cast<char8_t>(*cursor));
        }
        const std::filesystem::path path(path_utf8);
        std::ifstream stream(path, std::ios::binary);
        if (!stream.is_open()) {
            return cme::internal::set_diagnostic(CME_STATUS_IO_ERROR, "failed to open input file");
        }

        stream.seekg(0, std::ios::end);
        const std::streampos end_position = stream.tellg();
        if (end_position < std::streampos(0)) {
            return cme::internal::set_diagnostic(CME_STATUS_IO_ERROR, "failed to determine input file size");
        }
        const std::streamoff end_offset = static_cast<std::streamoff>(end_position);
        if (end_offset < 0) {
            return cme::internal::set_diagnostic(CME_STATUS_IO_ERROR, "input file reported a negative size");
        }
        const auto size = static_cast<std::uint64_t>(end_offset);
        stream.clear();
        stream.seekg(0, std::ios::beg);
        if (!stream) {
            return cme::internal::set_diagnostic(CME_STATUS_IO_ERROR, "failed to rewind input file");
        }

        auto backend = std::make_unique<cme::internal::FileInputBackend>(std::move(stream), size);
        return cme::internal::create_input(std::move(backend), out_input);
    } catch (const std::bad_alloc&) {
        return cme::internal::set_diagnostic(CME_STATUS_OUT_OF_MEMORY, "failed to allocate file input");
    } catch (const std::filesystem::filesystem_error&) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "invalid UTF-8 input file path");
    } catch (...) {
        return cme::internal::set_diagnostic(CME_STATUS_IO_ERROR, "unexpected file input creation failure");
    }
}

extern "C" CME_API cme_status cme_input_open_callbacks(
    const cme_input_callbacks* callbacks,
    cme_input** out_input) {
    cme::internal::clear_diagnostic();
    if (out_input == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "out_input must not be null");
    }
    *out_input = nullptr;
    if (callbacks == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "callbacks must not be null");
    }

    constexpr std::size_t minimum_size =
        offsetof(cme_input_callbacks, read) + sizeof(cme_input_read_callback);
    if (callbacks->struct_size < minimum_size) {
        return cme::internal::set_diagnostic(
            CME_STATUS_INVALID_ARGUMENT, "callback structure is smaller than the required v1 prefix");
    }

    cme_input_callbacks copied{};
    const std::size_t copy_size = std::min(
        static_cast<std::size_t>(callbacks->struct_size), sizeof(cme_input_callbacks));
    std::memcpy(&copied, callbacks, copy_size);
    if (copied.read == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "read callback must not be null");
    }
    if ((copied.seek == nullptr) != (copied.tell == nullptr)) {
        return cme::internal::set_diagnostic(
            CME_STATUS_INVALID_ARGUMENT, "seek and tell callbacks must be supplied together");
    }

    try {
        auto backend = std::make_unique<cme::internal::CallbackInputBackend>(copied);
        cme_input* created = nullptr;
        const cme_status status = cme::internal::create_input(std::move(backend), &created);
        if (status != CME_STATUS_OK) {
            return status;
        }
        /* User-data ownership transfers only after the public handle exists. */
        auto* callback_backend = static_cast<cme::internal::CallbackInputBackend*>(created->backend.get());
        callback_backend->activate_ownership();
        *out_input = created;
        return CME_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return cme::internal::set_diagnostic(CME_STATUS_OUT_OF_MEMORY, "failed to allocate callback input");
    } catch (...) {
        return cme::internal::set_diagnostic(CME_STATUS_INTERNAL_ERROR, "unexpected callback input creation failure");
    }
}

extern "C" CME_API void cme_input_destroy(cme_input* input) {
    cme::internal::clear_diagnostic();
    delete input;
    cme::internal::clear_diagnostic();
}

extern "C" CME_API cme_status cme_input_read(
    cme_input* input,
    std::uint8_t* destination,
    const std::uint64_t capacity,
    std::uint64_t* out_bytes_read) {
    cme::internal::clear_diagnostic();
    if (out_bytes_read == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "out_bytes_read must not be null");
    }
    *out_bytes_read = 0U;
    if (input == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "input must not be null");
    }
    if (capacity > 0U && destination == nullptr) {
        return cme::internal::set_diagnostic(
            CME_STATUS_INVALID_ARGUMENT, "destination must not be null when capacity is non-zero");
    }
    if (cme::internal::input_cancelled(input)) {
        return CME_STATUS_CANCELLED;
    }
    if (capacity == 0U) {
        return CME_STATUS_OK;
    }

    std::uint64_t bytes_read = 0U;
    cme_status status = CME_STATUS_INTERNAL_ERROR;
    try {
        status = input->backend->read(destination, capacity, bytes_read);
    } catch (const std::bad_alloc&) {
        return cme::internal::set_diagnostic(CME_STATUS_OUT_OF_MEMORY, "input backend allocation failed during read");
    } catch (...) {
        return cme::internal::set_diagnostic(CME_STATUS_IO_ERROR, "input backend threw during read");
    }

    if (bytes_read > capacity) {
        return cme::internal::set_diagnostic(
            CME_STATUS_INTERNAL_ERROR, "input backend reported more bytes than the destination capacity");
    }
    if (status == CME_STATUS_OK && bytes_read == 0U) {
        return cme::internal::set_diagnostic(
            CME_STATUS_IO_ERROR, "input backend returned success without making read progress");
    }
    if (status != CME_STATUS_OK && bytes_read != 0U) {
        return cme::internal::set_diagnostic(
            CME_STATUS_INTERNAL_ERROR, "input backend returned bytes together with a non-success status");
    }
    if (status == CME_STATUS_CANCELLED) {
        input->cancelled.store(true, std::memory_order_release);
    }
    if (status == CME_STATUS_OK) {
        *out_bytes_read = bytes_read;
        cme::internal::clear_diagnostic();
        return CME_STATUS_OK;
    }
    return cme::internal::report_backend_error(status, "input read callback or source failed");
}

extern "C" CME_API cme_status cme_input_seek(
    cme_input* input,
    const std::uint64_t absolute_offset) {
    cme::internal::clear_diagnostic();
    if (input == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "input must not be null");
    }
    if (cme::internal::input_cancelled(input)) {
        return CME_STATUS_CANCELLED;
    }
    if (!input->backend->can_seek()) {
        return cme::internal::set_diagnostic(CME_STATUS_UNSUPPORTED, "input source does not support seeking");
    }

    std::uint64_t known_size = 0U;
    const cme_status size_status = input->backend->get_size(known_size);
    if (size_status == CME_STATUS_OK && absolute_offset > known_size) {
        return cme::internal::set_diagnostic(CME_STATUS_OUT_OF_RANGE, "seek offset is beyond the known input size");
    }
    if (size_status == CME_STATUS_CANCELLED) {
        input->cancelled.store(true, std::memory_order_release);
    }
    if (size_status != CME_STATUS_OK && size_status != CME_STATUS_UNSUPPORTED) {
        return cme::internal::report_backend_error(size_status, "failed to query input size before seek");
    }

    cme_status status = CME_STATUS_INTERNAL_ERROR;
    try {
        status = input->backend->seek(absolute_offset);
    } catch (...) {
        return cme::internal::set_diagnostic(CME_STATUS_IO_ERROR, "input backend threw during seek");
    }
    if (status == CME_STATUS_CANCELLED) {
        input->cancelled.store(true, std::memory_order_release);
    }
    return cme::internal::report_backend_error(status, "input seek failed");
}

extern "C" CME_API cme_status cme_input_tell(
    cme_input* input,
    std::uint64_t* out_position) {
    cme::internal::clear_diagnostic();
    if (out_position == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "out_position must not be null");
    }
    *out_position = 0U;
    if (input == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "input must not be null");
    }
    if (cme::internal::input_cancelled(input)) {
        return CME_STATUS_CANCELLED;
    }

    cme_status status = CME_STATUS_INTERNAL_ERROR;
    try {
        status = input->backend->tell(*out_position);
    } catch (...) {
        return cme::internal::set_diagnostic(CME_STATUS_IO_ERROR, "input backend threw during tell");
    }
    if (status != CME_STATUS_OK) {
        *out_position = 0U;
        if (status == CME_STATUS_CANCELLED) {
            input->cancelled.store(true, std::memory_order_release);
        }
        return cme::internal::report_backend_error(status, "input position is unavailable");
    }
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_input_get_size(
    cme_input* input,
    std::uint64_t* out_size) {
    cme::internal::clear_diagnostic();
    if (out_size == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "out_size must not be null");
    }
    *out_size = 0U;
    if (input == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "input must not be null");
    }
    if (cme::internal::input_cancelled(input)) {
        return CME_STATUS_CANCELLED;
    }

    cme_status status = CME_STATUS_INTERNAL_ERROR;
    try {
        status = input->backend->get_size(*out_size);
    } catch (...) {
        return cme::internal::set_diagnostic(CME_STATUS_IO_ERROR, "input backend threw while querying size");
    }
    if (status != CME_STATUS_OK) {
        *out_size = 0U;
        if (status == CME_STATUS_CANCELLED) {
            input->cancelled.store(true, std::memory_order_release);
        }
        return cme::internal::report_backend_error(status, "input size is unavailable");
    }
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}

extern "C" CME_API cme_status cme_input_cancel(cme_input* input) {
    cme::internal::clear_diagnostic();
    if (input == nullptr) {
        return cme::internal::set_diagnostic(CME_STATUS_INVALID_ARGUMENT, "input must not be null");
    }
    const bool was_cancelled = input->cancelled.exchange(true, std::memory_order_acq_rel);
    if (!was_cancelled) {
        input->backend->cancel();
    }
    cme::internal::clear_diagnostic();
    return CME_STATUS_OK;
}
