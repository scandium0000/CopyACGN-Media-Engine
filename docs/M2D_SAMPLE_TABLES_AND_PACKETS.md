# M2-D: ISO BMFF Sample Tables and Packet Boundaries

**Library version:** 0.6.0 (joint M2-C/M2-D delivery)

**C ABI version:** 2 (additive API; existing ABI values are unchanged)

**Status:** initial joint implementation passed GitHub Actions Run #23 on all three desktop platforms; current Data Reference and real-media hardening passes local Release and ASan/UBSan testing, with CI for the current revision pending

## Scope

M2-D extends the bounded M2-C parser through `trak/mdia/minf` and implements:

- `dinf`/`dref`: bounded Data Reference enumeration and association with each `stsd` entry. Only version-0 `url ` entries with flags `1` (self-contained) and no location payload are accepted. External URLs, URNs, other entry types, and unsupported FullBox versions return `CME_STATUS_UNSUPPORTED`; external data is never read as local `mdat` bytes.
- `stsd`: bounded Sample Description enumeration, entry FourCC, and `data_reference_index`. Generic SampleEntry size is checked; Video and Audio entries require their respective fixed prefixes.
- `stts`: decoding-time runs and per-sample duration.
- `ctts`: optional version 0 unsigned and version 1 signed composition offsets.
- `stsc`: strictly increasing first-chunk mappings, samples per chunk, and Sample Description references.
- `stsz`: uniform or per-sample sizes.
- `stco` and `co64`: 32-bit or 64-bit absolute chunk offsets.
- Sample-to-chunk expansion, absolute sample offsets, DTS/PTS calculation, and compressed Packet reads.

The parser validates that every generated Sample belongs to the declared tables, that each non-empty Chunk fits completely inside one actual `mdat` payload, and that offset and timestamp arithmetic cannot overflow. Sample counts from `stts`, optional `ctts`, `stsc`, and `stsz` must agree.

`stz2`, fragmented MP4, edit lists, codec configuration decoding, external Data Reference resolution, and `stss` keyframe mapping are not implemented. Packet timestamps describe the raw media timeline; they are not edit-list-adjusted presentation timestamps. No keyframe flag is inferred.

Tracks without `stbl` are exposed as empty Tracks. When `stbl` is present, `dinf` with exactly one `dref`, `stsd`, `stts`, `stsc`, `stsz`, and exactly one of `stco`/`co64` are required. `ctts` is optional. Every Sample Description's one-based Data Reference index must exist and select a validated self-contained entry. Empty tables are accepted when they consistently describe zero Samples.

## Public API

`include/cme/mp4_demux.h` adds:

- `cme_mp4_demux_open` and `cme_mp4_demux_destroy`
- `cme_mp4_demux_get_info` and `cme_mp4_demux_get_track`
- `cme_mp4_demux_get_sample_count` and `cme_mp4_demux_get_sample_info`
- `cme_mp4_demux_read_packet`

The Demux object owns parsed metadata and sample mappings but not Input. `cme_mp4_sample_info` exposes absolute offset, size, DTS, PTS, signed composition offset, duration, zero-based Chunk index, one-based Sample Description index, entry format, and Data Reference index.

Packet reads use the existing CME primitives:

- Compressed bytes are copied into a caller-owned bounded `cme_buffer`.
- `cme_packet.payload` borrows that Buffer.
- `stream_index` is the zero-based Track index.
- `time_base` is `1 / media_timescale`, normalized by `cme_rational_make`.
- PTS, DTS, and duration use media-timescale units.
- Packet flags are zero because `stss` is outside this milestone.

The caller must supply the same unmodified Input used at open. The implementation checks its current size and restores its cursor on success and failure. A failed read clears the destination Buffer and resets the output Packet. A small destination capacity returns `CME_STATUS_BUFFER_LIMIT_EXCEEDED` without partial Packet exposure.

## Independent resource limits

Null demux options select these defaults:

| Limit | Default |
|---|---:|
| Samples per Track | 1,000,000 |
| Samples across all Tracks | 2,000,000 |
| Chunks per Track | 1,000,000 |
| Chunks across all Tracks | 2,000,000 |
| Sample Descriptions per Track, also bounding Data References | 256 |
| `mdat` Boxes | 1,024 |
| Top-level Boxes | 100,000 |
| Packet size | 64 MiB |

M2-C Track, nesting, nested-Box, and metadata-byte limits also apply. Per-Track and aggregate Sample/Chunk limits are separate checks. Every table entry count is validated before allocation, and table payloads remain bounded by the metadata limit.

## Error semantics

Malformed table lengths, inconsistent counts, invalid Sample Description or Data Reference mappings, duplicate required tables, and media outside `mdat` return `CME_STATUS_BITSTREAM_ERROR`. Unsupported FullBox versions, external or non-`url ` Data References, and `stz2` return `CME_STATUS_UNSUPPORTED`. Configured resource violations return `CME_STATUS_BUFFER_LIMIT_EXCEEDED`; offset or timestamp overflow returns `CME_STATUS_OVERFLOW`. Query indices use `CME_STATUS_OUT_OF_RANGE`.

No exception is allowed to cross the C ABI. Allocation failure is reported as `CME_STATUS_OUT_OF_MEMORY`.

## Validation

Tests cover `stco` and `co64`, multiple Chunks, changing `stsc` runs, uniform and explicit Sample Sizes, unsigned and signed `ctts`, empty Tracks, actual Packet bytes and timing, invalid description sizes, missing and duplicate tables, inconsistent counts, invalid Chunk mappings, offsets outside `mdat`, arithmetic overflow, per-Track and aggregate limits, small output Buffers, changed Input size, and pure C11 API use. Data Reference cases cover multiple valid self-contained entries, missing `dinf`/`dref`, external URLs, `urn `, invalid indices, duplicate containers/tables, inconsistent entry counts, malformed payloads, unsupported versions, and resource limits. Both APIs also reject forged `moov` descriptors.

`cme.mp4_real_media` uses the independently generated vector documented in `tests/fixtures/README.md`. It decodes the checked-in Base64 fixture in memory, then checks two real Tracks and all nine Sample offsets, sizes, raw timestamps, durations, formats, and complete compressed Packet payloads against fixed FFprobe-derived expectations. The test itself has no FFmpeg dependency.

Current local Release and ASan/UBSan suites pass 16/16. The initial implementation passed GitHub Actions Run #23 with 15/15 on each desktop platform, but the current hardening revision has not yet undergone a new CI run. One generated vector is not broad conformance certification; additional independently sourced media and differential validation remain follow-up work.
