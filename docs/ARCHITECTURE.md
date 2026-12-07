# CME Architecture

## Current implementation status

M0 repository/build foundation and M1 core primitives are complete. M2-A adds memory, file, and callback-backed input streams; its cross-platform CI acceptance is pending. M2-B container parsing, codec decoding, playback scheduling, and output adapters remain future work. The project is not yet a production media player.

## Proposed pipeline

```text
Application
    |
    v
CME Public C ABI
    |
    v
Engine / Session Control
    |
    +--> Input Streams (M2-A)
    |        +--> Memory
    |        +--> File
    |        +--> Caller callbacks
    |
    +--> Container Demuxers (M2-B, not implemented)
    |        |
    |        v
    |    Compressed Packets
    |
    +--> Codec Decoders (not implemented)
    |        +--> Video Frames
    |        +--> Audio Frames
    |
    +--> Timeline and Synchronization (not implemented)
    |
    v
Output Adapters (not implemented)
    +--> Video output
    +--> Audio output
```

## Module boundaries

### Public API

- Exposes opaque handles, fixed-width integer types, enums, and C-compatible structs.
- Defines explicit ownership and lifetime rules.
- Uses status codes rather than allowing exceptions to cross the ABI.
- Versions the ABI independently from the product release version.
- Packet/frame descriptors currently hold borrowed buffer references; reference-counted ownership and queue transfer semantics are future work.

### Input layer (M2-A implemented)

- Uses synchronous pull-based reads and explicit byte-offset seeking where supported.
- Supports copied in-memory input, binary file input from UTF-8 paths, and caller-supplied callbacks.
- Distinguishes EOF, temporary unavailability (`WOULD_BLOCK`), cancellation, and fatal I/O errors.
- Exposes size only when known; unknown-length callback streams are not assigned a synthetic size.
- Requires external synchronization for all operations on one handle except cancellation against a blocking read.
- Does not own callback user data until callback-input creation succeeds; it invokes the optional close callback exactly once on destruction.

### Demux layer (not implemented)

- Parses container metadata and packet boundaries.
- Performs checked arithmetic before offsets, sizes, and allocations.
- Does not decode compressed payloads.
- Must define format-specific limits and malformed-input behavior before the first format is approved.

### Codec layer

- Implements codec syntax and reconstruction independently.
- Keeps codec-specific state isolated from container parsing.
- Has explicit profiles, levels, bit depths, chroma formats, and feature support.
- Does not claim full codec support merely because one sample decodes.

### Timeline and synchronization

- Uses a documented rational time-base representation.
- Handles discontinuities, missing timestamps, seek boundaries, and end-of-stream.
- Separates decode order from presentation order.

### Output adapters

- Convert engine frames into platform-supported output surfaces or audio buffers.
- Do not silently change decoding semantics.
- Are introduced after the frame and buffer ownership model is stable.

## Threading and memory rules

The first implementation prefers explicit ownership and a small number of well-defined worker roles. Lock-free structures are not a default requirement. Every queue must have bounded capacity or an explicit back-pressure policy. Public API calls must document thread-safety and callback re-entrancy. M1 buffer handles are not internally synchronized; concurrent access to one handle requires external synchronization. Input handles have the same default restriction, with `cme_input_cancel` as the sole operation allowed concurrently with a blocking read.

## Android strategy

Android is a candidate first integration target, but the application-level playback experiment may run in CopyACGN independently. CME's Android adapter should be designed after that experiment clarifies source types, output surfaces, lifecycle behavior, seeking, audio focus, and track-selection requirements. The repository does not yet link Android Media3 or the Android NDK.
