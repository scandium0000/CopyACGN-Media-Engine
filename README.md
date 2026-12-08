# CopyACGN Media Engine (CME)

**Standalone Apache-2.0 media-engine project.** Library version `0.9.0`, C ABI version `2`. M0, M1, M2-A through M2-E, and M3-A are implemented. M3-B introduces bounded PES header parsing, cross-TS-packet PES assembly, raw PTS/DTS extraction, and output through the shared `cme_packet` descriptor. M3-B cross-platform CI acceptance is pending.

## Current implementation

- C-compatible public API and C++20 shared library.
- Error/status diagnostics, checked integer arithmetic, bounded byte buffers, rational timestamps, and Packet/Frame descriptors.
- Memory, UTF-8 path file, and callback-backed Input streams.
- ISO BMFF top-level Box enumeration, `ftyp`, Movie/Track metadata, Sample Tables, Sample/Chunk mapping, raw-media-timeline timestamps, and bounded compressed Packet reads.
- Sample Description enumeration and copying of complete raw Sample Entry records.
- Initial MPEG-TS support: 188-byte packet parsing, adaptation fields/PCR, PAT/PMT PSI assembly and CRC validation, program/stream enumeration, continuity diagnostics, and bounded packet-payload extraction.
- PES support: strict PES start/header parsing, PTS/DTS extraction as raw 33-bit 90 kHz values, optional-header boundary/marker validation, bounded PES assembly across TS packets, and conversion to the common `cme_packet` descriptor.

## M3-B PES behavior

`cme_mpegts_parse_pes_header` parses a PES header from the beginning of a byte range. It returns `CME_STATUS_WOULD_BLOCK` for a short/incomplete header and `CME_STATUS_BITSTREAM_ERROR` for malformed markers, invalid PTS/DTS flags, inconsistent lengths, invalid optional fields, or invalid stuffing.

`cme_mpegts_read_pes` requires a TS packet whose payload-unit-start indicator marks the start of a PES. It follows that PID, assembles the packet across subsequent TS payloads, removes the PES header, and writes elementary-stream bytes into a caller-owned bounded `cme_buffer`. A non-zero `PES_packet_length` determines the exact PES end. A zero length is bounded by the next PES start on the same PID or by end-of-input. Byte-equivalent duplicate TS payload packets are skipped. H.222.0 only permits zero-length PES packets in Transport Streams for video elementary-stream payloads; this codec-agnostic layer does not classify every PMT `stream_type` to enforce that semantic restriction, so successful parsing is not proof of video-only applicability.

The returned `cme_packet` uses time base `1/90000`. PTS and DTS are raw 33-bit clock ticks and are not unwrapped across their 33-bit rollover. Missing timestamps and duration remain unknown. Keyframe flags are not inferred. `stream_index` follows flattened PMT program/stream enumeration; an unmapped PID uses `CME_MPEGTS_STREAM_INDEX_UNKNOWN`.

## Scope and limitations

CME is not yet a complete MP4 demuxer or media player. Fragmented MP4/M4S, HLS playlists and scheduling, codec-configuration parsing, audio/video decoding and encoding, subtitle parsing/rendering, synchronization, filters, and playback are not yet implemented. M3-A/M3-B currently require a seekable, known-size Input and 188-byte MPEG-TS packets; live/non-seekable transport inputs, 192-byte M2TS, and 204-byte Reed-Solomon packet forms are not supported.

PES scrambling and TS transport scrambling are reported as unsupported by the assembly API. No decryption, DRM, codec identification from private descriptors, access-unit parsing, or decoding is performed. A zero-length PES ending at EOF is accepted as the final PES in the supplied input; a live stream boundary model is future work.

CME has no FFmpeg, GStreamer, VLC/libVLC, or mpv runtime dependency. Copyright licensing and codec/container patent considerations are reviewed separately; Apache-2.0 does not grant patent clearance for every media format or codec.

## Build and test

Requirements: CMake 3.24+, a C++20 compiler, and a C11 compiler for API compatibility tests.

```bash
cmake -S . -B build -DCME_BUILD_TESTS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The CMake suite contains 20 tests after M3-B: C++ and pure C11 MPEG-TS/PES API coverage, alongside the existing core, Input, MP4 metadata/demux, and real-media tests. M3-B acceptance requires all tests to pass on Ubuntu, Windows, and macOS. A passing build alone is not milestone acceptance.

## Repository structure

```text
include/cme/       Public C ABI headers
src/               C++20 implementation
src/internal/      Internal checked readers, arithmetic, and Movie model
tests/             C and C++ tests
fuzz/              Optional libFuzzer targets
docs/              Architecture, milestone, and policy documents
```

## Project summary

CopyACGN Media Engine（CME）是一个独立开发的 Apache-2.0 音视频基础设施项目。当前开发版本为 0.9.0，C ABI 保持版本 2。M3-A 已完成 MPEG-TS 188 字节包、PAT/PMT、连续计数诊断和 Payload 读取；M3-B 增加 PES 头解析、PTS/DTS 和跨 TS 包的 PES 组装。

本阶段仍不实现 HLS 播放列表、fMP4/M4S、codec 配置解释、音视频解码/编码、字幕渲染或实际播放。PES 中的时间戳仍是 90 kHz 时钟的原始 33-bit 数值，不做回绕展开或时钟同步。M3-B 需要完成本次三平台 CI 才能正式验收。
