# CopyACGN Media Engine (CME)

**Standalone Apache-2.0 media-engine project.** Library version 0.6.0, C ABI version 2. M0, M1, M2-A, and M2-B are complete. The initial joint M2-C/M2-D implementation passed GitHub Actions Run #23 on Ubuntu, Windows, and macOS with 15 CTest targets per platform. The current revision adds actual-`moov` verification, local Data Reference enforcement, and an independently generated real MP4 vector; its local Release and ASan/UBSan suites pass 16/16, while CI for this revision is pending.

## Current implementation

- C-compatible public API and C++20 shared library.
- Error/status diagnostics, checked integer arithmetic, bounded byte buffers, rational timestamps, and Packet/Frame descriptors.
- Memory, UTF-8 path file, and callback-backed Input streams.
- ISO BMFF top-level Box enumeration, ordinary and extended sizes, size-zero Boxes, and `ftyp` metadata.
- Movie and Track metadata from `mvhd`, `tkhd`, `mdhd`, and `hdlr`, including FullBox versions 0 and 1.
- Sample Tables `stsd`, `stts`, `ctts`, `stsc`, `stsz`, `stco`, and `co64`, plus `dinf`/`dref` validation for local self-contained media data.
- Bounded Sample/Chunk expansion, `mdat` range validation, raw-media-timeline PTS/DTS, and compressed Packet reads into caller-owned `cme_buffer` objects.
- Independent limits for Boxes, nesting, metadata bytes, Tracks, Samples, Chunks, Sample Descriptions, `mdat` Boxes, and Packet size.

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

The current tree contains 16 CTest targets, including pure C11 Metadata and Demux API tests and `cme.mp4_real_media`. The latter decodes a checked-in Base64 representation of an FFmpeg-generated two-Track MP4 and verifies all nine Sample boundaries and compressed Packet payloads against independent FFprobe expectations; FFmpeg is not a build, test, or runtime dependency. Local GCC Release and ASan/UBSan validation pass 16/16. The earlier 15-target implementation passed GitHub Actions Run #23 on Ubuntu, Windows, and macOS; the current hardening revision still requires a new CI run.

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

CopyACGN Media Engine（CME）是一个独立开发的 Apache-2.0 音视频基础设施项目。当前联合版本为 0.6.0，C ABI 保持版本 2。

本次增量实现包括 M2-C 的 Movie/Track 元数据，以及 M2-D 的 Sample Table、样本边界、DTS/PTS 和压缩 Packet 读取。旧有 M1、M2-A、M2-B 功能保持兼容，所有可变长度表和 Packet 都有独立资源上限。

目前仍不支持 Fragmented MP4、Edit List、外部 Data Reference、关键帧表、编码配置解析、解码或播放；只有经过验证的本地 self-contained `url ` 引用会被接受，外部引用明确返回 `CME_STATUS_UNSUPPORTED`。初始联合实现已在 GitHub Actions Run #23 的 Ubuntu、Windows、macOS 上各通过 15 项测试。当前加固版本包含 16 个 CTest 目标，本地 Release 和 ASan/UBSan 均为 16/16，并新增独立 FFmpeg 生成、FFprobe 固定期望的真实 MP4 回归测试；当前提交的三平台 CI 仍需重新运行，不能沿用旧结果。
