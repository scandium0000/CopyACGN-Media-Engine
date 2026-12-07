# CME Roadmap

A milestone is complete only after implementation, tests, documentation, and CI review.

## M0 — Repository and build foundation — complete
- [x] Independent project identity and Apache-2.0 license.
- [x] C++20 CMake shared-library skeleton and desktop CI.

## M1 — Core primitives — accepted 2026-12-07
- [x] Error/status model, thread-local diagnostics, checked arithmetic, bounded buffers.
- [x] Rational/timestamp, Packet/Frame descriptors, byte and bit readers.
- [x] Cross-platform CI: 7/7 tests per platform (21/21 executions).

## M2-A — Input stream foundation — accepted 2026-12-07
- [x] Copied-memory, UTF-8 file, and callback-backed inputs.
- [x] Partial reads, EOF, WOULD_BLOCK, cancellation, seek/tell, and optional size semantics.
- [x] C and C++ boundary/ownership tests.
- [x] Cross-platform CI: 9/9 tests per platform (27/27 executions).

## M2-B — ISO BMFF first Box layer — implementation delivered; CI pending
- [x] Select ISO BMFF/MP4 as the first container family.
- [x] Enumerate top-level Boxes with 32-bit and 64-bit extended sizes.
- [x] Handle size-zero Boxes as extending to EOF.
- [x] Parse `ftyp` brand metadata.
- [x] Add limits and malformed/truncated-input tests.
- [ ] Cross-platform CI acceptance.
- [ ] Parse `moov` hierarchy and bounded track metadata.
- [ ] Parse sample tables and expose compressed packet boundaries.
- [ ] Add independent media vectors and differential validation.

## M3 — First codec implementation
- [ ] Select a codec after demand, complexity, license, and patent reviews.
- [ ] Define a narrow profile/level/bit-depth subset and conformance vectors.

## M4 — Audio/video scheduling
- [ ] Clock model, PTS/DTS handling, bounded queues, seek/pause/EOS behavior.

## M5 — Android adapter
- [ ] Finalize adapter requirements from the separate CopyACGN playback experiment.
- [ ] Define NDK build, Surface/audio-buffer contracts, and lifecycle tests.

## M6 — Other platforms and expansion
- [ ] Evaluate additional containers, codecs, subtitles, and streaming protocols from measured demand.

## Release rule

Compilation alone never completes a milestone. Required tests, known limitations, dependency review, and supported-format documentation must be present.
