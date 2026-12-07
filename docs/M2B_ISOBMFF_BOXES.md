# M2-B: ISO BMFF top-level Box parser

**Library version:** 0.4.0
**C ABI version:** 2 (additive API; existing ABI values are unchanged)

## Scope

This milestone adds an initial ISO Base Media File Format (ISOBMFF) Box layer, commonly used by MP4. It is not yet a full demuxer.

Supported:
- Top-level Box enumeration.
- 32-bit `size` headers and 64-bit extended-size headers (`size == 1`).
- `size == 0`, interpreted as the remainder of the known-size input; such a Box is necessarily final.
- `ftyp` major brand, minor version, and compatible-brand metadata.
- Configurable maximum top-level Box count and maximum individual Box size.

Not supported yet:
- Nested Box traversal, `moov`/track/sample-table parsing, `mdat` sample mapping, fragmented MP4 (`moof`/`traf`), edit lists, encryption, codec configuration, or packet emission.
- Unknown-length or non-seekable input. `cme_mp4_open` returns `CME_STATUS_UNSUPPORTED` unless input supports seek, tell, and known size.
- Decoding or playback.

## Ownership and cursor contract

The parser borrows `cme_input`; it never destroys it. The caller must keep the input alive and must not read, seek, query, or otherwise move its cursor independently until the parser is destroyed. The parser uses absolute seeks internally. Destroying the parser does not destroy the input.

## Box validation

For each Box, the parser validates:
1. At least 8 bytes remain for the base header.
2. Extended-size Boxes have all 16 header bytes available.
3. Declared size is at least the applicable header size.
4. Declared size does not exceed the configured per-Box limit.
5. Declared size does not exceed remaining input bytes.
6. End-offset addition is checked for overflow.
7. A size-zero Box consumes the remainder of the file and prevents further Box enumeration.
8. The configured top-level Box count is not exceeded.

At most one `ftyp` Box is accepted. Its payload must contain the 8-byte major-brand/minor-version prefix followed by a whole number of 4-byte compatible brands. Payloads above 64 KiB are rejected. Up to 32 compatible brands are retained in the public result; any additional complete entries are validated but not stored.

## API

`include/cme/mp4.h` defines `cme_mp4_open`, `cme_mp4_next_box`, `cme_mp4_rewind`, `cme_mp4_get_file_type`, and `cme_mp4_destroy`. The options struct is size-versioned. A null options pointer selects conservative defaults (100,000 top-level Boxes; 1 TiB maximum Box size).

`CME_STATUS_END_OF_STREAM` indicates clean exhaustion. Malformed/truncated structure returns `CME_STATUS_BITSTREAM_ERROR`; configured limits return `CME_STATUS_BUFFER_LIMIT_EXCEEDED`; unsupported input capabilities return `CME_STATUS_UNSUPPORTED`.

## Validation

The test suite covers ordinary and extended headers, size-zero-to-EOF, `ftyp` extraction, enumeration, rewind, malformed/truncated headers, and configured size limits. Independent real-world MP4 test vectors and differential parser validation remain a follow-up task before declaring broader MP4 support.
