# M2-A Input Stream Foundation

**API release:** library version 0.3.0, C ABI version 2.

**Implementation status:** source and tests delivered for cross-platform CI review. This document covers M2-A only; the first container subset remains M2-B and is not implemented.

## Scope

M2-A introduces one pull-based input interface with three source adapters:

1. **Memory input** — `cme_input_open_memory` copies the supplied byte range into CME-owned storage. The caller may immediately reuse or release its original memory.
2. **File input** — `cme_input_open_file` opens a null-terminated UTF-8 path in binary, read-only mode. The reported file size is a snapshot from open time.
3. **Callback input** — `cme_input_open_callbacks` adapts caller-owned sources, including future network, document-provider, or application-managed streams, without adding a network dependency to CME.

No container parsing, network stack, Android URI integration, async executor, or decoder is included.

## Read contract

`cme_input_read(input, destination, capacity, out_bytes_read)` follows these rules:

- `out_bytes_read` is required and is set to zero before a read is attempted.
- A null destination is invalid only when capacity is non-zero.
- A zero-capacity read on a non-cancelled input is a successful no-op, including at EOF. After cancellation, the handle is terminal and reads return `CME_STATUS_CANCELLED`, even for zero capacity.
- `CME_STATUS_OK` means at least one byte was produced. A short read is valid and does not imply EOF.
- `CME_STATUS_END_OF_STREAM` means no bytes were produced and the source currently has no more bytes.
- `CME_STATUS_WOULD_BLOCK` means a non-blocking callback source currently has no data; the caller may retry later.
- `CME_STATUS_CANCELLED` means the input has been cancelled. Cancellation is terminal for that handle: subsequent read, seek, tell, and size operations return `CME_STATUS_CANCELLED` until the handle is destroyed.
- Any non-OK status must report zero bytes. A callback that reports success with zero bytes for a positive capacity is rejected as `CME_STATUS_IO_ERROR` to prevent accidental busy loops.
- A callback that reports more bytes than capacity, or combines a non-OK result with non-zero bytes, is rejected as an internal contract violation.
- When a callback returns a non-OK status, it must not have consumed bytes. A failed seek must leave the source position unchanged.

The API is synchronous and pull-based. `WOULD_BLOCK` is a return state, not an instruction for CME to sleep or poll.

## Position, size, and seeking

- `cme_input_seek` uses an absolute byte offset from the beginning of the source.
- Seeking exactly to the known end is valid; seeking beyond a known size returns `CME_STATUS_OUT_OF_RANGE`.
- Inputs without seek support return `CME_STATUS_UNSUPPORTED`.
- `cme_input_tell` is optional at the source level and returns `UNSUPPORTED` if unavailable.
- `cme_input_get_size` returns `UNSUPPORTED` when the source length is unknown.
- Callback sources must provide `seek` and `tell` together. The `size` callback is independent and optional.
- CME does not infer a size from EOF for unknown-length callback streams.

For files, size is captured once at open. If the underlying file changes afterwards, reads may reach EOF before the captured size; applications must not treat the snapshot as a file-integrity guarantee.

## Callback structure and ownership

`cme_input_callbacks` starts with `struct_size`. CME copies the known portion of the structure, allowing later versions to append fields. The v1 required prefix ends after the `read` callback.

`read` is mandatory. `seek` and `tell` are either both present or both absent. `size`, `cancel`, and `close` are optional. `close` is called exactly once when a successfully created callback input is destroyed. If creation fails, ownership of `user_data` is not transferred and `close` is not called.

A callback must not allow a C++ exception to cross the C ABI. CME catches exceptions from callbacks and converts them to an I/O failure. Callbacks must not re-enter operations on the same input handle. The cancellation callback may execute concurrently with a blocking read callback and must be designed to interrupt or safely signal that read. If no cancellation callback is supplied, cancellation still marks the CME handle as cancelled but cannot interrupt a callback already blocked inside user code.

## Thread-safety and lifetime

A single `cme_input` is not generally thread-safe. The caller must externally synchronize read, seek, tell, size query, and destruction. The only supported concurrent operation is `cme_input_cancel` against a blocking read. Destroying an input while any other operation is active is invalid.

The callback `user_data` must remain valid until the close callback completes. The callback table itself may be a stack object because CME copies it during creation.

## Status and diagnostics

The existing numeric values of all M1 status codes remain unchanged. M2 appends:

| Status | Value | Meaning |
|---|---:|---|
| `CME_STATUS_IO_ERROR` | 11 | Source or callback I/O failure |
| `CME_STATUS_CANCELLED` | 12 | Input has been cancelled |
| `CME_STATUS_WOULD_BLOCK` | 13 | A non-blocking source currently has no data |

EOF, WOULD_BLOCK, and CANCELLED are control-flow outcomes and do not populate the thread-local error diagnostic. Unexpected I/O failures and contract violations do populate it.

## Validation included

The M2-A tests cover copied-memory semantics, empty input, zero-capacity reads, partial reads, EOF, position and size queries, exact-end and out-of-range seeking, binary file reads, UTF-8 path handoff, callback short reads, non-seekable streams, unknown size, WOULD_BLOCK, cancellation, callback close ownership, malformed callback tables, zero-progress callbacks, over-reported byte counts, thrown C++ callbacks, and C11 header compatibility.

## Not yet included

- MP4, fragmented MP4, MPEG-TS, Matroska, HLS, or any other demuxer.
- Network transports, retry/backoff, timeouts, or asynchronous I/O.
- Android `content://` URI or SAF adapter.
- Reference-counted source handles or concurrent independent cursors.
- Decoder or output support.
