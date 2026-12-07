#include "internal/bit_reader.hpp"
#include "internal/byte_reader.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, const std::size_t size) {
    const std::span<const std::uint8_t> bytes(data, size);
    cme::internal::ByteReader byte_reader(bytes);
    std::uint8_t byte = 0U;
    std::uint16_t half = 0U;
    std::uint32_t word = 0U;
    std::uint64_t double_word = 0U;
    while (!byte_reader.at_end()) {
        if (!byte_reader.read_u8(byte)) break;
        if ((byte & 1U) != 0U) (void)byte_reader.read_be16(half);
        if ((byte & 2U) != 0U) (void)byte_reader.read_be32(word);
        if ((byte & 4U) != 0U) (void)byte_reader.read_be64(double_word);
        if ((byte & 8U) != 0U) (void)byte_reader.skip(static_cast<std::size_t>(byte));
    }

    cme::internal::BitReader bit_reader(bytes);
    std::uint32_t bits = 0U;
    std::size_t steps = 0U;
    while (!bit_reader.at_end() && steps < 100000U) {
        const std::uint32_t width = static_cast<std::uint32_t>((steps % 32U) + 1U);
        if (!bit_reader.read_bits(width, bits)) break;
        ++steps;
    }
    return 0;
}
