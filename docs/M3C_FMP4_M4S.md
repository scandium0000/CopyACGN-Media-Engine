# M3-C — Fragmented MP4 / M4S Foundation

## Release scope

- CME library version: `0.10.0`
- C ABI version: `2` (additive API only)
- Public API: `include/cme/mp4_fragment.h`
- New implementation: `src/mp4_fragment.cpp`
- Runtime dependencies: none added
- Acceptance status: accepted 2026-12-08 after 22/22 tests per platform (66/66 executions)

M3-C adds a bounded, clear-media fMP4 demux path. It is deliberately separate from the ordinary MP4 Sample Table parser in M2-D. Initialization metadata and per-fragment sample runs are parsed into owned metadata; compressed sample bytes are read on demand into caller-owned `cme_buffer` objects.

## Initialization segment

`cme_mp4_fragment_init_open` accepts one ISO BMFF initialization segment with:

1. One `ftyp` preceding one `moov`.
2. An `iso6`-or-newer compatible brand.
3. A `moov` containing `mvhd`, one or more `trak` Boxes, and one `mvex` after the final `trak`.
4. Each Track containing `tkhd`, `mdia/mdhd`, `mdia/hdlr`, `minf/dinf/dref`, and an empty fragmented-media Sample Table.
5. One `trex` for every Track, with a non-zero valid default Sample Description index.

The `stts`, `stsc`, `stsz`, and exactly one of `stco`/`co64` must describe zero samples. Optional `ctts` and `stss` tables, when present, must also be empty. `stsd` must contain at least one Sample Entry. Each Sample Entry's `data_reference_index` must refer to an existing `dref` entry, and this implementation accepts only version-0 self-contained `url ` entries (FullBox flags `1`). External data references and encrypted Sample Entries are rejected.

Track ID, handler FourCC, media timescale, Sample Description count, and `trex` defaults are retained. The API does not parse codec-specific configuration payloads; M2-E's raw Sample Entry API and future M4 codec parsers remain separate.

Edit Lists (`edts/elst`) are not interpreted and cause `CME_STATUS_UNSUPPORTED`. In particular, timestamps exposed by M3-C remain on the media timescale and are not edit-list-adjusted movie presentation timestamps.

## Media segment

`cme_mp4_fragment_open` accepts one media segment containing an optional leading `styp`, exactly one `moof`, and one or more following `mdat` Boxes. Known ancillary top-level Boxes (`sidx`, `emsg`, `prft`, `free`, and `skip`) are ignored. Unknown top-level Boxes are rejected rather than silently treated as media.

The `moof` must contain one `mfhd` and at least one `traf`. Each `traf` requires exactly one `tfhd`, exactly one `tfdt`, and at least one `trun`. The `tfhd.track_ID` must match a Track in the supplied initialization state; a Track may appear only once in a Movie Fragment.

### Addressing and defaults

The supported addressing mode follows movie-fragment-relative addressing:

- The first `trun` in each `traf` must set `data_offset_present`.
- `base_data_offset_present` is rejected. Explicit absolute base offsets are outside this HLS-oriented subset.
- With multiple `traf` Boxes, every `tfhd` must set `default-base-is-moof`.
- A single-`traf` fragment may omit `default-base-is-moof`; its base is still the enclosing `moof` start, as allowed by the single-track relative-addressing form.
- `trun.data_offset` is a signed 32-bit offset relative to the `moof` base. A later `trun` without `data_offset_present` continues immediately after the previous run's data.

Per-sample duration, size, and flags are taken from `trun` when present, otherwise from `tfhd`, otherwise from `trex`. The Sample Description index comes from `tfhd` when present, otherwise `trex`. `first_sample_flags` applies only to the first sample in that run and cannot coexist with per-sample `sample_flags` in the same `trun`.

`tfdt` version 0 and version 1 are supported. `trun` versions 0 and 1 are supported; composition offsets are unsigned for version 0 and signed for version 1. DTS advances by each resolved sample duration. PTS is checked `DTS + composition_time_offset`. Every timestamp must fit the common signed 64-bit Packet timestamp model.

### Sample data mapping

Every resolved sample range must be fully contained in one `mdat` payload range. Ranges may not overflow, overlap, or escape the media segment. A sample is never allowed to straddle two `mdat` Boxes. The parser supports multiple `mdat` Boxes and multiple `trun` runs, including `trun`-to-`trun` continuation offsets.

