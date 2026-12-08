# CME Architecture

## Current implementation status

M0 repository/build foundation, M1 core primitives, M2-A Input streams, and M2-B top-level ISO BMFF Boxes are complete. M2-C Movie/Track metadata and M2-D Sample Table/Packet boundaries were introduced in library 0.6.0; the current library is 0.7.0 with C ABI 2 and adds M2-E Sample Description access. The initial implementation passed GitHub Actions Run #23 on Ubuntu, Windows, and macOS with 15 tests per platform. The M2-C/M2-D hardening revision passed GitHub Actions Run #31 on Ubuntu, Windows, and macOS with 16 tests per platform (48/48 executions). M2-E Sample Description access is implemented as an additive API and awaits its own CI run. CME is not a production media player.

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

- A caller-supplied `moov` descriptor is checked for internal consistency and file bounds. Both Metadata and Demux opens scan the actual input and require an exact type/header/size/payload/position match with a top-level `moov`.
- Every nested Box is header-, size-, overflow-, parent-, and file-checked before parsing or skipping.
- Size-zero nested Boxes terminate at their parent, not automatically at file EOF.
- Recognized container depth, total nested Box count, Track count, and metadata bytes are independent limits.
- Required fields are scope-aware: one `mvhd` per Movie and one `tkhd`/`mdhd`/`hdlr` per Track.
- Open restores the Input cursor on every return after parsing starts. Result objects independently own their metadata and never destroy Input.

### Sample Table and Packet layer (M2-D)

- Parses `dinf`/`dref`, `stsd`, `stts`, `ctts`, `stsc`, `stsz`, `stco`, and `co64`; `stz2` is explicitly unsupported.
- Accepts only version-0 self-contained `url ` Data References with flags `1` and no location payload. External or unknown reference types return `CME_STATUS_UNSUPPORTED` before Sample mapping.
- Validates all Sample counts, Sample Description indices, and Data Reference indices before exposing Samples.
- Expands Chunk mappings with checked absolute offsets and requires each non-empty Chunk to fit in one real `mdat` payload.
- Checks signed PTS arithmetic and DTS accumulation before producing public `int64_t` timestamps.
- Uses per-Track and aggregate Sample/Chunk limits, bounded Sample Description counts, bounded top-level/`mdat` counts, and a separate maximum Packet size.
- Reads compressed bytes into a caller-owned `cme_buffer`; `cme_packet` borrows that Buffer and uses the Track media time base.
- Does not resolve external Data References or parse codec configuration, `stss`, edit lists, or fragments.

### Sample Description access (M2-E)

- Retains the complete encoded Sample Entry bytes from each parsed `stsd` entry in Demux-owned storage.
- Exposes one-based description enumeration, metadata (`format`, `data_reference_index`, byte size), and bounded copying into caller-owned Buffers.
- The complete Sample Entry, including nested codec configuration Boxes, is returned unchanged. Codec-specific child payload syntax is not interpreted or validated in M2-E.
- Data remains available after the input handle used to open Demux is destroyed.

### Codec and playback layers

Codec implementations require independent license, provenance, profile, and patent reviews. Audio/video clocks, edit-list-adjusted timelines, bounded queues, seek/pause/EOS behavior, rendering, and Android adapters remain later stages.

## Threading and memory rules

No parser, Demux, or Input handle is internally safe for concurrent cursor operations. Movie/Demux queries are read-only, but Input calls must be externally synchronized. Every variable-sized allocation has an explicit limit. C++ exceptions are caught at public C ABI boundaries. Destruction of result objects never destroys borrowed Input or caller-owned Packet Buffers.

## M3 container expansion

M3 adds independent MPEG-TS and fragmented ISO BMFF paths. The current M3-A implementation reads 188-byte TS packets, validates adaptation fields, assembles PAT/PMT sections, and exposes program/elementary PID metadata. PES assembly and HLS scheduling are later M3 stages.

The M3-C fMP4/M4S path is intentionally separate from the existing non-fragmented MP4 Sample Table parser. It will consume an initialization segment (`ftyp` + fragmented `moov`/`mvex`) and per-segment `moof`/`traf`/`tfhd`/`tfdt`/`trun`/`mdat` structures. HLS `EXT-X-MAP` will bind media fragments to their initialization state. Both container paths will eventually emit the same container-independent Stream/Packet model.

A `.m4s` filename is only a hint. CME must validate fragment boxes and sample data ranges before treating a resource as an fMP4 media segment.

## Android strategy

Android integration remains separate from these milestones. This repository does not modify the CopyACGN application and does not yet link Android Media3 or the Android NDK.
