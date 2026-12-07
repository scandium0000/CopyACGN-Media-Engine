# CME Architecture

## Current implementation status

M0 repository/build foundation, M1 core primitives, and M2-A input streams are complete. M2-A passed cross-platform CI on Ubuntu, Windows, and macOS (9/9 tests per platform; 27/27 executions). M2-B introduces an initial ISO BMFF top-level Box parser. Track/sample-table demuxing, codec decoding, playback scheduling, and output adapters remain future work. CME is not a production media player.

## Proposed pipeline

```text
Application
  -> Public C ABI
  -> Input Streams (memory / file / callbacks)
  -> Container Demuxers (ISO BMFF Box layer in M2-B)
  -> Compressed Packets (future)
  -> Codec Decoders (future)
  -> Timeline and Synchronization (future)
  -> Output Adapters (future)
```

## Module boundaries

### Public API

- Uses opaque handles, fixed-width integers, and C-compatible structs.
- Defines ownership, lifetime, thread-safety, and error semantics explicitly.
- Keeps ABI versioning independent from library release versioning.
- Packet/frame payload references remain borrowed; reference-counted ownership is future work.

### Input layer (M2-A implemented)

- Synchronous pull reads with explicit partial-read, EOF, WOULD_BLOCK, cancellation, and I/O-error semantics.
- Memory input copies source bytes; file input accepts UTF-8 paths; callback input adapts caller-owned sources.
- Seek/tell and size are optional capabilities at the input layer.
- A single input handle requires external synchronization except cancellation against a blocking read.

### ISO BMFF parser (M2-B initial Box layer)

- Requires a seekable input with a known size. It borrows the input handle and controls its cursor while alive.
- Enumerates top-level Boxes and validates 32-bit sizes, 64-bit extended sizes, size-zero-to-EOF boxes, header lengths, end offsets, and configured resource limits.
- Parses the `ftyp` payload's major brand, minor version, and compatible-brand list (stores at most 32 entries while validating the complete payload length).
- Does not yet descend into `moov`, parse tracks or sample tables, or emit media packets.
- A size-zero Box consumes the remainder of the file and therefore must be the final top-level Box.

### Demux and codec layers

Container parsing must not decode compressed payloads. Future demux stages will define limits for nesting depth, track count, sample count, metadata allocation, and offset arithmetic before exposing packet boundaries. Codec implementations require independent license, provenance, profile, and patent reviews.

## Threading and memory rules

No parser or input handle is internally safe for concurrent cursor operations. Do not access an input independently while a parser borrows it. Every variable-sized allocation must have an explicit limit. Lock-free queues are not a default requirement; future queues must have bounded capacity or explicit back-pressure.

## Android strategy

Android integration remains separate from this milestone. The application playback experiment may run in CopyACGN independently; this repository does not modify CopyACGN and does not yet link Android Media3 or the Android NDK.
