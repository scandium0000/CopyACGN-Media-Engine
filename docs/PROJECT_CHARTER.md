# CME Project Charter

## Identity

- **Project:** CopyACGN Media Engine
- **Short name:** CME
- **Repository name:** `CopyACGN-Media-Engine`
- **License:** Apache License 2.0
- **Primary implementation language:** C++20
- **Public integration boundary:** C ABI, with platform-specific adapters where required

## Mission

Build an independently maintained media engine whose core parsing, decoding, timeline, and scheduling components are implemented within CME and can be consumed by CopyACGN or other applications.

## Design principles

1. **Independent project:** CME has its own repository, versioning, roadmap, CI, release process, and license records.
2. **Own implementation:** Core parsing and decoding code is developed from public specifications and independently written implementations. Third-party implementation code is not copied into the project by default.
3. **Permissive dependency policy:** GPL and LGPL dependencies are not permitted in build or runtime dependency graphs. Preferred third-party licenses include Apache-2.0, MIT, BSD, and zlib, subject to full review.
4. **C ABI boundary:** No C++ standard-library types, exceptions, or ownership-sensitive C++ objects cross the public ABI.
5. **Correctness before coverage:** Implement a small, testable format subset before expanding codec or container coverage.
6. **Security by construction:** Treat all media input as untrusted. Parsing must use explicit bounds checks, checked arithmetic, resource limits, and fuzz testing.
7. **Patent review is separate:** A permissive source-code license does not itself settle codec patent obligations.

## Scope

CME is intended to contain:

- Input and byte-stream abstractions.
- Container demuxers and elementary-stream readers.
- Independently implemented audio and video decoders.
- Packet/frame models, timestamps, synchronization, and scheduling.
- Audio/video output abstractions and platform adapters.
- Public C ABI and SDK packaging.
- Test vectors, unit/integration tests, fuzz targets, and performance benchmarks.

## Non-goals

- Replacing the CopyACGN application UI or business logic.
- Becoming a general-purpose media editor.
- Accepting GPL/LGPL code because it is dynamically linked or isolated in a separate process.
- Claiming codec support before conformance and robustness testing.
- Promising hardware decoding before a platform-specific design and test plan exist.

## Relationship with CopyACGN

CopyACGN is a downstream consumer candidate. It is not a source subtree of CME. Android playback experiments may first be conducted independently in CopyACGN to establish practical requirements. Those experiments do not make CopyACGN a CME dependency, and this repository must not require changes to CopyACGN during the bootstrap stage.

When integration is ready, CME will provide a versioned SDK/API contract and platform packaging instructions. CopyACGN will consume a released CME artifact rather than copying CME source files into its own codebase.
