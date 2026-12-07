# CME Roadmap

The roadmap is milestone-based. A milestone is complete only after its tests and documentation are reviewed.

## M0 — Repository and build foundation

- [x] Independent project identity and Apache-2.0 license file.
- [x] C++20 CMake shared-library skeleton.
- [x] Minimal C ABI version functions.
- [x] Desktop CI build and smoke test.
- [x] Architecture, dependency, and codec-review policies.

## M1 — Core primitives

- [x] Error/status model and per-thread diagnostic reporting.
- [x] Checked integer arithmetic and bounded byte-buffer allocation.
- [x] Internal byte reader and bit reader with strict bounds checking.
- [x] Packet, frame, time-base, and rational-number models.
- [x] Unit tests and optional libFuzzer harness for the low-level readers.
- [x] Cross-platform CI acceptance on Ubuntu, Windows, and macOS (21/21 test executions passed on 2026-12-07).

See [M1 Core Primitives](M1_CORE_PRIMITIVES.md) for API, ownership, and validation rules.

## M2-A — Input stream foundation (source implementation delivered; CI review pending)

- [x] Memory input with owned-copy semantics.
- [x] Binary file input using UTF-8 paths.
- [x] Caller-supplied callback input for custom and future network-backed sources.
- [x] Explicit partial-read, EOF, WOULD_BLOCK, cancellation, and I/O-error semantics.
- [x] Absolute seek, tell, optional size, and unknown-length stream behavior.
- [x] C and C++ tests for boundaries, callback contracts, ownership, and malformed states.
- [ ] Cross-platform CI acceptance on Ubuntu, Windows, and macOS.

See [M2 Input Streams](M2_INPUT_STREAMS.md).

## M2-B — First container subset (not started)

- [ ] Select one initial container subset based on actual test media and application requirements.
- [ ] Record the selected specification, supported subset, and independent test-vector provenance.
- [ ] Define demuxer limits for nesting, sample counts, packet sizes, metadata sizes, and offset arithmetic.
- [ ] Add malformed/truncated-input tests and independent differential validation.
- [ ] Review licensing, source provenance, and relevant patent considerations before implementation.

## M3 — First codec implementation

- [ ] Select a codec only after format-demand, implementation-complexity, patent, and license reviews.
- [ ] Define a supported profile/level/bit-depth subset.
- [ ] Implement an independent software decoder for the approved subset.
- [ ] Validate output against independent reference vectors and conformance tests.

## M4 — Audio/video scheduling

- [ ] Audio and video clock model.
- [ ] Decode/presentation timestamp handling.
- [ ] Bounded queues, buffering, seek, pause, and end-of-stream behavior.
- [ ] Deterministic integration tests.

## M5 — Android adapter

- [ ] Use results from the separate CopyACGN Android playback experiment to finalize adapter requirements.
- [ ] Define Android NDK build and packaging.
- [ ] Define Surface/output and audio-buffer contracts.
- [ ] Verify lifecycle, background/foreground transitions, seek, and device compatibility.

## M6 — Other platforms and expansion

- [ ] iOS, desktop, and web-facing adapter feasibility studies.
- [ ] Additional containers, codecs, subtitles, and streaming protocols based on measured demand.
- [ ] Release/ABI compatibility policy and SDK packaging.

## Release rule

No milestone may be marked complete solely because the project compiles. Required tests, known limitations, dependency review, and supported-format documentation must be present.
