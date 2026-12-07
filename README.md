# CopyACGN Media Engine (CME)

**A standalone, Apache-2.0-licensed media-engine project.**

> **Project status: M1 core primitives implemented; cross-platform CI acceptance pending.** CME now contains a public C ABI for status/error handling, bounded buffers, rational timestamps, and Packet/Frame descriptors, plus internal byte/bit readers and unit tests. It still does **not** contain a container demuxer, audio decoder, video decoder, or production playback pipeline.

[简体中文说明](#项目简介)

## Project goals

CME is intended to become an independently developed media engine with its own parsing, decoding, timing, and output pipeline. The project is designed to be reusable by CopyACGN and other applications through a stable C ABI.

The initial implementation language is C++20. Public cross-language interfaces use C-compatible types and functions. Platform-specific output adapters will be introduced only after the core boundaries are validated.

## Current implementation

- C-compatible status codes and thread-local error diagnostics.
- Normalized rational values and explicit known/unknown timestamps.
- Bounded opaque byte buffers with explicit allocation limits.
- Packet and Frame metadata descriptors with borrowed-buffer lifetime rules.
- Internal bounds-checked big-endian byte and MSB-first bit readers.
- Unit tests and an optional Clang/libFuzzer reader harness.

## Explicit non-goals at this stage

- No claim of supporting any media container or codec yet.
- No FFmpeg, GStreamer, VLC/libVLC, mpv, or other GPL/LGPL runtime dependency.
- No Android SDK integration in this repository yet.
- No copying or adapting third-party decoder implementation code without a separate license review.

## Build and test

Requirements: CMake 3.24 or newer and a C++20 compiler.

```bash
cmake -S . -B build -DCME_BUILD_TESTS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Optional fuzz build requires Clang with libFuzzer:

```bash
cmake -S . -B build-fuzz -DCME_BUILD_TESTS=OFF -DCME_BUILD_FUZZERS=ON -DCMAKE_CXX_COMPILER=clang++
cmake --build build-fuzz --config Debug --parallel
./build-fuzz/cme_fuzz_readers -max_len=4096 -max_total_time=60
```

## Repository map

```text
.
├── .github/workflows/
├── docs/
│   ├── ARCHITECTURE.md
│   ├── CODEC_AND_PATENT_POLICY.md
│   ├── DEPENDENCY_POLICY.md
│   ├── M1_CORE_PRIMITIVES.md
│   ├── PROJECT_CHARTER.md
│   └── ROADMAP.md
├── fuzz/fuzz_readers.cpp
├── include/cme/cme.h
├── src/
│   ├── internal/
│   │   ├── bit_reader.hpp
│   │   ├── byte_reader.hpp
│   │   └── checked_math.hpp
│   └── cme.cpp
├── tests/
├── CMakeLists.txt
├── CONTRIBUTING.md
├── LICENSE
└── README.md
```

## Relationship with CopyACGN

CME is a separate repository and release unit. CopyACGN is a potential downstream consumer, not a subdirectory or source-code owner of CME. Early Android playback experiments may be performed in CopyACGN independently; their results can inform a later CME Android adapter and integration contract. This repository does not modify CopyACGN.

## License

CME is licensed under the Apache License, Version 2.0. See [LICENSE](LICENSE).

Third-party codec patent conditions, where applicable, are reviewed separately from copyright licensing. See [docs/CODEC_AND_PATENT_POLICY.md](docs/CODEC_AND_PATENT_POLICY.md).

---

## 项目简介

CopyACGN Media Engine（CME）是一个独立开发的音视频引擎项目，采用 Apache License 2.0。当前已实现 M1 基础运行时原语：状态码、错误诊断、受限缓冲区、时间基与时间戳、Packet/Frame 元数据以及内部字节/位读取器，并附带单元测试和可选模糊测试入口。

**当前尚未实现任何实际容器解析器或音视频解码器，也不是可直接用于生产播放的完整播放器。** Android 端可先在 CopyACGN 项目中独立验证播放需求，再将验证结果用于 CME 的 Android 适配设计。本仓库不会直接修改 CopyACGN。
