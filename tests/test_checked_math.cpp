#include "internal/checked_math.hpp"

#include <cstdint>
#include <limits>

int main() {
    std::uint64_t result = 0U;
    if (!cme::internal::checked_add_u64(12U, 30U, result) || result != 42U) {
        return 1;
    }
    if (cme::internal::checked_add_u64(
            std::numeric_limits<std::uint64_t>::max(), 1U, result)) {
        return 2;
    }
    if (!cme::internal::checked_mul_u64(6U, 7U, result) || result != 42U) {
        return 3;
    }
    if (cme::internal::checked_mul_u64(
            std::numeric_limits<std::uint64_t>::max(), 2U, result)) {
        return 4;
    }
    if (!cme::internal::fits_size_t(1U)) {
        return 5;
    }
    return 0;
}
