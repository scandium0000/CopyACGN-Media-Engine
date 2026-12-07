#include "cme/cme.h"

extern "C" CME_API cme_version cme_get_version(void) {
    return {CME_VERSION_MAJOR, CME_VERSION_MINOR, CME_VERSION_PATCH};
}

extern "C" CME_API const char* cme_get_version_string(void) {
    return "0.1.0";
}

extern "C" CME_API uint32_t cme_get_abi_version(void) {
    return CME_ABI_VERSION;
}
