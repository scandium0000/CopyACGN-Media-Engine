# CME Architecture

## Current implementation status

M0 repository/build foundation, M1 core primitives, M2-A Input streams, M2-B top-level ISO BMFF Boxes, M2-C Movie/Track metadata, M2-D Sample Table/Packet boundaries, and M2-E Sample Description access are implemented. The current development version is 0.9.0 with C ABI 2. M3-A provides the initial 188-byte MPEG-TS Packet/PSI path and passed GitHub Actions Run #47 with 18 tests per platform (54/54 executions). M3-B adds PES assembly, PES header parsing, raw PTS/DTS extraction, and timestamp-aware `cme_packet` output; its cross-platform CI acceptance is pending. CME is not a production media player.

## Pipeline

```text
Application
  -> Public C ABI
  -> Input Streams (memory / file / callbacks)
  -> ISO BMFF Boxes / Movie and Sample Tables
  -> MPEG-TS Packet / PAT / PMT / PES
  -> Common Packet descriptors
  -> Codec Configuration and Bitstream parsing (future)
  -> Decode / Timeline / Synchronization (future)
  -> Output Adapters (future)
```

Container parsing does not decode compressed payloads. MPEG-TS PTS/DTS are preserved as raw 33-bit 90 kHz values in M3-B; rollover unwrapping and PCR clock recovery remain future timeline responsibilities.

## Module boundaries

### Public API

- Uses opaque handles, fixed-width integers, and C-compatible structs.
- Defines ownership, lifetime, thread-safety, cursor, and error semantics explicitly.
- Keeps ABI versioning independent from library release versioning.
- Adds APIs additively; existing public structures, status values, and functions remain compatible.
- Packet/frame payload references remain borrowed; reference-counted ownership is future work.

### Input layer (M2-A)

- Synchronous pull reads with explicit partial-read, EOF, WOULD_BLOCK, cancellation, and I/O-error semantics.
- Memory Input copies source bytes; file Input accepts UTF-8 paths; callback Input adapts caller-owned sources.
- Seek/tell and size are optional capabilities at the Input layer; current ISO BMFF and MPEG-TS demux paths require them.
- A single Input handle requires external synchronization except cancellation against a blocking read.

### ISO BMFF layers (M2-B through M2-E)

- Top-level Box parsing validates 32-bit sizes, 64-bit extended sizes, size-zero-to-EOF Boxes, end offsets, and configured limits.
- Movie parsing validates nested Box boundaries and required Movie/Track metadata.
- Sample Table parsing maps compressed Samples to local `mdat` payload ranges with checked arithmetic.
- Sample Description access returns complete encoded Sample Entry bytes unchanged; codec-specific children are interpreted by later modules.

### MPEG-TS Packet and PSI layer (M3-A)

- Detects and parses 188-byte TS packets, including adaptation fields and PCR.
- Assembles PAT/PMT PSI sections, validates MPEG-2 CRC, enumerates programs and raw stream-type/PID metadata, and records continuity diagnostics.
- Exposes bounded indexed TS payload reads while preserving the Input cursor.
- Does not infer codecs from unknown stream types or private descriptors.

### PES and common Packet layer (M3-B)

- Parses PES start codes, packet lengths, optional-header flags, and PTS/DTS marker-encoded 33-bit values.
- Reassembles PES payloads across TS packets for one PID. Known packet lengths bound exact completion; zero-length PES packets end at the next same-PID payload start or end-of-input. Byte-equivalent retransmitted TS payloads are not appended twice.
- Enforces caller-provided output limits and rejects transport, continuity, scrambling, and within-PES discontinuity failures explicitly.
- Strips the PES header and emits elementary-stream bytes through a caller-owned Buffer and the existing common `cme_packet` descriptor.
- Uses `1/90000` as the Packet time base. Timestamp rollover unwrapping, duration inference, PCR recovery, access-unit parsing, and keyframe inference are not performed.
- Maps PMT stream enumeration to the Packet's flattened `stream_index`; unmapped PIDs use an explicit sentinel. Raw `stream_type` metadata remains available and unknown values are preserved.

### Codec and playback layers

Codec implementations require independent license, provenance, profile, and patent reviews. Audio/video clocks, edit-list-adjusted timelines, bounded queues, seek/pause/EOS behavior, rendering, and Android adapters remain later stages.

## M3 container expansion

M3 has independent MPEG-TS and fragmented ISO BMFF paths. M3-A/M3-B currently cover 188-byte TS packets, PSI, PES assembly, and PTS/DTS metadata. M3-C will handle fMP4/M4S initialization and media fragments separately from the non-fragmented MP4 Sample Table parser. M3-D will parse HLS playlists and schedule `.ts` and fMP4 segments.

A `.m4s` filename is only a hint. CME must validate fragment boxes and sample data ranges before treating a resource as an fMP4 media segment.

## Android strategy

Android integration remains separate from these milestones. This repository does not modify the CopyACGN application and does not yet link Android Media3 or the Android NDK.
