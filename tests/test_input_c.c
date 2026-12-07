#include "cme/cme.h"

#include <string.h>

typedef struct c_input_test_state {
    const uint8_t* data;
    uint64_t size;
    uint64_t position;
    int close_count;
} c_input_test_state;

static cme_status c_read(
    void* user_data,
    uint8_t* destination,
    uint64_t capacity,
    uint64_t* out_bytes_read) {
    c_input_test_state* state = (c_input_test_state*)user_data;
    uint64_t remaining = state->size - state->position;
    uint64_t count = capacity < remaining ? capacity : remaining;
    *out_bytes_read = count;
    if (count == 0) return CME_STATUS_END_OF_STREAM;
    memcpy(destination, state->data + state->position, (size_t)count);
    state->position += count;
    return CME_STATUS_OK;
}

static cme_status c_seek(void* user_data, uint64_t offset) {
    c_input_test_state* state = (c_input_test_state*)user_data;
    if (offset > state->size) return CME_STATUS_OUT_OF_RANGE;
    state->position = offset;
    return CME_STATUS_OK;
}

static cme_status c_tell(void* user_data, uint64_t* out_position) {
    c_input_test_state* state = (c_input_test_state*)user_data;
    *out_position = state->position;
    return CME_STATUS_OK;
}

static cme_status c_size(void* user_data, uint64_t* out_size) {
    c_input_test_state* state = (c_input_test_state*)user_data;
    *out_size = state->size;
    return CME_STATUS_OK;
}

static void c_close(void* user_data) {
    c_input_test_state* state = (c_input_test_state*)user_data;
    ++state->close_count;
}

int main(void) {
    const uint8_t bytes[] = {0x41, 0x42, 0x43, 0x44};
    c_input_test_state state = {bytes, sizeof(bytes), 0, 0};
    cme_input_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = (uint32_t)sizeof(callbacks);
    callbacks.user_data = &state;
    callbacks.read = c_read;
    callbacks.seek = c_seek;
    callbacks.tell = c_tell;
    callbacks.size = c_size;
    callbacks.close = c_close;

    cme_input* input = 0;
    if (cme_input_open_callbacks(&callbacks, &input) != CME_STATUS_OK || input == 0) return 1;

    uint64_t size = 0;
    uint64_t position = 0;
    uint64_t count = 0;
    uint8_t output[4] = {0, 0, 0, 0};
    if (cme_input_get_size(input, &size) != CME_STATUS_OK || size != sizeof(bytes)) return 2;
    if (cme_input_read(input, output, sizeof(output), &count) != CME_STATUS_OK || count != sizeof(bytes)) return 3;
    if (memcmp(bytes, output, sizeof(bytes)) != 0) return 4;
    if (cme_input_tell(input, &position) != CME_STATUS_OK || position != sizeof(bytes)) return 5;
    if (cme_input_seek(input, 1) != CME_STATUS_OK) return 6;
    if (cme_input_tell(input, &position) != CME_STATUS_OK || position != 1) return 7;

    cme_input_destroy(input);
    if (state.close_count != 1) return 8;

    if (cme_input_open_memory(bytes, sizeof(bytes), &input) != CME_STATUS_OK || input == 0) return 9;
    cme_input_destroy(input);
    return 0;
}
