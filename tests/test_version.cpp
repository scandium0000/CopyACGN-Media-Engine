#include "cme/cme.h"

#include <cstring>

int main() {
    const cme_version version = cme_get_version();

    if (version.major != CME_VERSION_MAJOR ||
        version.minor != CME_VERSION_MINOR ||
        version.patch != CME_VERSION_PATCH) {
        return 1;
    }

    if (std::strcmp(cme_get_version_string(), "0.1.0") != 0) {
        return 2;
    }

    if (cme_get_abi_version() != CME_ABI_VERSION) {
        return 3;
    }

    return 0;
}
