#ifndef CME_INTERNAL_CHECKED_MATH_HPP
#define CME_INTERNAL_CHECKED_MATH_HPP

#include <cstddef>
#include <cstdint>
#include <limits>

namespace cme::internal {

inline bool checked_add_u64(
    const std::uint64_t left,
    const std::uint64_t right,
    std::uint64_t& result) noexcept {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) {
        return false;
    }
    result = left + right;
    return true;
}

inline bool checked_mul_u64(
    const std::uint64_t left,
    const std::uint64_t right,
    std::uint64_t& result) noexcept {
    if (left != 0U && right > std::numeric_limits<std::uint64_t>::max() / left) {
        return false;
    }
    result = left * right;
    return true;
}

inline bool fits_size_t(const std::uint64_t value) noexcept {
    return value <= static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max());
}

} // namespace cme::internal

#endif // CME_INTERNAL_CHECKED_MATH_HPP
