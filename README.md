# CopyACGN Media Engine (CME)

**Standalone Apache-2.0 media-engine project.** The M0 repository foundation, M1 core primitives, and M2-A input-stream foundation are complete. M2-A passed the Ubuntu, Windows, and macOS CI matrix on 2026-12-07 (9/9 tests per platform; 27/27 test executions). M2-B now introduces the first ISO Base Media File Format (ISOBMFF/MP4) top-level Box parser.

## Current implementation

- C-compatible public API and C++20 shared library.
- Error/status diagnostics, checked integer arithmetic, bounded byte buffers, rational timestamps, packet/frame descriptors.
- Memory, UTF-8 path file, and callback-backed input streams.
- ISO BMFF top-level Box enumeration for seekable inputs with a known size.
- 32-bit box sizes, 64-bit extended sizes, and size-zero boxes extending to EOF.
- `ftyp` major brand, minor version, and up to 32 compatible brands.
- Configurable maximum top-level box count and box size.
- Bounds checks for truncated headers, invalid sizes, overrun, and configured limits.

## M2-B scope and limitations

This is a **Box-structure parser, not a complete MP4 demuxer**. It does not yet parse `moov` children, tracks, sample tables, fragmented MP4 fragments, edit lists, encryption, codec configuration, or media packets. It does not decode audio or video. Only seekable inputs with a known size are accepted. The parser borrows the `cme_input` handle; keep it alive and do not use or reposition it independently while the parser exists.

## Build and test

Requirements: CMake 3.24+ and a C++20 compiler.

```bash
cmake -S . -B build -DCME_BUILD_TESTS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

## Repository structure

```text
include/cme/       Public C ABI headers
src/               C++20 implementation
src/internal/      Internal checked readers and arithmetic
tests/             C and C++ tests
fuzz/              Optional libFuzzer targets
docs/              Architecture, milestone, and policy documents
```

CME has no FFmpeg, GStreamer, VLC/libVLC, or mpv runtime dependency. Copyright licensing and codec/container patent considerations are reviewed separately; Apache-2.0 does not grant patent clearance for every media format or codec.

---

## 项目简介

CopyACGN Media Engine（CME）是一个独立开发的音视频引擎项目，采用 Apache License 2.0。M0 仓库基础、M1 核心原语和 M2-A 输入流基础设施均已完成；M2-A 已通过 Ubuntu、Windows、macOS 三平台 CI（每个平台 9/9 项测试通过，共 27 次测试执行）。

当前 M2-B 开始实现 ISO BMFF（MP4）容器的顶层 Box 解析，包括普通长度、64 位扩展长度、延伸至文件末尾的 Box，以及 `ftyp` 品牌信息。**这还不是完整 MP4 解复用器**：尚未解析 `moov` 内部轨道/样本表，也没有音视频解码或播放能力。当前解析器要求输入支持 seek、tell 和已知文件长度。

项目不依赖 FFmpeg、GStreamer、VLC/libVLC 或 mpv 等 GPL/LGPL 运行时组件。许可证合规与媒体格式/编码专利审查是两个独立问题，Apache-2.0 不代表自动获得所有媒体专利许可。
