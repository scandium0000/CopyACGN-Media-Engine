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
- [x] Unit tests and an optional libFuzzer harness for the low-level readers.
- [ ] Pass the updated cross-platform CI run and complete an extended fuzzing session.

See [M1 Core Primitives](M1_CORE_PRIMITIVES.md) for API, ownership, and validation rules. The implementation is delivered for review; M1 is not considered accepted until the final item is complete.

## M2 — Input and first container subset

- [ ] Memory and file input abstractions.
- [ ] Seek/read contract and cancellation model.
- [ ] Select one initial container subset based on real test media.
- [ ] Add malformed-input tests and independent test-vector provenance.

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
