# M3-B — PES Assembly and Timestamp Parsing

## Release scope

- CME library version: `0.9.0`
- C ABI version: `2` (additive API only)
- Public API: `include/cme/mpegts.h`
- New implementation: `src/mpegts_pes.cpp`
- Runtime dependencies: none added
- Acceptance status: implementation and test suite prepared; cross-platform CI review pending

## Implemented behavior

### PES header parser

`cme_mpegts_parse_pes_header` accepts a byte range beginning at a PES packet start. It validates the `00 00 01` prefix, stream ID, packet length, optional-header marker bits, `PTS_DTS_flags`, optional-field bounds, and `0xFF` stuffing. It recognizes stream IDs that do not carry the normal optional PES header (`program_stream_map`, `padding_stream`, `private_stream_2`, ECM, EMM, DSM-CC, H.222.1 type E, and `program_stream_directory`).

PTS and DTS are decoded from their three-field 33-bit representation. The parser checks the required prefix nibble and all three marker bits. `PTS_DTS_flags == 01` is rejected. PTS-only and PTS+DTS forms are supported. The parser also bounds-checks ESCR, ES_rate, trick-mode, additional-copy-info, CRC, and PES-extension fields when their flags are present.

A short header returns `CME_STATUS_WOULD_BLOCK` without a diagnostic. Malformed syntax returns `CME_STATUS_BITSTREAM_ERROR`. The parser does not decode or alter elementary-stream payload bytes.

### PES assembly from MPEG-TS

`cme_mpegts_read_pes` requires `first_packet_index` to reference a TS packet with payload and `payload_unit_start_indicator` set. That packet selects the PID. The implementation then reads payload-bearing packets for that PID, skips packets for other PIDs, enforces continuity/transport integrity, and accumulates the PES under the caller-provided destination capacity.

For a non-zero `PES_packet_length`, the exact byte count determines the PES boundary. Any remaining TS payload bytes after that boundary must be `0xFF` stuffing; arbitrary trailing bytes are rejected rather than silently discarded. For `PES_packet_length == 0`, the next payload-unit start on the same PID terminates the current PES; end-of-input terminates the final PES in the supplied file. The next unconsumed TS packet index is returned. Byte-equivalent duplicate TS payload packets are skipped rather than appended twice.

H.222.0 constrains zero-length PES packets in Transport Streams to video elementary-stream payloads. This codec-agnostic layer uses the next same-PID start/EOF as the structural boundary, but does not classify every standardized or private PMT `stream_type` to enforce that semantic restriction. Callers must not treat acceptance of a zero-length PES as proof that the mapped stream type permits it.

Only elementary-stream bytes after the PES header are copied to the caller's `cme_buffer`. On failure the output buffer and output packet are cleared. Calls preserve the Input cursor by using the M3-A indexed packet reader.

### Common Packet output

On success, the API also fills the existing container-independent `cme_packet` descriptor:

- `payload` borrows the caller-owned destination buffer.
- `time_base` is `1/90000`.
- PTS/DTS carry raw 33-bit ticks where present; otherwise the timestamp is unknown.
- Duration remains unknown; it is not guessed from neighboring PES packets.
- `stream_index` is the flattened zero-based order of streams enumerated from PAT/PMT. If the PID is not mapped by PMT, `CME_MPEGTS_STREAM_INDEX_UNKNOWN` is used.
- Packet flags remain zero; keyframe status is not inferred.

Unknown PMT `stream_type` values remain exposed unchanged through the existing MPEG-TS stream query API. This milestone does not guess a codec from a private descriptor.

## Error and resource behavior

- Invalid PES prefix, markers, PTS/DTS flag combinations, field lengths, or packet-length inconsistencies: `CME_STATUS_BITSTREAM_ERROR`.
- Insufficient bytes for a standalone header: `CME_STATUS_WOULD_BLOCK`.
- PES larger than the caller's destination capacity: `CME_STATUS_BUFFER_LIMIT_EXCEEDED`.
- TS scrambling or PES scrambling: `CME_STATUS_UNSUPPORTED`.
- Transport-error indicator, continuity error, or discontinuity within an assembled PES: `CME_STATUS_BITSTREAM_ERROR`.
- Allocation failure: `CME_STATUS_OUT_OF_MEMORY`.

Intermediate PES storage is bounded by the destination's `max_capacity`, the maximum 264-byte PES header, and at most one 184-byte TS-payload over-read while the optional-header length becomes available. Output bytes are still checked against the exact destination capacity before success. No exception crosses the C ABI.

## Explicit limitations

- PTS/DTS rollover is not unwrapped. Values are preserved as raw 33-bit 90 kHz ticks.
- No PCR-to-PTS clock recovery, A/V synchronization, wall-clock conversion, duration inference, or timeline discontinuity correction is performed.
- No decryption, conditional access, DRM, codec configuration parsing, access-unit detection, decoding, or rendering is performed.
- The current M3-A Input model requires a seekable, known-size Input; live/non-seekable streams are deferred.
- Only 188-byte TS packets are supported. M2TS 192-byte and Reed-Solomon 204-byte packets are unsupported.
- A final zero-length PES is considered complete at EOF because no later same-PID PES start exists in the supplied input. Live-input completion semantics remain future work.

## Reference

The PES syntax, special `stream_id` cases, optional-header flags, marker bits, 33-bit PTS/DTS fields, and zero-length semantics follow [ITU-T H.222.0 v9 (08/2023), ISO/IEC 13818-1](https://www.itu.int/rec/T-REC-H.222.0), particularly §§2.4.3.6–2.4.3.7 and Table 2-21.

## Test coverage

The new C++ suite covers PTS-only and PTS+DTS extraction, special stream IDs, incomplete headers, malformed prefixes and marker bits, forbidden PTS/DTS flags, early detection of impossible packet lengths, ESCR/PES-extension bounds and reserved bits, TS stuffing validation, exact assembly across multiple TS packets, PID-to-common-stream-index mapping, zero-length PES termination at the next PES start, Input cursor preservation, truncated input, and destination-size enforcement. A pure C11 test verifies the new public header and PES timestamp API.

Compilation and local isolated tests do not constitute GitHub CI acceptance. M3-B is accepted only after all CTest targets pass on Ubuntu, Windows, and macOS.
