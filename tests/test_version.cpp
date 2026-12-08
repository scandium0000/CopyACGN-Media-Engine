
#include "cme/cme.h"

#include <cstring>

int main() {
    const cme_version version = cme_get_version();
    if (version.major != 0U || version.minor != 10U || version.patch != 0U) {
        return 1;
    }
    if (std::strcmp(cme_get_version_string(), "0.10.0") != 0) {
        return 2;
    }
    if (cme_get_abi_version() != 2U) {
        return 3;
    }
    if (std::strcmp(cme_status_string(CME_STATUS_IO_ERROR), "I/O error") != 0 ||
        std::strcmp(cme_status_string(CME_STATUS_CANCELLED), "cancelled") != 0 ||
        std::strcmp(cme_status_string(CME_STATUS_WOULD_BLOCK), "would block") != 0) {
        return 4;
    }
    return 0;
}
