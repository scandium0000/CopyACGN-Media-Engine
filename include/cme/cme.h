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
#define CME_VERSION_MINOR 10u
#define CME_VERSION_PATCH 0u
#define CME_ABI_VERSION 2u
#define CME_ERROR_MESSAGE_CAPACITY 192u

typedef struct cme_version {
    uint32_t major;
    uint32_t minor;
    uint32_t patch;
} cme_version;

typedef enum cme_status {
    CME_STATUS_OK = 0,
    CME_STATUS_INVALID_ARGUMENT = 1,
    CME_STATUS_INVALID_STATE = 2,
    CME_STATUS_OUT_OF_RANGE = 3,
    CME_STATUS_OVERFLOW = 4,
    CME_STATUS_OUT_OF_MEMORY = 5,
    CME_STATUS_BUFFER_LIMIT_EXCEEDED = 6,
    CME_STATUS_END_OF_STREAM = 7,
    CME_STATUS_BITSTREAM_ERROR = 8,
    CME_STATUS_UNSUPPORTED = 9,
    CME_STATUS_INTERNAL_ERROR = 10,
    /* New values are appended to preserve the numeric values above. */
    CME_STATUS_IO_ERROR = 11,
    CME_STATUS_CANCELLED = 12,
    CME_STATUS_WOULD_BLOCK = 13
} cme_status;

typedef struct cme_error {
    cme_status code;
    char message[CME_ERROR_MESSAGE_CAPACITY];
} cme_error;

typedef struct cme_rational {
    int64_t numerator;
    int64_t denominator;
} cme_rational;

typedef struct cme_timestamp {
    int64_t value;
    uint32_t flags;
} cme_timestamp;

#define CME_TIMESTAMP_FLAG_VALID 1u

typedef struct cme_buffer cme_buffer;
typedef struct cme_input cme_input;

/* The payload/data pointer in these descriptors is borrowed, not owned.
 * The referenced cme_buffer must outlive every descriptor that refers to it.
 */
typedef struct cme_packet {
    cme_buffer* payload;
    cme_timestamp pts;
    cme_timestamp dts;
    cme_timestamp duration;
    cme_rational time_base;
    uint32_t stream_index;
    uint32_t flags;
} cme_packet;

typedef struct cme_frame {
    cme_buffer* data;
    cme_timestamp pts;
    cme_timestamp duration;
    cme_rational time_base;
    uint32_t stream_index;
    uint32_t flags;
} cme_frame;

#define CME_PACKET_FLAG_KEY_FRAME 1u
#define CME_PACKET_FLAG_CORRUPT 2u
#define CME_PACKET_FLAG_DISCARD 4u

#define CME_FRAME_FLAG_KEY_FRAME 1u
#define CME_FRAME_FLAG_CORRUPT 2u
#define CME_FRAME_FLAG_INTERLACED 4u

/* Version and ABI. */
CME_API cme_version cme_get_version(void);
CME_API const char* cme_get_version_string(void);
CME_API uint32_t cme_get_abi_version(void);

/* Error diagnostics are thread-local. A successful API call clears the
 * calling thread's previous diagnostic (cme_status_string and
 * cme_get_last_error are non-clearing queries). The message is copied into
 * caller-owned storage and is null-terminated when out_error is valid.
 */
CME_API const char* cme_status_string(cme_status status);
CME_API void cme_get_last_error(cme_error* out_error);

/* Rational numbers are normalized; denominator is always positive.
 * A zero numerator is represented as 0/1. A zero denominator is invalid.
 */
CME_API cme_status cme_rational_make(
    int64_t numerator,
    int64_t denominator,
    cme_rational* out_value);

/* Timestamp helpers. Unknown timestamps have the VALID flag cleared. */
CME_API cme_timestamp cme_timestamp_unknown(void);
CME_API cme_timestamp cme_timestamp_from_value(int64_t value);
CME_API int32_t cme_timestamp_is_valid(cme_timestamp timestamp);

/* Bounded byte buffer. max_capacity must be greater than zero.
 * reserve/resize/append never grow beyond max_capacity. resize/append use a
 * capped geometric growth policy; explicit reserve requests at least the
 * requested capacity. Resizing to a larger logical size zero-initializes the
 * newly exposed bytes. The pointer returned by data/const_data is valid only
 * until a modifying operation or destroy; callers must not access beyond
 * cme_buffer_size(), even if capacity is larger.
 */
CME_API cme_status cme_buffer_create(uint64_t max_capacity, cme_buffer** out_buffer);
CME_API void cme_buffer_destroy(cme_buffer* buffer);
CME_API cme_status cme_buffer_reserve(cme_buffer* buffer, uint64_t capacity);
CME_API cme_status cme_buffer_resize(cme_buffer* buffer, uint64_t size);
CME_API cme_status cme_buffer_append(cme_buffer* buffer, const uint8_t* data, uint64_t size);
CME_API cme_status cme_buffer_clear(cme_buffer* buffer);
CME_API uint64_t cme_buffer_size(const cme_buffer* buffer);
CME_API uint64_t cme_buffer_capacity(const cme_buffer* buffer);
CME_API uint64_t cme_buffer_max_capacity(const cme_buffer* buffer);
CME_API uint8_t* cme_buffer_data(cme_buffer* buffer);
CME_API const uint8_t* cme_buffer_const_data(const cme_buffer* buffer);

