#include "internal/bit_reader.hpp"
#include "internal/byte_reader.hpp"

#include <array>
#include <cstdint>
#include <span>

int main() {
    const std::array<std::uint8_t, 9> bytes{
        0x12U, 0x34U, 0x56U, 0x78U, 0x9AU, 0xBCU, 0xDEU, 0xF0U, 0xA5U};
    cme::internal::ByteReader reader{std::span<const std::uint8_t>(bytes)};

    std::uint16_t value16 = 0U;
    if (!reader.read_be16(value16) || value16 != 0x1234U || reader.position() != 2U) {
        return 1;
    }
    std::uint32_t value32 = 0U;
    if (!reader.read_be32(value32) || value32 != 0x56789ABCU) {
        return 2;
    }
    std::uint64_t value64 = 0U;
    const std::size_t before_failed_read = reader.position();
    if (reader.read_be64(value64) || reader.position() != before_failed_read) {
        return 3;
    }
    std::uint8_t value8 = 0U;
    if (!reader.seek(8U) || !reader.read_u8(value8) || value8 != 0xA5U || !reader.at_end()) {
        return 4;
    }
    if (reader.seek(10U) || reader.skip(1U)) {
        return 5;
    }
    if (!reader.seek(0U)) {
        return 6;
    }
    std::array<std::uint8_t, 3> copied{};
    if (!reader.read_bytes(std::span<std::uint8_t>(copied)) ||
        copied[0] != 0x12U || copied[1] != 0x34U || copied[2] != 0x56U) {
        return 7;
    }
    const std::size_t after_copy = reader.position();
    std::array<std::uint8_t, 7> too_large{};
    if (reader.read_bytes(std::span<std::uint8_t>(too_large)) || reader.position() != after_copy) {
        return 8;
    }

    const std::array<std::uint8_t, 2> bit_bytes{0b10110110U, 0b01100001U};
    cme::internal::BitReader bit_reader{std::span<const std::uint8_t>(bit_bytes)};
    std::uint32_t bits = 0U;
    if (!bit_reader.read_bits(3U, bits) || bits != 0b101U) {
        return 9;
    }
    std::int32_t signed_bits = 0;
    if (!bit_reader.read_signed_bits(4U, signed_bits) || signed_bits != -5) {
        return 10;
    }
    const std::size_t old_byte_position = bit_reader.byte_position();
    const std::uint8_t old_bit_offset = bit_reader.bit_offset();
    if (bit_reader.read_bits(32U, bits) || bit_reader.byte_position() != old_byte_position ||
        bit_reader.bit_offset() != old_bit_offset) {
        return 11;
    }
    if (!bit_reader.skip_bits(9U) || !bit_reader.at_end()) {
        return 12;
    }

    const std::array<std::uint8_t, 4> full_signed_bytes{0xFFU, 0xFFU, 0xFFU, 0xFEU};
    cme::internal::BitReader full_signed_reader{std::span<const std::uint8_t>(full_signed_bytes)};
    if (!full_signed_reader.read_signed_bits(32U, signed_bits) || signed_bits != -2) {
        return 13;
    }
    return 0;
}
