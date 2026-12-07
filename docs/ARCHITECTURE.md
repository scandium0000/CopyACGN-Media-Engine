# CME Architecture

## Current implementation status

M0 repository/build foundation, M1 core primitives, M2-A Input streams, and M2-B top-level ISO BMFF Boxes are complete. M2-C Movie/Track metadata and M2-D Sample Table/Packet boundaries are implemented in library 0.6.0 with C ABI 2. Local Release, C11, CTest, ASan, and UBSan validation pass 15/15; cross-platform CI acceptance is pending. CME is not a production media player.

## Pipeline

```text
Application
  -> Public C ABI
  -> Input Streams (memory / file / callbacks)
  -> ISO BMFF top-level Boxes (M2-B)
  -> Movie and Track metadata (M2-C)
  -> Sample Tables and compressed Packet boundaries (M2-D)
  -> Codec Decoders (future)
  -> Timeline and Synchronization (future)
  -> Output Adapters (future)
```

Container parsing does not decode compressed payloads. M2-D emits raw-media-timeline Packet timing; edit-list handling and playback scheduling remain separate responsibilities.

## Module boundaries

### Public API

- Uses opaque handles, fixed-width integers, and C-compatible structs.
- Defines ownership, lifetime, thread-safety, cursor, and error semantics explicitly.
- Keeps ABI versioning independent from library release versioning.
- Adds M2-C and M2-D functions without changing existing public structures, status values, or functions.
- Packet/frame payload references remain borrowed; reference-counted ownership is future work.

### Input layer (M2-A)

- Synchronous pull reads with explicit partial-read, EOF, WOULD_BLOCK, cancellation, and I/O-error semantics.
- Memory Input copies source bytes; file Input accepts UTF-8 paths; callback Input adapts caller-owned sources.
- Seek/tell and size are optional capabilities at the Input layer; ISO BMFF parsing requires all three.
- A single Input handle requires external synchronization except cancellation against a blocking read.

### ISO BMFF top-level parser (M2-B)

- Owns a separate enumeration cursor but borrows and controls Input while the parser object exists.
- Enumerates top-level Boxes and validates 32-bit sizes, 64-bit extended sizes, size-zero-to-EOF Boxes, end offsets, and configured limits.
- Parses `ftyp` brand metadata but not nested Boxes.

### Shared bounded Movie parser (M2-C/M2-D)

`src/mp4_movie.cpp` implements one internal bounded traversal used by both public layers. `mp4_metadata.cpp` exposes only M2-C metadata; `mp4_demux.cpp` adds M2-D Sample and Packet operations. This avoids divergent boundary rules or a second implementation of M2-B.

- A caller-supplied `moov` descriptor is checked for internal consistency and file bounds. Demux open also verifies it against the actual top-level structure.
- Every nested Box is header-, size-, overflow-, parent-, and file-checked before parsing or skipping.
- Size-zero nested Boxes terminate at their parent, not automatically at file EOF.
- Recognized container depth, total nested Box count, Track count, and metadata bytes are independent limits.
- Required fields are scope-aware: one `mvhd` per Movie and one `tkhd`/`mdhd`/`hdlr` per Track.
- Open restores the Input cursor on every return after parsing starts. Result objects independently own their metadata and never destroy Input.

### Sample Table and Packet layer (M2-D)

- Parses only `stsd`, `stts`, `ctts`, `stsc`, `stsz`, `stco`, and `co64`; `stz2` is explicitly unsupported.
- Validates all Sample counts and Sample Description references before exposing Samples.
- Expands Chunk mappings with checked absolute offsets and requires each non-empty Chunk to fit in one real `mdat` payload.
- Checks signed PTS arithmetic and DTS accumulation before producing public `int64_t` timestamps.
- Uses per-Track and aggregate Sample/Chunk limits, bounded Sample Description counts, bounded top-level/`mdat` counts, and a separate maximum Packet size.
- Reads compressed bytes into a caller-owned `cme_buffer`; `cme_packet` borrows that Buffer and uses the Track media time base.
- Does not parse external Data References, codec configuration, `stss`, edit lists, or fragments.

### Codec and playback layers

Codec implementations require independent license, provenance, profile, and patent reviews. Audio/video clocks, edit-list-adjusted timelines, bounded queues, seek/pause/EOS behavior, rendering, and Android adapters remain later stages.

## Threading and memory rules

No parser, Demux, or Input handle is internally safe for concurrent cursor operations. Movie/Demux queries are read-only, but Input calls must be externally synchronized. Every variable-sized allocation has an explicit limit. C++ exceptions are caught at public C ABI boundaries. Destruction of result objects never destroys borrowed Input or caller-owned Packet Buffers.

## Android strategy

Android integration remains separate from these milestones. This repository does not modify the CopyACGN application and does not yet link Android Media3 or the Android NDK.
