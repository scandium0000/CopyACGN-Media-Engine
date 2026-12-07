# M2-C: ISO BMFF Movie and Track Metadata

**Library version:** 0.6.0 (joint M2-C/M2-D delivery)

**C ABI version:** 2 (additive API; existing ABI values are unchanged)

**Status:** initial joint implementation passed GitHub Actions Run #23 on all three desktop platforms; current `moov`-verification hardening passes local Release and ASan/UBSan testing, with CI for the current revision pending

No standalone 0.5.0 package was produced. The M2-C API is first delivered together with M2-D in library version 0.6.0.

## Scope

M2-C scans the actual top-level input structure, requires the caller's descriptor to match the complete header, size, payload, and position of a real top-level `moov`, and then descends into the Movie and Track metadata hierarchy:

- `mvhd`: version, flags, movie timescale, and 32-bit or 64-bit duration.
- `trak`: bounded enumeration with non-zero, Movie-unique Track IDs.
- `tkhd`: version, flags, Track ID, Movie duration, and raw 16.16 width/height.
- `mdhd`: version, media timescale, media duration, packed ISO-639-2/T language, and reserved-field validation.
- `hdlr`: raw handler FourCC. `vide` and `soun` are recognized by clients; other values are preserved rather than rejected.

Version 0 and version 1 are supported for `mvhd`, `tkhd`, and `mdhd`. Unknown FullBox versions return `CME_STATUS_UNSUPPORTED`. A zero movie or media timescale is malformed. Duration values remain `uint64_t` and are never truncated to 32 bits.

This layer does not require or parse `stbl`, Sample Tables, codec configuration, fragments, edit lists, or media packets.

## Public API

`include/cme/mp4_metadata.h` adds:

- `cme_mp4_movie_open`
- `cme_mp4_movie_destroy`
- `cme_mp4_movie_get_info`
- `cme_mp4_movie_get_track`

`cme_mp4_movie` is opaque and independently owns all parsed results. Query functions are read-only, clear their output structures on failure, and return `CME_STATUS_OUT_OF_RANGE` for an invalid Track index.

The metadata options structure is size-versioned. Null options select these defaults:

| Limit | Default | Meaning |
|---|---:|---|
| `max_tracks` | 256 | Direct `trak` children in `moov` |
| `max_nesting_depth` | 4 | Recognized container descent; `moov` is depth zero and leaves do not consume depth |
| `max_nested_boxes` | 100,000 | All visited child Boxes, including unknown Boxes |
| `max_metadata_bytes` | 64 MiB | Maximum `moov` payload and individual in-memory table payload |

All three resource dimensions are independently enforced. No allocation is reserved solely from a caller-provided maximum Track count.

## Box and field validation

Every child Box, including an unknown Box, is validated before it is skipped or parsed:

1. The ordinary or extended header is complete.
2. Declared size is at least the header size.
3. End-offset addition is checked for overflow.
4. The complete Box remains within its parent and the known input length.
5. A size-zero child extends only to its parent end and is therefore the final child.

Exactly one direct `mvhd` is required. Each Track requires exactly one `tkhd`, one `mdhd`, and one `hdlr`; missing or duplicate required fields return `CME_STATUS_BITSTREAM_ERROR`. Fixed metadata prefixes must be complete, while unparsed trailing bytes within a valid Box are ignored.

## Ownership and cursor contract

Input must support seek, tell, and a known size. Input is borrowed only during `cme_mp4_movie_open`; the Movie does not destroy it and does not retain a handle to it. After a successful open, the caller may reposition or destroy Input without affecting metadata queries.

If the descriptor came from `cme_mp4_parser`, destroy that top-level parser before calling `cme_mp4_movie_open`, because the M2-B parser exclusively borrows Input while it exists.

Open saves the original cursor and restores it on success and failure. Restoration failure overrides the parse result with `CME_STATUS_IO_ERROR`. No other cursor operation on the same Input may run concurrently with open.

## Validation

The C++ and pure C11 tests cover both FullBox versions, multiple Video/Audio/unknown-handler Tracks, large durations, fixed-point dimensions, packed language, unknown Boxes, missing and duplicate fields, invalid Track IDs, zero timescales, reserved fields, truncation, invalid sizes, parent overrun, arithmetic overflow, every metadata resource limit, invalid descriptors, forged descriptors naming a non-`moov` or nested Box, query failures, unavailable Input capabilities, and cursor-restoration failure. The real-media test also opens an independently generated two-Track MP4 through the public Metadata API.

Local Release and ASan/UBSan validation pass 16/16 for the current tree. GitHub Actions Run #23 passed 15/15 on each of Ubuntu, Windows, and macOS for the initial joint implementation; that result does not cover the current hardening revision, whose CI run is pending.
