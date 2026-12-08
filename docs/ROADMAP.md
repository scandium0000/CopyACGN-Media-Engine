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

- [x] Copied-memory, UTF-8 file, and callback-backed Inputs.
- [x] Partial reads, EOF, WOULD_BLOCK, cancellation, seek/tell, and optional size semantics.
- [x] C and C++ boundary/ownership tests.
- [x] Cross-platform CI: 9/9 tests per platform (27/27 executions).

## M2-B — ISO BMFF first Box layer — accepted 2026-12-07

- [x] Enumerate top-level Boxes with 32-bit and 64-bit extended sizes.
- [x] Handle size-zero Boxes as extending to EOF.
- [x] Parse `ftyp` brand metadata.
- [x] Add limits and malformed/truncated-input tests.
- [x] Cross-platform CI: 11/11 tests per platform (33/33 executions).

## M2-C — Movie and Track metadata — accepted 2026-12-08

- [x] Parse `mvhd`, `tkhd`, `mdhd`, and `hdlr` versions 0 and 1.
- [x] Enumerate bounded Tracks with unique non-zero IDs.
- [x] Preserve 64-bit durations, raw 16.16 dimensions, packed language, flags, versions, and handler FourCC.
- [x] Enforce nested Box boundaries, duplicate-field rules, metadata resource limits, and cursor restoration.
- [x] Verify the supplied descriptor against an actual top-level `moov` in both Metadata and Demux opens, including forged-descriptor tests.
- [x] Add C++ and pure C11 normal, boundary, and malformed-input tests.
- [x] Initial joint implementation: GitHub Actions Run #23 passed Ubuntu, Windows, and macOS with 15/15 tests per platform.
- [x] Current hardening CI: Run #31 passed 16/16 on Ubuntu, Windows, and macOS (48/48 executions).

## M2-D — Sample Tables and Packet boundaries — accepted 2026-12-08

- [x] Parse `stsd`, `stts`, `ctts`, `stsc`, `stsz`, `stco`, and `co64`.
- [x] Parse `dinf`/`dref`; accept only validated local self-contained `url ` entries and reject external references explicitly.
- [x] Validate Sample/Chunk counts, Description and Data Reference indices, table lengths, offsets, and timestamp arithmetic.
- [x] Map Samples into actual `mdat` payload ranges.
- [x] Emit compressed Packets with raw-media-timeline PTS/DTS into bounded caller-owned Buffers.
- [x] Add per-Track and aggregate Sample/Chunk limits and pure C11 Packet tests.
- [x] Initial joint implementation: GitHub Actions Run #23 passed Ubuntu, Windows, and macOS with 15/15 tests per platform.
- [x] Current hardening revision: GitHub Actions Run #31 passed 16/16 on each of Ubuntu, Windows, and macOS (48/48 executions).
- [x] Current hardening CI: Run #31 passed 16/16 on Ubuntu, Windows, and macOS (48/48 executions).

## M2-E — Sample Description access — implementation prepared; CI pending

- [x] Preserve complete raw Sample Entry records from `stsd` in Demux-owned storage.
- [x] Expose one-based Sample Description count and metadata queries.
- [x] Expose bounded copying of full Sample Entry bytes into caller-owned Buffers.
- [x] Add C++ and pure C11 tests for metadata, raw bytes, one-based indexing, and buffer bounds.
- [ ] Run and review the current M2-E revision on Ubuntu, Windows, and macOS.
- [ ] Keep codec-specific child-box parsing and decoder configuration interpretation in codec-specific follow-up work.

## Near-term ISO BMFF hardening

- [x] Add an independently generated real MP4 vector with fixed FFprobe expectations, provenance, SHA-256, and complete Packet checks.
- [ ] Add more independently sourced real-world media vectors and broader differential validation.
- [ ] Design Edit List, `stss`, external Data Reference resolution, encryption, and Fragmented MP4 behavior in separate scoped stages.
- [ ] Evaluate additional fuzzing for nested metadata and Sample Tables.

## M3 — First codec implementation

- [ ] Select a codec after demand, complexity, license, and patent reviews.
- [ ] Define a narrow profile/level/bit-depth subset and conformance vectors.

## M4 — Audio/video scheduling

- [ ] Clock model, edit-aware PTS/DTS handling, bounded queues, seek/pause/EOS behavior.

## M5 — Android adapter

- [ ] Finalize adapter requirements from the separate CopyACGN playback experiment.
- [ ] Define NDK build, Surface/audio-buffer contracts, and lifecycle tests.

## M6 — Other platforms and expansion

- [ ] Evaluate additional containers, codecs, subtitles, and streaming protocols from measured demand.

## Release rule

Compilation alone never completes a milestone. Required tests, known limitations, dependency review, supported-format documentation, and actual cross-platform CI results must be present. Local test success must not be reported as GitHub CI acceptance.
