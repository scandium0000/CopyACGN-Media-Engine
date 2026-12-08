# CopyACGN Media Engine (CME)

**Standalone Apache-2.0 media-engine project.** Library version `0.10.0`, C ABI version `2`. M0, M1, M2-A through M2-E, M3-A, and M3-B are implemented. M3-C adds an initial bounded Fragmented MP4/M4S path for initialization segments, `moof`/`traf`/`trun` metadata, and compressed Sample reads. This is a deliberately scoped fMP4 subset, not a claim of full ISO BMFF/CMAF conformance.

## Current implementation

- C-compatible public API and C++20 shared library.
- Error/status diagnostics, checked integer arithmetic, bounded byte buffers, rational timestamps, and Packet/Frame descriptors.
- Memory, UTF-8 path file, and callback-backed Input streams.
- ISO BMFF top-level Box enumeration, `ftyp`, Movie/Track metadata, Sample Tables, Sample/Chunk mapping, raw-media-timeline timestamps, and bounded compressed Packet reads.
- Sample Description enumeration and copying of complete raw Sample Entry records.
- Initial MPEG-TS support: 188-byte packet parsing, adaptation fields/PCR, PAT/PMT PSI assembly and CRC validation, program/stream enumeration, continuity diagnostics, and bounded packet-payload extraction.
- PES support: strict PES start/header parsing, PTS/DTS extraction as raw 33-bit 90 kHz values, optional-header boundary/marker validation, bounded PES assembly across TS packets, and conversion to the common `cme_packet` descriptor.
- Fragmented MP4/M4S support: `iso6`-or-newer `ftyp`/`moov`/`mvex` initialization, `trex` defaults, `styp`/`moof`/`traf`/`tfhd`/`tfdt`/`trun` parsing, checked multi-run/multi-`mdat` sample mapping, and timestamped compressed Packets.

## M3-B PES behavior

`cme_mpegts_parse_pes_header` parses a PES header from the beginning of a byte range. It returns `CME_STATUS_WOULD_BLOCK` for a short/incomplete header and `CME_STATUS_BITSTREAM_ERROR` for malformed markers, invalid PTS/DTS flags, inconsistent lengths, invalid optional fields, or invalid stuffing.

`cme_mpegts_read_pes` requires a TS packet whose payload-unit-start indicator marks the start of a PES. It follows that PID, assembles the packet across subsequent TS payloads, removes the PES header, and writes elementary-stream bytes into a caller-owned bounded `cme_buffer`. A non-zero `PES_packet_length` determines the exact PES end. A zero length is bounded by the next PES start on the same PID or by end-of-input. Byte-equivalent duplicate TS payload packets are skipped. H.222.0 only permits zero-length PES packets in Transport Streams for video elementary-stream payloads; this codec-agnostic layer does not classify every PMT `stream_type` to enforce that semantic restriction, so successful parsing is not proof of video-only applicability.

The returned `cme_packet` uses time base `1/90000`. PTS and DTS are raw 33-bit clock ticks and are not unwrapped across their 33-bit rollover. Missing timestamps and duration remain unknown. Keyframe flags are not inferred. `stream_index` follows flattened PMT program/stream enumeration; an unmapped PID uses `CME_MPEGTS_STREAM_INDEX_UNKNOWN`.

## Scope and limitations

CME is not yet a complete MP4 demuxer or media player. The initial Fragmented MP4/M4S subset is implemented, but HLS playlists and scheduling, codec-configuration parsing, audio/video decoding and encoding, subtitle parsing/rendering, synchronization, filters, and playback are not yet implemented. M3-A/M3-B currently require a seekable, known-size Input and 188-byte MPEG-TS packets; live/non-seekable transport inputs, 192-byte M2TS, and 204-byte Reed-Solomon packet forms are not supported.

PES scrambling and TS transport scrambling are reported as unsupported by the assembly API. No decryption, DRM, codec identification from private descriptors, access-unit parsing, or decoding is performed. A zero-length PES ending at EOF is accepted as the final PES in the supplied input; a live stream boundary model is future work.

CME has no FFmpeg, GStreamer, VLC/libVLC, or mpv runtime dependency. Copyright licensing and codec/container patent considerations are reviewed separately; Apache-2.0 does not grant patent clearance for every media format or codec.

## Build and test

Requirements: CMake 3.24+, a C++20 compiler, and a C11 compiler for API compatibility tests.

```bash
cmake -S . -B build -DCME_BUILD_TESTS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The CMake suite contains 22 tests after M3-C: C++ and pure C11 MPEG-TS/PES/fMP4 API coverage, alongside the existing core, Input, MP4 metadata/demux, and real-media tests. The M3-C apply workflow validates the full suite on Ubuntu, Windows, and macOS before committing the patch. A passing build alone is not milestone acceptance.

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

CopyACGN Media Engine（CME）是一个独立开发的 Apache-2.0 音视频基础设施项目。当前开发版本为 0.10.0，C ABI 保持版本 2。M3-A/M3-B 提供 MPEG-TS、PAT/PMT、PES 组装及 PTS/DTS；M3-C 增加 Fragmented MP4/M4S 初始化段、媒体分片、样本映射和 Packet 读取。

当前仍不实现 HLS 播放列表调度、codec 配置解释、音视频解码/编码、字幕渲染或实际播放。M3-C 不处理 Edit List、外部数据引用、加密、DRM、时钟恢复或跨分片时间连续性检查；其时间戳保留为 Track media timescale 单位。
