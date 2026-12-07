#ifndef CME_INTERNAL_BIT_READER_HPP
#define CME_INTERNAL_BIT_READER_HPP

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace cme::internal {

/* Reads bits most-significant-bit first. Failed reads do not advance state. */
class BitReader final {
public:
    explicit BitReader(const std::span<const std::uint8_t> bytes) noexcept
        : bytes_(bytes) {}

    [[nodiscard]] std::size_t byte_position() const noexcept { return byte_position_; }
    [[nodiscard]] std::uint8_t bit_offset() const noexcept { return bit_offset_; }
    [[nodiscard]] bool at_end() const noexcept {
        return byte_position_ == bytes_.size();
    }

    bool read_bits(const std::uint32_t count, std::uint32_t& value) noexcept {
        if (count > 32U || !has_bits(count)) {
            return false;
        }

        std::uint32_t result = 0U;
        std::size_t byte_position = byte_position_;
        std::uint8_t bit_offset = bit_offset_;
        for (std::uint32_t index = 0U; index < count; ++index) {
            const std::uint8_t shift = static_cast<std::uint8_t>(7U - bit_offset);
            const std::uint32_t bit =
                static_cast<std::uint32_t>((bytes_[byte_position] >> shift) & 1U);
            result = static_cast<std::uint32_t>((result << 1U) | bit);
            ++bit_offset;
            if (bit_offset == 8U) {
                bit_offset = 0U;
                ++byte_position;
            }
        }
        byte_position_ = byte_position;
        bit_offset_ = bit_offset;
        value = result;
        return true;
    }

    bool read_signed_bits(const std::uint32_t count, std::int32_t& value) noexcept {
        if (count == 0U || count > 32U) {
            return false;
        }
        std::uint32_t raw = 0U;
        if (!read_bits(count, raw)) {
            return false;
        }
        if (count == 32U) {
            value = std::bit_cast<std::int32_t>(raw);
            return true;
        }

        const std::uint32_t sign_bit = 1U << (count - 1U);
        if ((raw & sign_bit) != 0U) {
            const std::int64_t signed_value =
                static_cast<std::int64_t>(raw) - (static_cast<std::int64_t>(1) << count);
            value = static_cast<std::int32_t>(signed_value);
        } else {
            value = std::bit_cast<std::int32_t>(raw);
        }
        return true;
    }

    bool skip_bits(const std::uint32_t count) noexcept {
        if (!has_bits(count)) {
            return false;
        }
        const std::uint64_t total_bits =
            static_cast<std::uint64_t>(bit_offset_) + static_cast<std::uint64_t>(count);
        const std::uint64_t byte_advance = total_bits / 8U;
        bit_offset_ = static_cast<std::uint8_t>(total_bits % 8U);
        byte_position_ += static_cast<std::size_t>(byte_advance);
        return true;
    }

private:
    [[nodiscard]] bool has_bits(const std::uint32_t count) const noexcept {
        const std::uint64_t total_bits =
            static_cast<std::uint64_t>(bit_offset_) + static_cast<std::uint64_t>(count);
        const std::uint64_t bytes_needed = (total_bits + 7U) / 8U;
        const std::uint64_t bytes_available =
            static_cast<std::uint64_t>(bytes_.size() - byte_position_);
        return bytes_needed <= bytes_available;
    }

    std::span<const std::uint8_t> bytes_;
    std::size_t byte_position_{0U};
    std::uint8_t bit_offset_{0U};
};

} // namespace cme::internal

#endif // CME_INTERNAL_BIT_READER_HPP
