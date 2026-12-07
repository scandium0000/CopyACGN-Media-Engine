#ifndef CME_INTERNAL_BYTE_READER_HPP
#define CME_INTERNAL_BYTE_READER_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace cme::internal {

class ByteReader final {
public:
    explicit ByteReader(const std::span<const std::uint8_t> bytes) noexcept
        : bytes_(bytes) {}

    [[nodiscard]] std::size_t position() const noexcept { return position_; }
    [[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }
    [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - position_; }
    [[nodiscard]] bool at_end() const noexcept { return position_ == bytes_.size(); }

    bool seek(const std::size_t position) noexcept {
        if (position > bytes_.size()) {
            return false;
        }
        position_ = position;
        return true;
    }

    bool skip(const std::size_t count) noexcept {
        if (count > remaining()) {
            return false;
        }
        position_ += count;
        return true;
    }

    bool peek_u8(std::uint8_t& value) const noexcept {
        if (remaining() < 1U) {
            return false;
        }
        value = bytes_[position_];
        return true;
    }

    bool read_u8(std::uint8_t& value) noexcept {
        if (!peek_u8(value)) {
            return false;
        }
        ++position_;
        return true;
    }

    bool read_be16(std::uint16_t& value) noexcept {
        if (remaining() < 2U) {
            return false;
        }
        const auto* p = bytes_.data() + position_;
        value = static_cast<std::uint16_t>(
            (static_cast<std::uint16_t>(p[0]) << 8U) |
            static_cast<std::uint16_t>(p[1]));
        position_ += 2U;
        return true;
    }

    bool read_be32(std::uint32_t& value) noexcept {
        if (remaining() < 4U) {
            return false;
        }
        const auto* p = bytes_.data() + position_;
        value = (static_cast<std::uint32_t>(p[0]) << 24U) |
                (static_cast<std::uint32_t>(p[1]) << 16U) |
                (static_cast<std::uint32_t>(p[2]) << 8U) |
                static_cast<std::uint32_t>(p[3]);
        position_ += 4U;
        return true;
    }

    bool read_be64(std::uint64_t& value) noexcept {
        if (remaining() < 8U) {
            return false;
        }
        const auto* p = bytes_.data() + position_;
        value = 0U;
        for (std::size_t index = 0U; index < 8U; ++index) {
            value = (value << 8U) | static_cast<std::uint64_t>(p[index]);
        }
        position_ += 8U;
        return true;
    }

    bool read_bytes(std::span<std::uint8_t> destination) noexcept {
        if (destination.size() > remaining()) {
            return false;
        }
        if (!destination.empty()) {
            std::memmove(destination.data(), bytes_.data() + position_, destination.size());
        }
        position_ += destination.size();
        return true;
    }

private:
    std::span<const std::uint8_t> bytes_;
    std::size_t position_{0U};
};

} // namespace cme::internal

#endif // CME_INTERNAL_BYTE_READER_HPP
