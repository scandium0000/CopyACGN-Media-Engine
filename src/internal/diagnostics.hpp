#ifndef CME_INTERNAL_DIAGNOSTICS_HPP
#define CME_INTERNAL_DIAGNOSTICS_HPP

#include "cme/cme.h"

namespace cme::internal {

void clear_diagnostic() noexcept;
cme_status set_diagnostic(cme_status status, const char* message) noexcept;

} // namespace cme::internal

#endif // CME_INTERNAL_DIAGNOSTICS_HPP
