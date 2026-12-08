# CopyACGN Media Engine (CME)

**Standalone Apache-2.0 media-engine project.** Library version 0.8.0, C ABI version 2. M0, M1, and M2-A through M2-E are implemented. M3-A adds an initial bounded 188-byte MPEG-TS reader with PAT/PMT parsing; the M3-A revision awaits cross-platform CI acceptance.

## Current implementation

- C-compatible public API and C++20 shared library.
- Error/status diagnostics, checked integer arithmetic, bounded byte buffers, rational timestamps, and Packet/Frame descriptors.
- Memory, UTF-8 path file, and callback-backed Input streams.
- ISO BMFF top-level Box enumeration, ordinary and extended sizes, size-zero Boxes, and `ftyp` metadata.
- Movie and Track metadata from `mvhd`, `tkhd`, `mdhd`, and `hdlr`, including FullBox versions 0 and 1.
- Sample Tables `stsd`, `stts`, `ctts`, `stsc`, `stsz`, `stco`, and `co64`, plus `dinf`/`dref` validation for local self-contained media data.
- Bounded Sample/Chunk expansion, `mdat` range validation, raw-media-timeline PTS/DTS, and compressed Packet reads into caller-owned `cme_buffer` objects.
- One-based Sample Description enumeration and copying of complete raw Sample Entry records, including codec-specific child boxes, from Demux-owned metadata.
- Independent limits for Boxes, nesting, metadata bytes, Tracks, Samples, Chunks, Sample Descriptions, `mdat` Boxes, Packet size, TS packets, programs, and elementary streams.
- Initial MPEG-TS support: 188-byte packet parsing, adaptation fields/PCR, PAT/PMT PSI assembly and CRC validation, program/stream enumeration, continuity diagnostics, and bounded packet-payload extraction.

## Scope and limitations

CME is not yet a complete MP4 demuxer or media player. Fragmented MP4, `stz2`, `stss`, edit lists, external Data Reference resolution, codec-configuration parsing, decoding, synchronization, rendering, and playback are not implemented. Only validated self-contained `url ` Data References are accepted; external references fail explicitly with `CME_STATUS_UNSUPPORTED`. Packet timestamps use the raw media timeline. Packet flags do not infer keyframe status.

Top-level M2-B enumeration and M2-C/M2-D opens borrow Input under their documented contracts. Metadata and Demux objects own their parsed results but never own Input. Movie/Demux open and Packet reads restore the original Input cursor; callers must not perform concurrent cursor operations on the same handle.

CME has no FFmpeg, GStreamer, VLC/libVLC, or mpv runtime dependency. Copyright licensing and codec/container patent considerations are reviewed separately; Apache-2.0 does not grant patent clearance for every media format or codec.

## Build and test

Requirements: CMake 3.24+, a C++20 compiler, and a C11 compiler for API compatibility tests.

```bash
cmake -S . -B build -DCME_BUILD_TESTS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The current tree contains 18 CTest targets, including pure C11 Metadata, Demux, and MPEG-TS API tests, Sample Description access checks, and `cme.mp4_real_media`. The latter decodes a checked-in Base64 representation of an FFmpeg-generated two-Track MP4 and verifies all nine Sample boundaries and compressed Packet payloads against independent FFprobe expectations; FFmpeg is not a build, test, or runtime dependency. Local GCC Release and ASan/UBSan validation pass 16/16. The initial 15-target implementation passed GitHub Actions Run #23; the current hardening revision passed Run #31 with 16/16 tests on Ubuntu, Windows, and macOS (48/48 executions).

## Repository structure

```text
include/cme/       Public C ABI headers
src/               C++20 implementation
src/internal/      Internal checked readers, arithmetic, and Movie model
tests/             C and C++ tests
fuzz/              Optional libFuzzer targets
docs/              Architecture, milestone, and policy documents
```

Milestone details:

- `docs/M2B_ISOBMFF_BOXES.md`
- `docs/M2C_MOVIE_TRACK_METADATA.md`
- `docs/M2D_SAMPLE_TABLES_AND_PACKETS.md`

---

## 项目简介

CopyACGN Media Engine（CME）是一个独立开发的 Apache-2.0 音视频基础设施项目。当前版本为 0.8.0，C ABI 保持版本 2。

本次增量实现包括 M2-C 的 Movie/Track 元数据，以及 M2-D 的 Sample Table、样本边界、DTS/PTS 和压缩 Packet 读取。旧有 M1、M2-A、M2-B 功能保持兼容，所有可变长度表和 Packet 都有独立资源上限。

目前仍不支持 Fragmented MP4、Edit List、外部 Data Reference 解析、关键帧表、编码配置解释、解码或播放；只有经过验证的本地 self-contained `url ` 引用会被接受，外部引用明确返回 `CME_STATUS_UNSUPPORTED`。M2-C/M2-D 加固版本已在 GitHub Actions Run #31 的 Ubuntu、Windows、macOS 上各通过 16 项测试（48/48 次执行）。M2-E 已提供原始 Sample Entry 读取接口。M3-A 新增 188 字节 MPEG-TS 读取、PAT/PMT 解析和 Packet Payload 读取；当前尚未实现 PES、HLS 或 fMP4/M4S。
