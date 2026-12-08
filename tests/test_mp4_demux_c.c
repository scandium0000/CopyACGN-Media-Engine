#include "cme/mp4_demux.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct writer { uint8_t bytes[2048]; size_t position; } writer;
static void put16(writer* w, uint16_t v) {
    w->bytes[w->position++] = (uint8_t)(v >> 8U); w->bytes[w->position++] = (uint8_t)v;
}
static void put32(writer* w, uint32_t v) {
    w->bytes[w->position++] = (uint8_t)(v >> 24U); w->bytes[w->position++] = (uint8_t)(v >> 16U);
    w->bytes[w->position++] = (uint8_t)(v >> 8U); w->bytes[w->position++] = (uint8_t)v;
}
static void zeros(writer* w, size_t count) { memset(w->bytes + w->position, 0, count); w->position += count; }
static size_t begin_box(writer* w, uint32_t type) {
    const size_t start = w->position; put32(w, 0U); put32(w, type); return start;
}
static void end_box(writer* w, size_t start) {
    const uint32_t size = (uint32_t)(w->position - start);
    w->bytes[start] = (uint8_t)(size >> 24U); w->bytes[start+1U] = (uint8_t)(size >> 16U);
    w->bytes[start+2U] = (uint8_t)(size >> 8U); w->bytes[start+3U] = (uint8_t)size;
}
static void fullbox(writer* w) { put32(w, 0U); }
static void write_mvhd(writer* w) {
    const size_t start = begin_box(w,CME_MP4_FOURCC('m','v','h','d'));
    fullbox(w); put32(w,1U); put32(w,2U); put32(w,1000U); put32(w,1000U); zeros(w,80U); end_box(w,start);
}
static void write_tkhd(writer* w) {
    const size_t start = begin_box(w,CME_MP4_FOURCC('t','k','h','d'));
    fullbox(w); put32(w,1U); put32(w,2U); put32(w,1U); put32(w,0U); put32(w,1000U); zeros(w,60U); end_box(w,start);
}
static void write_mdhd(writer* w) {
    const size_t start = begin_box(w,CME_MP4_FOURCC('m','d','h','d'));
    fullbox(w); put32(w,1U); put32(w,2U); put32(w,1000U); put32(w,1000U); put16(w,0x15C7U); put16(w,0U); end_box(w,start);
}
static void write_hdlr(writer* w) {
    const size_t start = begin_box(w,CME_MP4_FOURCC('h','d','l','r'));
    fullbox(w); put32(w,0U); put32(w,CME_MP4_FOURCC('v','i','d','e')); zeros(w,13U); end_box(w,start);
}
static void write_dinf(writer* w) {
    const size_t dinf = begin_box(w,CME_MP4_FOURCC('d','i','n','f'));
    const size_t dref = begin_box(w,CME_MP4_FOURCC('d','r','e','f'));
    fullbox(w); put32(w,1U);
    const size_t url = begin_box(w,CME_MP4_FOURCC('u','r','l',' '));
    put32(w,1U); /* version 0, self-contained flag */
    end_box(w,url); end_box(w,dref); end_box(w,dinf);
}
static void write_stbl(writer* w) {
    const size_t stbl = begin_box(w,CME_MP4_FOURCC('s','t','b','l'));
    size_t start = begin_box(w,CME_MP4_FOURCC('s','t','s','d'));
    fullbox(w); put32(w,1U); put32(w,78U); put32(w,CME_MP4_FOURCC('a','v','c','1'));
    zeros(w,6U); put16(w,1U); zeros(w,62U); end_box(w,start);
    start = begin_box(w,CME_MP4_FOURCC('s','t','t','s'));
    fullbox(w); put32(w,1U); put32(w,1U); put32(w,40U); end_box(w,start);
    start = begin_box(w,CME_MP4_FOURCC('s','t','s','c'));
    fullbox(w); put32(w,1U); put32(w,1U); put32(w,1U); put32(w,1U); end_box(w,start);
    start = begin_box(w,CME_MP4_FOURCC('s','t','s','z'));
    fullbox(w); put32(w,0U); put32(w,1U); put32(w,2U); end_box(w,start);
    start = begin_box(w,CME_MP4_FOURCC('s','t','c','o'));
    fullbox(w); put32(w,1U); put32(w,8U); end_box(w,start);
    end_box(w,stbl);
}