`cme_mp4_fragment_read_packet` copies one compressed sample to a caller-owned bounded Buffer and fills the existing `cme_packet` model:

- `time_base` is `1 / media_timescale`.
- PTS, DTS, and duration use the Track's media-timescale units.
- `stream_index` is the zero-based Track index from the supplied initialization segment.
- For `vide` Tracks only, `CME_PACKET_FLAG_KEY_FRAME` is set when the resolved ISO sample flags mark the sample as not a non-sync sample. Audio and other non-video Tracks do not receive the keyframe flag.
- `payload` borrows the caller-owned destination Buffer.

Packet reads check the Input size and restore the original Input cursor. The Fragment object owns parsed offsets and timing metadata, not Input or sample bytes.

## Resource and error behavior

Default limits:

| Limit | Default |
|---|---:|
| Tracks in initialization | 256 |
| Track Fragments per media segment | 256 |
| Samples per Track Fragment | 1,000,000 |
| Samples per media segment | 2,000,000 |
| Top-level / nested Boxes | 100,000 each |
| Initialization segment bytes | 64 MiB |
| Media segment bytes | 256 MiB |
| Individual sample bytes | 64 MiB |

The parser currently reads the complete bounded initialization or media segment into temporary memory while validating it. Sample data is not retained in the Fragment object; `read_packet` reads the requested range again from the caller's Input. The Input must therefore be seekable, have a known size, and remain unmodified between open and reads.

Malformed Box sizes, duplicate required Boxes, invalid FullBox fields, missing `tfdt`, bad track mappings, unresolved defaults, invalid Sample Description indices, arithmetic overflow, overlapping sample ranges, and samples outside `mdat` return explicit errors. Unsupported features return `CME_STATUS_UNSUPPORTED`. Resource-limit violations return `CME_STATUS_BUFFER_LIMIT_EXCEEDED`. C++ exceptions do not cross the C ABI.

## Explicit limitations

- One `moof` per call; callers pass the matching initialization state explicitly for each media segment. The HLS `EXT-X-MAP` binding belongs to M3-D.
- Seekable, known-size Inputs only. Live/non-seekable fMP4 delivery is deferred.
- Edit Lists, decode-time continuity checking across successive segments, `sidx` indexing, random-access indexing (`mfra/tfra`), and arbitrary auxiliary/unknown top-level Boxes are not implemented.
- Absolute `tfhd.base_data_offset`, external data references, encrypted Sample Entries, and encryption auxiliary Boxes (`senc`, `saiz`, `saio`, `sgpd`, `sbgp`) are unsupported.
- The parser does not interpret codec configuration, decode media, infer access units, perform clock recovery, schedule playback, fetch HLS resources, decrypt, or implement DRM.
- This is an initial ISO BMFF byte-stream subset, not a claim of complete ISO/IEC 14496-12 or CMAF conformance.

## Test coverage

The C++ tests construct deterministic initialization/media segments and cover brand/Track/`trex` parsing, self-contained `dref` validation, Sample Description reference bounds, `tfhd`/`tfdt`/`trun` parsing, signed composition offsets, default inheritance, multiple runs, multiple `mdat` Boxes, multiple Tracks/`traf` Boxes, Sample-to-`mdat` mapping, packet bytes and timing, cursor restoration, truncation, invalid track/description mapping, unsupported explicit base offsets, and configured size limits. A separate C11 test verifies the public ABI header and invalid-handle behavior.

Compilation and local isolated tests do not constitute repository CI acceptance. This milestone is accepted only after the current tree passes all CTest targets on Ubuntu, Windows, and macOS.

## References

- [W3C ISO BMFF Byte Stream Format, 09 November 2026](https://www.w3.org/TR/2026/NOTE-mse-byte-stream-format-isobmff-20261109/), especially §§3–4 for initialization/media segment structure and movie-fragment-relative addressing.
- [RFC 8216 — HTTP Live Streaming](https://www.rfc-editor.org/rfc/rfc8216), §3.3 for fragmented MP4 media segments and initialization sections.
- [ISO/IEC 14496-12 — ISO Base Media File Format](https://www.iso.org/standard/85596.html), including `mvex/trex`, `tfhd`, `tfdt`, and `trun` structures.
