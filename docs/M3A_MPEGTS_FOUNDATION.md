# M3-A — MPEG-TS Packet and PSI Foundation

## Release scope

- CME library version: `0.8.0`
- C ABI version: `2` (additive API only)
- Public header: `include/cme/mpegts.h`
- Implementation: `src/mpegts.cpp`
- Runtime dependencies: none added
- Status: accepted 2026-12-08; GitHub Actions Run #47 passed 18/18 tests on Ubuntu, Windows, and macOS (54/54 executions)

M3-A adds an initial, bounded MPEG-2 Transport Stream reader. It is the first container path for HLS `.ts` media segments. It parses TS packets and PSI metadata but does not itself decode elementary streams.

## Implemented

1. Detect a stable 188-byte packet cadence. A leading prefix of up to 187 bytes is accepted only when packet alignment remains exact and repeated sync bytes validate. The aligned body must end on a packet boundary.
2. Parse the 4-byte TS header: TEI, PUSI, priority, PID, scrambling control, adaptation-field control, and continuity counter.
3. Validate adaptation-field boundaries and the optional PCR/OPCR, splice countdown, private-data, and extension lengths. Expose discontinuity/random-access flags and PCR values.
4. Reassemble PAT and PMT PSI sections across packet boundaries, including `pointer_field` handling and multiple sections in a packet.
5. Validate PAT/PMT section sizes, reserved bits, section numbering, descriptor-loop bounds, and MPEG-2 CRC-32.
6. Enumerate programs, PMT PIDs, PCR PIDs, elementary PIDs, and raw `stream_type` values.
7. Detect payload continuity-counter gaps per PID. An adaptation-field discontinuity indicator resets the counter baseline. Same-counter duplicates are accepted only when packet bytes match, excluding PCR/OPCR bytes as permitted for duplicate packets.
8. Copy a selected TS packet payload into a caller-owned bounded `cme_buffer` while restoring the Input cursor.

## Public API and ownership

`cme_mpegts_open` scans the full input once and owns only parsed metadata and diagnostics. It borrows the Input during the call, restoring the original cursor on success and failure. The Input must support `seek`, `tell`, and a known size.

`cme_mpegts_read_packet` requires the same unmodified Input used at open. It reads one indexed packet, restores the Input cursor, returns a packet descriptor, and copies payload bytes into the caller's buffer. The parser never owns or destroys Input or the output buffer.

Program and stream indexes are zero-based. `program_number`, `pmt_pid`, `pcr_pid`, `elementary_pid`, and `stream_type` preserve their transport-stream values. The parser does not infer a codec name from `stream_type` or descriptors in this milestone.

## Explicit limitations

- Supports 188-byte MPEG-TS packets only. 192-byte M2TS and 204-byte Reed-Solomon packet forms are not supported.
- Requires a seekable Input with a known size; live/non-seekable streaming is deferred.
- M3-A alone does not parse PES headers, assemble PES payloads, or interpret PTS/DTS. These are added by M3-B.
- Does not retain or interpret descriptors; PMT descriptors are bounds-checked and skipped.
- Scrambled PSI is not interpreted. Conditional access, decryption, and DRM are out of scope.
- Does not parse HLS playlists or fetch segment resources.
- Does not parse `.m4s`/fragmented MP4. That is a separate M3-C deliverable.

## Resource defaults

- Maximum packets: 16,777,216
- Maximum programs: 256
- Maximum streams per program: 256
- Maximum total streams: 4,096
- Maximum PSI section size: 1,024 bytes

Callers can reduce or raise the configurable limits within hard caps: 67,108,864 packets, 65,535 programs, 8,191 streams per program, and 1,048,576 total streams. PSI sections remain capped at 1,024 bytes.

## Test coverage and acceptance

The C++ tests cover PAT/PMT parsing, section CRC verification, stream enumeration, payload extraction, PCR/adaptation-only structure, continuity gaps, leading-prefix synchronization, cursor restoration, bounds, and malformed packet rejection. A separate C11 test exercises the public ABI. GitHub Actions Run #47 passed 18/18 CTest targets on Ubuntu, Windows, and macOS (54/54 executions).

## M4S/fMP4 integration plan

The `.m4s` extension is commonly used for fragmented ISO BMFF media segments, but the extension alone is not sufficient proof of the file structure. CME will validate the boxes and the associated HLS initialization section.

Planned M3-C behavior:

- Initialization segment: parse `ftyp` and `moov`, require/validate `mvex` and track defaults (`trex`), and reuse M2-E Sample Entry access for codec parameters.
- Media segment: parse optional `styp`, `moof`, `traf`, `tfhd`, `tfdt`, `trun`, and one or more `mdat` boxes.
- Resolve sample sizes, durations, flags, composition offsets, and data offsets using checked arithmetic and strict resource caps.
- Require the HLS/fMP4 constraints: a `tfdt` in each `traf`, movie-fragment-relative addressing, no external data references, and every referenced sample fully contained in media data.
- Keep initialization-segment state separate from each media-fragment parse. A media fragment without its applicable initialization state must not be presented as independently decodable.

Relevant specifications:

- [RFC 8216 — HTTP Live Streaming, §3.3 and §4.3.2.5](https://www.rfc-editor.org/rfc/rfc8216)
- [W3C ISO BMFF Byte Stream Format](https://www.w3.org/TR/mse-byte-stream-format-isobmff/)
- [ITU-T H.222.0 / ISO/IEC 13818-1](https://www.itu.int/rec/T-REC-H.222.0)
