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
- [x] Current hardening CI: Run #31 passed 16/16 on Ubuntu, Windows, and macOS (48/48 executions).

## M2-E — Sample Description access — accepted 2026-12-08

- [x] Preserve complete raw Sample Entry records from `stsd` in Demux-owned storage.
- [x] Expose one-based Sample Description count and metadata queries.
- [x] Expose bounded copying of full Sample Entry bytes into caller-owned Buffers.
- [x] Add C++ and pure C11 tests for metadata, raw bytes, one-based indexing, and buffer bounds.
- [x] Cross-platform CI: Run #39 passed 16/16 tests per platform (48/48 executions).
- [ ] Keep codec-specific child-box parsing and decoder configuration interpretation in codec-specific follow-up work.

## Near-term ISO BMFF hardening

- [x] Add an independently generated real MP4 vector with fixed FFprobe expectations, provenance, SHA-256, and complete Packet checks.
- [ ] Add more independently sourced real-world media vectors and broader differential validation.
- [ ] Design Edit List, `stss`, external Data Reference resolution, encryption, and Fragmented MP4 behavior in separate scoped stages.
- [ ] Evaluate additional fuzzing for nested metadata and Sample Tables.

## M3-A — MPEG-TS Packet and PSI foundation — accepted 2026-12-08

- [x] 188-byte TS packet synchronization and header parsing.
- [x] Adaptation-field bounds, PCR extraction, discontinuity and random-access flags.
- [x] PAT/PMT PSI section assembly, pointer-field handling, MPEG-2 CRC validation.
- [x] Program, PMT PID, PCR PID, elementary PID, and raw stream-type enumeration.
- [x] Per-PID continuity-counter diagnostics.
- [x] Bounded packet payload extraction through the shared Input/Buffer APIs.
- [x] C++ and pure C11 API tests.
- [x] GitHub Actions Run #47 passed 18/18 tests on Ubuntu, Windows, and macOS (54/54 executions).

## M3-B — PES assembly and timestamp-aware Packet output — accepted 2026-12-08

- [x] Assemble PES payloads across TS packets, with bounded memory, PID filtering, continuity checks, and explicit discontinuity handling.
- [x] Parse PES headers and PTS/DTS, validating marker bits and preserving the raw 33-bit 90 kHz values. Rollover unwrapping is deferred.
- [x] Expose assembled elementary-stream bytes through the common `cme_packet` model with time base `1/90000` and explicit unknown timestamps/duration.
- [x] Preserve PMT stream ordering for `stream_index`; unknown/unmapped PIDs use a dedicated sentinel. Unknown stream types remain raw and are not guessed into codecs.
- [x] Add C++ and pure C11 tests for PES parsing, assembly, timestamps, bounds, and malformed inputs.
- [x] Apply workflow Run #1 passed 20/20 CTest targets on Ubuntu, Windows, and macOS (60/60 executions).

## M3-C — Fragmented MP4 / M4S — accepted 2026-12-08

- [x] Parse `iso6`-or-newer initialization segments with `ftyp`, `moov`, Track metadata, empty Sample Tables, `mvex`, and one `trex` per Track.
- [x] Bind each media-fragment parse to an explicitly supplied initialization state and validate `track_ID` / Sample Description mappings.
- [x] Parse optional `styp`, one `moof`, `mfhd`, one or more `traf`, `tfhd`, mandatory `tfdt`, `trun`, and one or more following `mdat` Boxes.
- [x] Resolve multi-run sample offsets, DTS/PTS, durations, sizes, flags, and defaults (`trun` → `tfhd` → `trex`) with checked arithmetic and configurable limits.
- [x] Enforce movie-fragment-relative addressing, local self-contained references, clear Sample Entries, complete sample-to-`mdat` mapping, and non-overlapping data ranges.
- [x] Test multiple Tracks/`traf` Boxes, multiple `trun` runs, multiple `mdat` Boxes, default inheritance, signed composition offsets, packet reads, cursor restoration, truncation, and malformed offsets.
- [x] Apply workflow completed 22/22 CTest targets on Ubuntu, Windows, and macOS (66/66 executions).

## M3-D — HLS playlist and segment scheduler

- [ ] Parse Master and Media Playlists, including variant and rendition relationships.
- [ ] Parse media sequence, discontinuity sequence, target duration, `EXTINF`, byte ranges, and end-list/live semantics.
- [ ] Parse `EXT-X-MAP` and bind each fMP4 media segment to the correct initialization segment.
- [ ] Route `.ts` and fMP4 segments to their respective demuxers through a common packet interface.
- [ ] Define bounded download/append queues and clean discontinuity/seek behavior.
- [ ] Treat encryption and DRM as separately scoped work; never imply decryption support from playlist parsing.

## M4 — Codec configuration and bitstream parsing

- [ ] Build a common Codec Parameters model.
- [ ] Parse AVC/HEVC/AV1 and AAC/FLAC configuration records independently.
- [ ] Record Profile, Level, Tier, bit depth, chroma format, channel layout, and codec extradata.
- [ ] Establish licensed/provenance-reviewed conformance vectors before claiming format support.

## M5 — Software and hardware decode/encode backends

- [ ] Add independent decode and encode capability matrices.
- [ ] Add software decoder implementations by codec/profile subset.
- [ ] Add platform hardware acceleration adapters without coupling them to demuxers.
- [ ] Verify output against independent reference decoders and conformance vectors.

## M6 — Subtitle, timeline, and output systems

- [ ] SRT, ASS/SSA, and WebVTT parsers and cue models.
- [ ] ASS style/layout/rendering subsystem.
- [ ] Audio/video clocks, timestamp normalization, bounded queues, seek/pause/EOS.
- [ ] Android output adapters and later desktop platform adapters.

## Release rule

Compilation alone never completes a milestone. Required tests, known limitations, dependency review, supported-format documentation, and actual cross-platform CI results must be present. Local test success must not be reported as GitHub CI acceptance.