/* Input callback contract:
 * - read is required; all other callbacks are optional.
 * - seek and tell must either both be supplied or both be null.
 * - size may be omitted when the source length is unknown.
 * - read returns OK with 1..capacity bytes, END_OF_STREAM with zero bytes,
 *   or WOULD_BLOCK/CANCELLED/an error with zero bytes. OK with zero bytes is
 *   treated as an I/O contract violation to prevent infinite no-progress loops.
 * - Short reads are valid. Callers must continue reading until they receive
 *   END_OF_STREAM, WOULD_BLOCK, or another status.
 * - On any non-OK result, callbacks must not consume source bytes. A failed
 *   seek must leave the source position unchanged.
 * - close is called exactly once when the input is destroyed, but only after
 *   cme_input_open_callbacks succeeds. CME copies this callback structure;
 *   user_data remains owned by the caller until successful creation, then its
 *   lifetime must extend through the close callback.
 * - cancel may run concurrently with read to interrupt a blocking callback.
 *   The callback implementation must make that interaction thread-safe.
 *   Callbacks must not re-enter operations on the same cme_input handle.
 *   No other operation on one cme_input may run concurrently.
 */
typedef cme_status (*cme_input_read_callback)(
    void* user_data,
    uint8_t* destination,
    uint64_t capacity,
    uint64_t* out_bytes_read);
typedef cme_status (*cme_input_seek_callback)(void* user_data, uint64_t absolute_offset);
typedef cme_status (*cme_input_tell_callback)(void* user_data, uint64_t* out_position);
typedef cme_status (*cme_input_size_callback)(void* user_data, uint64_t* out_size);
typedef void (*cme_input_cancel_callback)(void* user_data);
typedef void (*cme_input_close_callback)(void* user_data);

typedef struct cme_input_callbacks {
    uint32_t struct_size;
    void* user_data;
    cme_input_read_callback read;
    cme_input_seek_callback seek;
    cme_input_tell_callback tell;
    cme_input_size_callback size;
    cme_input_cancel_callback cancel;
    cme_input_close_callback close;
} cme_input_callbacks;

/* Input streams use absolute byte offsets. Seeking to the exact end is valid;
 * seeking beyond a known size is OUT_OF_RANGE. Unknown-size callback inputs
 * delegate bounds decisions to their seek callback.
 *
 * cme_input_open_memory copies the supplied bytes into CME-owned storage. A
 * null data pointer is valid only when size is zero. This avoids lifetime and
 * mutation hazards at the cost of one copy.
 *
 * cme_input_open_file accepts a null-terminated UTF-8 path and opens it in
 * binary read-only mode. File size is a snapshot taken at open time.
 *
 * cme_input_read returns OK for any positive number of bytes, including a
 * short read. END_OF_STREAM means no bytes remain. A zero-capacity read on a
 * non-cancelled input is a successful no-op. Once cancelled, read/seek/tell/
 * get_size return CANCELLED (including zero-capacity reads). WOULD_BLOCK and
 * CANCELLED are control-flow statuses and do not populate the diagnostic.
 *
 * get_size/tell/seek return UNSUPPORTED when the source does not expose the
 * requested capability. Handles are not generally thread-safe: synchronize
 * read/seek/tell/get_size/destroy externally. cme_input_cancel is the only
 * operation permitted concurrently with a blocking read. Destroy must never
 * race another operation.
 */
CME_API cme_status cme_input_open_memory(
    const uint8_t* data,
    uint64_t size,
    cme_input** out_input);
CME_API cme_status cme_input_open_file(const char* utf8_path, cme_input** out_input);
CME_API cme_status cme_input_open_callbacks(
    const cme_input_callbacks* callbacks,
    cme_input** out_input);
CME_API void cme_input_destroy(cme_input* input);
CME_API cme_status cme_input_read(
    cme_input* input,
    uint8_t* destination,
    uint64_t capacity,
    uint64_t* out_bytes_read);
CME_API cme_status cme_input_seek(cme_input* input, uint64_t absolute_offset);
CME_API cme_status cme_input_tell(cme_input* input, uint64_t* out_position);
CME_API cme_status cme_input_get_size(cme_input* input, uint64_t* out_size);
CME_API cme_status cme_input_cancel(cme_input* input);

/* Packet/frame descriptors do not take ownership of their buffer handle.
 * A valid time base must have positive numerator and denominator.
 */
CME_API void cme_packet_init(cme_packet* packet);
CME_API cme_status cme_packet_set_timing(
    cme_packet* packet,
    cme_rational time_base,
    cme_timestamp pts,
    cme_timestamp dts,
    cme_timestamp duration);
CME_API cme_status cme_packet_validate(const cme_packet* packet);

CME_API void cme_frame_init(cme_frame* frame);
CME_API cme_status cme_frame_set_timing(
    cme_frame* frame,
    cme_rational time_base,
    cme_timestamp pts,
    cme_timestamp duration);
CME_API cme_status cme_frame_validate(const cme_frame* frame);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* CME_CME_H */