int main(void) {
    writer w = {{0},0U};
    size_t start = begin_box(&w,CME_MP4_FOURCC('m','d','a','t'));
    w.bytes[w.position++] = 0x42U; w.bytes[w.position++] = 0x43U; end_box(&w,start);
    const size_t moov_offset = w.position;
    const size_t moov = begin_box(&w,CME_MP4_FOURCC('m','o','o','v'));
    write_mvhd(&w);
    const size_t trak = begin_box(&w,CME_MP4_FOURCC('t','r','a','k'));
    write_tkhd(&w);
    const size_t mdia = begin_box(&w,CME_MP4_FOURCC('m','d','i','a'));
    write_mdhd(&w); write_hdlr(&w);
    const size_t minf = begin_box(&w,CME_MP4_FOURCC('m','i','n','f'));
    write_dinf(&w); write_stbl(&w); end_box(&w,minf); end_box(&w,mdia); end_box(&w,trak); end_box(&w,moov);

    cme_input* input = 0;
    if (cme_input_open_memory(w.bytes,w.position,&input) != CME_STATUS_OK) return 1;
    cme_mp4_box descriptor = {0};
    descriptor.type=CME_MP4_FOURCC('m','o','o','v'); descriptor.header_size=8U;
    descriptor.offset=moov_offset; descriptor.size=w.position-moov_offset;
    descriptor.payload_offset=moov_offset+8U; descriptor.payload_size=descriptor.size-8U;
    cme_mp4_demux* demux = 0;
    if (cme_mp4_demux_open(input,&descriptor,0,0,&demux) != CME_STATUS_OK || demux == 0) {
        cme_input_destroy(input); return 2;
    }
    cme_mp4_movie_info info;
    cme_mp4_track_info track;
    uint64_t count = 0U;
    uint32_t description_count = 0U;
    cme_mp4_sample_info sample;
    cme_mp4_sample_description_info description;
    if (cme_mp4_demux_get_info(demux,&info) != CME_STATUS_OK || info.track_count != 1U ||
        cme_mp4_demux_get_track(demux,0U,&track) != CME_STATUS_OK || track.track_id != 1U ||
        cme_mp4_demux_get_sample_count(demux,0U,&count) != CME_STATUS_OK || count != 1U ||
        cme_mp4_demux_get_sample_info(demux,0U,0U,&sample) != CME_STATUS_OK ||
        sample.offset != 8U || sample.size != 2U || sample.dts != 0 || sample.pts != 0 || sample.duration != 40) {
        cme_mp4_demux_destroy(demux); cme_input_destroy(input); return 3;
    }
    if (cme_mp4_demux_get_sample_description_count(demux,0U,&description_count) != CME_STATUS_OK ||
        description_count != 1U ||
        cme_mp4_demux_get_sample_description_info(demux,0U,1U,&description) != CME_STATUS_OK ||
        description.format != CME_MP4_FOURCC('a','v','c','1') || description.size != 78U ||
        description.data_reference_index != 1U) {
        cme_mp4_demux_destroy(demux); cme_input_destroy(input); return 4;
    }
    cme_buffer* description_buffer = 0;
    if (cme_buffer_create(128U,&description_buffer) != CME_STATUS_OK ||
        cme_mp4_demux_read_sample_description(demux,0U,1U,description_buffer) != CME_STATUS_OK ||
        cme_buffer_size(description_buffer) != 78U ||
        cme_buffer_const_data(description_buffer)[4] != 'a' ||
        cme_buffer_const_data(description_buffer)[7] != '1') {
        cme_buffer_destroy(description_buffer); cme_mp4_demux_destroy(demux); cme_input_destroy(input); return 5;
    }
    cme_buffer_destroy(description_buffer);

    cme_buffer* buffer = 0;
    cme_packet packet;
    if (cme_buffer_create(4U,&buffer) != CME_STATUS_OK ||
        cme_mp4_demux_read_packet(demux,input,0U,0U,buffer,&packet) != CME_STATUS_OK ||
        cme_buffer_size(buffer) != 2U || cme_buffer_const_data(buffer)[0] != 0x42U ||
        cme_buffer_const_data(buffer)[1] != 0x43U || packet.payload != buffer ||
        packet.pts.value != 0 || packet.dts.value != 0 || packet.duration.value != 40 ||
        packet.time_base.numerator != 1 || packet.time_base.denominator != 1000) {
        cme_buffer_destroy(buffer); cme_mp4_demux_destroy(demux); cme_input_destroy(input); return 6;
    }
    cme_buffer_destroy(buffer); cme_mp4_demux_destroy(demux); cme_input_destroy(input);
    cme_mp4_demux_destroy(0);
    return 0;
}
