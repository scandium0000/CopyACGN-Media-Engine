#ifndef CME_TEST_MP4_BUILDER_HPP
#define CME_TEST_MP4_BUILDER_HPP

#include "cme/mp4_demux.h"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace cme_test {
using Bytes = std::vector<uint8_t>;

inline void put16(Bytes& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v >> 8U));
    b.push_back(static_cast<uint8_t>(v));
}
inline void put32(Bytes& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v >> 24U));
    b.push_back(static_cast<uint8_t>(v >> 16U));
    b.push_back(static_cast<uint8_t>(v >> 8U));
    b.push_back(static_cast<uint8_t>(v));
}
inline void put64(Bytes& b, uint64_t v) {
    put32(b, static_cast<uint32_t>(v >> 32U));
    put32(b, static_cast<uint32_t>(v));
}
inline void put_fourcc(Bytes& b, const char* value) {
    b.insert(b.end(), value, value + 4);
}
inline Bytes box(uint32_t type, const Bytes& payload) {
    Bytes result;
    put32(result, static_cast<uint32_t>(payload.size() + 8U));
    put32(result, type);
    result.insert(result.end(), payload.begin(), payload.end());
    return result;
}
inline Bytes fullbox(uint8_t version, uint32_t flags, const Bytes& body) {
    Bytes payload;
    payload.reserve(4U + body.size());
    payload.push_back(version);
    payload.push_back(static_cast<uint8_t>(flags >> 16U));
    payload.push_back(static_cast<uint8_t>(flags >> 8U));
    payload.push_back(static_cast<uint8_t>(flags));
    payload.insert(payload.end(), body.begin(), body.end());
    return payload;
}
inline Bytes mvhd(uint8_t version, uint32_t timescale, uint64_t duration, uint32_t flags = 0U) {
    Bytes body;
    if (version == 0U) { put32(body, 1U); put32(body, 2U); }
    else { put64(body, 1U); put64(body, 2U); }
    put32(body, timescale);
    if (version == 0U) put32(body, static_cast<uint32_t>(duration));
    else put64(body, duration);
    put32(body, 0x00010000U); put16(body, 0x0100U); put16(body, 0U);
    put32(body, 0U); put32(body, 0U);
    for (int i = 0; i < 9; ++i) put32(body, i == 0 || i == 4 || i == 8 ? 0x00010000U : 0U);
    for (int i = 0; i < 6; ++i) put32(body, 0U);
    put32(body, 2U);
    return box(CME_MP4_FOURCC('m','v','h','d'), fullbox(version, flags, body));
}
inline Bytes tkhd(uint8_t version, uint32_t id, uint64_t duration, uint32_t width, uint32_t height,
                  uint32_t flags = 3U) {
    Bytes body;
    if (version == 0U) { put32(body, 1U); put32(body, 2U); }
    else { put64(body, 1U); put64(body, 2U); }
    put32(body, id); put32(body, 0U);
    if (version == 0U) put32(body, static_cast<uint32_t>(duration));
    else put64(body, duration);
    put32(body, 0U); put32(body, 0U);
    put16(body, 0U); put16(body, 0U); put16(body, 0U); put16(body, 0U);
    for (int i = 0; i < 9; ++i) put32(body, i == 0 || i == 4 || i == 8 ? 0x00010000U : 0U);
    put32(body, width); put32(body, height);
    return box(CME_MP4_FOURCC('t','k','h','d'), fullbox(version, flags, body));
}
inline uint16_t language(char a, char b, char c) {
    return static_cast<uint16_t>((static_cast<uint16_t>(a - 0x60) << 10U) |
                                 (static_cast<uint16_t>(b - 0x60) << 5U) |
                                 static_cast<uint16_t>(c - 0x60));
}
inline Bytes mdhd(uint8_t version, uint32_t timescale, uint64_t duration,
                  uint16_t packed_language = language('e','n','g'), uint16_t pre_defined = 0U) {
    Bytes body;
    if (version == 0U) { put32(body, 1U); put32(body, 2U); }
    else { put64(body, 1U); put64(body, 2U); }
    put32(body, timescale);
    if (version == 0U) put32(body, static_cast<uint32_t>(duration));
    else put64(body, duration);
    put16(body, packed_language); put16(body, pre_defined);
    return box(CME_MP4_FOURCC('m','d','h','d'), fullbox(version, 0U, body));
}
inline Bytes hdlr(uint32_t handler) {
    Bytes body;
    put32(body, 0U); put32(body, handler);
    put32(body, 0U); put32(body, 0U); put32(body, 0U);
    body.push_back(0U);
    return box(CME_MP4_FOURCC('h','d','l','r'), fullbox(0U, 0U, body));
}
inline Bytes container(uint32_t type, const std::vector<Bytes>& children) {
    Bytes payload;
    for (const auto& child : children) payload.insert(payload.end(), child.begin(), child.end());
    return box(type, payload);
}
inline Bytes url_data_reference(uint32_t flags = 1U, const Bytes& location = {}) {
    return box(CME_MP4_FOURCC('u','r','l',' '), fullbox(0U, flags, location));
}
inline Bytes dref(const std::vector<Bytes>& entries) {
    Bytes body;
    put32(body, static_cast<uint32_t>(entries.size()));
    for (const auto& entry : entries) body.insert(body.end(), entry.begin(), entry.end());
    return box(CME_MP4_FOURCC('d','r','e','f'), fullbox(0U, 0U, body));
}
inline Bytes dinf(const std::vector<Bytes>& entries = {url_data_reference()}) {
    return container(CME_MP4_FOURCC('d','i','n','f'), {dref(entries)});
}
inline Bytes trak(const Bytes& track_header, const Bytes& media_header, const Bytes& handler,
                  const Bytes& sample_table = {}, const Bytes& data_info = dinf()) {
    std::vector<Bytes> mdia_children{media_header, handler};
    if (!sample_table.empty()) {
        std::vector<Bytes> minf_children;
        if (!data_info.empty()) minf_children.push_back(data_info);
        minf_children.push_back(sample_table);
        mdia_children.push_back(container(CME_MP4_FOURCC('m','i','n','f'), minf_children));
    }
    return container(CME_MP4_FOURCC('t','r','a','k'),
        {track_header, container(CME_MP4_FOURCC('m','d','i','a'), mdia_children)});
}
inline Bytes moov(const Bytes& movie_header, const std::vector<Bytes>& tracks) {
    std::vector<Bytes> children{movie_header};
    children.insert(children.end(), tracks.begin(), tracks.end());
    return container(CME_MP4_FOURCC('m','o','o','v'), children);
}
inline cme_mp4_box descriptor(const Bytes& bytes, uint64_t offset = 0U) {
    cme_mp4_box result{};
    result.type = CME_MP4_FOURCC('m','o','o','v');
    result.header_size = 8U;
    result.offset = offset;
    result.size = bytes.size() - static_cast<size_t>(offset);
    result.payload_offset = offset + 8U;
    result.payload_size = result.size - 8U;
    return result;
}
inline Bytes table_payload(uint8_t version, const Bytes& entries) {
    return fullbox(version, 0U, entries);
}
inline Bytes stsd(uint32_t format, uint32_t entry_size, uint16_t data_reference_index = 1U) {
    Bytes entries;
    put32(entries, 1U);
    put32(entries, entry_size); put32(entries, format);
    put32(entries, 0U); put16(entries, 0U); put16(entries, data_reference_index);
    while (entries.size() < 4U + entry_size) entries.push_back(0U);
    return box(CME_MP4_FOURCC('s','t','s','d'), table_payload(0U, entries));
}
inline Bytes stts(const std::vector<std::pair<uint32_t,uint32_t>>& values) {
    Bytes entries; put32(entries, static_cast<uint32_t>(values.size()));
    for (const auto& value : values) { put32(entries, value.first); put32(entries, value.second); }
    return box(CME_MP4_FOURCC('s','t','t','s'), table_payload(0U, entries));
}
inline Bytes ctts(uint8_t version, const std::vector<std::pair<uint32_t,int32_t>>& values) {
    Bytes entries; put32(entries, static_cast<uint32_t>(values.size()));
    for (const auto& value : values) {
        put32(entries, value.first); put32(entries, static_cast<uint32_t>(value.second));
    }
    return box(CME_MP4_FOURCC('c','t','t','s'), table_payload(version, entries));
}
struct StscValue { uint32_t first; uint32_t count; uint32_t description; };
inline Bytes stsc(const std::vector<StscValue>& values) {
    Bytes entries; put32(entries, static_cast<uint32_t>(values.size()));
    for (const auto& value : values) {
        put32(entries, value.first); put32(entries, value.count); put32(entries, value.description);
    }
    return box(CME_MP4_FOURCC('s','t','s','c'), table_payload(0U, entries));
}
inline Bytes stsz(uint32_t uniform, const std::vector<uint32_t>& sizes, uint32_t declared_count = UINT32_MAX) {
    Bytes entries; put32(entries, uniform);
    put32(entries, declared_count == UINT32_MAX ? static_cast<uint32_t>(sizes.size()) : declared_count);
    if (uniform == 0U) for (const uint32_t size : sizes) put32(entries, size);
    return box(CME_MP4_FOURCC('s','t','s','z'), table_payload(0U, entries));
}
inline Bytes chunk_offsets(bool co64, const std::vector<uint64_t>& offsets) {
    Bytes entries; put32(entries, static_cast<uint32_t>(offsets.size()));
    for (const uint64_t offset : offsets) { if (co64) put64(entries, offset); else put32(entries, static_cast<uint32_t>(offset)); }
    return box(co64 ? CME_MP4_FOURCC('c','o','6','4') : CME_MP4_FOURCC('s','t','c','o'),
               table_payload(0U, entries));
}
inline Bytes sample_table(const Bytes& descriptions, const Bytes& decoding_time, const Bytes& composition_time,
                          const Bytes& sample_chunks, const Bytes& sample_sizes, const Bytes& offsets) {
    std::vector<Bytes> children{descriptions, decoding_time};
    if (!composition_time.empty()) children.push_back(composition_time);
    children.push_back(sample_chunks); children.push_back(sample_sizes); children.push_back(offsets);
    return container(CME_MP4_FOURCC('s','t','b','l'), children);
}
inline Bytes default_stbl(uint32_t format = CME_MP4_FOURCC('a','v','c','1')) {
    return sample_table(stsd(format, format == CME_MP4_FOURCC('a','v','c','1') ? 78U : 36U),
                        stts({}), {}, stsc({}), stsz(0U, {}), chunk_offsets(false, {}));
}
inline Bytes file_with_mdat(const Bytes& media, const Bytes& moov_box) {
    Bytes result = box(CME_MP4_FOURCC('m','d','a','t'), media);
    result.insert(result.end(), moov_box.begin(), moov_box.end());
    return result;
}
} // namespace cme_test

#endif
