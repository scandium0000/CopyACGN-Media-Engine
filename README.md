# CopyACGN Media Engine (CME)

**A standalone, Apache-2.0-licensed media-engine project.**

> **Project status: early bootstrap.** The current repository scaffold contains the public C API shell, build configuration, tests, and engineering policies. It does **not** yet contain a demuxer, audio decoder, video decoder, or production playback pipeline.

[简体中文说明](#项目简介)

## Project goals

CME is intended to become an independently developed media engine with its own parsing, decoding, timing, and output pipeline. The project is designed to be reusable by CopyACGN and other applications through a stable C ABI.

The initial implementation language is C++20. Public cross-language interfaces use C-compatible types and functions. Platform-specific output adapters will be introduced only after the core boundaries are validated.

## Current scope

- Establish an independent repository and Apache License 2.0 project policy.
- Build a dependency-free C++20 shared-library skeleton.
- Define an initial C ABI and test it on desktop CI platforms.
- Document architecture, dependency restrictions, codec review, and development stages.

## Explicit non-goals for this bootstrap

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

## Repository map

```text
.
├── .github/workflows/ci.yml
├── docs/
│   ├── ARCHITECTURE.md
│   ├── CODEC_AND_PATENT_POLICY.md
│   ├── DEPENDENCY_POLICY.md
│   ├── PROJECT_CHARTER.md
│   └── ROADMAP.md
├── include/cme/cme.h
├── src/cme.cpp
├── tests/test_version.cpp
├── CMakeLists.txt
├── CONTRIBUTING.md
├── LICENSE
└── README.md
```

## Relationship with CopyACGN

CME is a separate repository and release unit. CopyACGN is a potential downstream consumer, not a subdirectory or source-code owner of CME. Early Android playback experiments may be performed in CopyACGN independently; their results can inform a later CME Android adapter and integration contract. This bootstrap does not modify or require changes to the CopyACGN repository.

## License

CME is licensed under the Apache License, Version 2.0. See [LICENSE](LICENSE).

Third-party codec patent conditions, where applicable, are reviewed separately from copyright licensing. See [docs/CODEC_AND_PATENT_POLICY.md](docs/CODEC_AND_PATENT_POLICY.md).

---

## 项目简介

CopyACGN Media Engine（CME）是一个独立开发的音视频引擎项目，采用 Apache License 2.0。项目目标是自行构建媒体输入、容器解析、音视频解码、时间调度及输出管线，并通过稳定的 C ABI 向上层应用提供接口。

当前仅完成仓库初始化骨架、基础 C ABI、CMake 构建和 CI 测试；**尚未实现任何实际容器解析器或音视频解码器**。Android 端可先在 CopyACGN 项目中独立验证播放需求，再将验证结果用于 CME 的 Android 适配设计。本仓库不会直接修改 CopyACGN。
