# M2-E: ISO BMFF Sample Description Access

**Library version:** 0.7.0
**C ABI version:** 2 (additive API; existing structures and numeric values remain unchanged)
**Status:** implementation prepared; current three-platform CI acceptance is pending

## Purpose

M2-D already parses `stsd` and uses each Sample Description's FourCC and Data Reference index while expanding Samples. However, the public API previously exposed only the resulting Sample metadata. A decoder therefore could not obtain the complete Sample Entry or its codec-specific child Boxes from the Demux object.

M2-E retains each complete Sample Entry and exposes it through read-only C ABI functions. This is a data-access layer, not a codec parser or decoder.

## Public API

`include/cme/mp4_demux.h` adds:

- `cme_mp4_demux_get_sample_description_count`
- `cme_mp4_demux_get_sample_description_info`
- `cme_mp4_demux_read_sample_description`
- `cme_mp4_sample_description_info`

Description indices are **one-based**, matching ISO BMFF `stsd` and `stsc` semantics. The metadata result contains the Sample Entry FourCC, its one-based `data_reference_index`, and its complete encoded size.

The read function copies the complete Sample Entry into a caller-owned `cme_buffer`. The returned bytes begin with the Sample Entry's 32-bit size and 4-byte type, followed by the remaining Sample Entry payload, including any codec-specific child Boxes.

## Validation and resource limits

- The entry's declared size is checked against the remaining `stsd` payload before it is retained.
- The minimum header and `data_reference_index` field are validated by the existing `stsd` parser.
- Existing `max_sample_descriptions` and `max_metadata_bytes` limits bound description count and source data size.
- Retained bytes are owned by the Demux object; no reference to the original Input is kept.
- Every read is bounded by the caller's `cme_buffer` maximum capacity. On failure, the destination Buffer is cleared.
- Invalid Track or one-based Description indices return `CME_STATUS_OUT_OF_RANGE`; output metadata is zeroed on failure.

## Explicit scope boundary

M2-E returns codec-specific child Boxes as raw bytes. It does **not** yet parse or interpret `avcC`, `hvcC`, `av1C`, `esds`, `dOps`, codec profiles, levels, bit depths, channel layouts, or decoder-specific configuration syntax. Those parsers belong in codec-specific work after the desired decoder profile and its licensing/patent review have been selected.

No codec decoder, external runtime dependency, platform decoder adapter, audio resampler, or video renderer is added by M2-E.

## Tests

The existing C++ Demux test suite verifies that complete Sample Entry bytes survive after the source Input has been destroyed, checks the returned size/type/Data Reference fields, verifies the one-based index convention, and confirms that insufficient destination capacity and invalid indices leave outputs empty. The pure C11 Demux test calls the new public functions to verify ABI usability from C.

The full repository CI must pass on Ubuntu, Windows, and macOS before this milestone is accepted.
