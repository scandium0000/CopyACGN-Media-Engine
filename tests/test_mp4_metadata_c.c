#include "cme/mp4_metadata.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct writer {
    uint8_t bytes[256];
    size_t position;
} writer;

static void put32(writer* w, uint32_t value) {
    w->bytes[w->position++] = (uint8_t)(value >> 24U);
    w->bytes[w->position++] = (uint8_t)(value >> 16U);
    w->bytes[w->position++] = (uint8_t)(value >> 8U);
    w->bytes[w->position++] = (uint8_t)value;
}
static size_t begin_box(writer* w, uint32_t type) {
    const size_t start = w->position;
    put32(w, 0U); put32(w, type);
    return start;
}
static void end_box(writer* w, size_t start) {
    const uint32_t size = (uint32_t)(w->position - start);
    w->bytes[start] = (uint8_t)(size >> 24U);
    w->bytes[start + 1U] = (uint8_t)(size >> 16U);
    w->bytes[start + 2U] = (uint8_t)(size >> 8U);
    w->bytes[start + 3U] = (uint8_t)size;
}
static void zeros(writer* w, size_t count) {
    memset(w->bytes + w->position, 0, count);
    w->position += count;
}

int main(void) {
    writer w = {{0}, 0U};
    size_t moov_start = begin_box(&w, CME_MP4_FOURCC('m','o','o','v'));
    const size_t mvhd_start = begin_box(&w, CME_MP4_FOURCC('m','v','h','d'));
    put32(&w, 0U); /* version 0 and flags */
    put32(&w, 1U); put32(&w, 2U);
    put32(&w, 1000U); put32(&w, 5000U);
    zeros(&w, 80U);
    end_box(&w, mvhd_start);
    end_box(&w, moov_start);

    cme_input* input = 0;
    if (cme_input_open_memory(w.bytes, w.position, &input) != CME_STATUS_OK) return 1;
    cme_mp4_box moov = {0};
    moov.type = CME_MP4_FOURCC('m','o','o','v');
    moov.header_size = 8U;
    moov.size = w.position;
    moov.payload_offset = 8U;
    moov.payload_size = w.position - 8U;
    cme_mp4_movie* movie = 0;
    if (cme_mp4_movie_open(input, &moov, 0, &movie) != CME_STATUS_OK || movie == 0) {
        cme_input_destroy(input); return 2;
    }
    cme_mp4_movie_info info;
    memset(&info, 0xFF, sizeof(info));
    if (cme_mp4_movie_get_info(movie, &info) != CME_STATUS_OK ||
        info.timescale != 1000U || info.duration != 5000U || info.track_count != 0U || info.version != 0U) {
        cme_mp4_movie_destroy(movie); cme_input_destroy(input); return 3;
    }
    cme_mp4_track_info track;
    memset(&track, 0xFF, sizeof(track));
    if (cme_mp4_movie_get_track(movie, 0U, &track) != CME_STATUS_OUT_OF_RANGE || track.track_id != 0U) {
        cme_mp4_movie_destroy(movie); cme_input_destroy(input); return 4;
    }
    cme_mp4_movie_destroy(movie);
    cme_input_destroy(input);
    cme_mp4_movie_destroy(0);
    if (cme_mp4_movie_open(0, &moov, 0, &movie) != CME_STATUS_INVALID_ARGUMENT || movie != 0) return 5;
    return 0;
}
