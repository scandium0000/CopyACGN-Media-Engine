#ifndef CME_CME_H
#define CME_CME_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#    if defined(CME_BUILDING_LIBRARY)
#        define CME_API __declspec(dllexport)
#    else
#        define CME_API __declspec(dllimport)
#    endif
#elif defined(__GNUC__) || defined(__clang__)
#    define CME_API __attribute__((visibility("default")))
#else
#    define CME_API
#endif

#define CME_VERSION_MAJOR 0u
#define CME_VERSION_MINOR 1u
#define CME_VERSION_PATCH 0u
#define CME_ABI_VERSION 1u

typedef struct cme_version {
    uint32_t major;
    uint32_t minor;
    uint32_t patch;
} cme_version;

/* Returns the semantic version of the CME shared library. */
CME_API cme_version cme_get_version(void);

/* Returns a static, null-terminated version string owned by CME. */
CME_API const char* cme_get_version_string(void);

/* Returns the public C ABI version. */
CME_API uint32_t cme_get_abi_version(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* CME_CME_H */
