# CME Architecture

## Current implementation status

The bootstrap build exports only version and ABI information. The modules below are architectural boundaries, not claims that the corresponding implementations already exist.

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
    +--> Input and Byte Streams
    |
    +--> Container Demuxers
    |        |
    |        v
    |    Compressed Packets
    |
    +--> Codec Decoders
    |        |
    |        +--> Video Frames
    |        +--> Audio Frames
    |
    +--> Timeline and Synchronization
    |
    v
Output Adapters
    +--> Video output
    +--> Audio output
```

## Module boundaries

### Public API

- Exposes opaque handles, fixed-width integer types, enums, and C-compatible structs.
- Defines explicit ownership and lifetime rules.
- Uses status codes rather than allowing exceptions to cross the ABI.
- Versions the ABI independently from the product release version.

### Input layer

- Supports pull-based reads and, where useful, seekable inputs.
- Distinguishes end-of-stream, temporary unavailability, and fatal I/O errors.
- Applies timeouts, byte limits, and cancellation to network-backed inputs.

### Demux layer

- Parses container metadata and packet boundaries.
- Performs checked arithmetic before offsets, sizes, and allocations.
- Does not decode compressed payloads.

### Codec layer

- Implements codec syntax and reconstruction independently.
- Keeps codec-specific state isolated from container parsing.
- Has explicit profiles, levels, bit depths, chroma formats, and feature support.
- Does not claim full codec support merely because one sample decodes.

### Timeline and synchronization

- Uses a documented time-base representation.
- Handles discontinuities, missing timestamps, seek boundaries, and end-of-stream.
- Separates decode order from presentation order.

### Output adapters

- Convert engine frames into platform-supported output surfaces or audio buffers.
- Do not silently change decoding semantics.
- Are introduced after the frame and buffer ownership model is stable.

## Threading and memory rules

The first implementation should prefer explicit ownership and a small number of well-defined worker roles. Lock-free structures are not a default requirement. Every queue must have bounded capacity or an explicit back-pressure policy. Public API calls must document thread-safety and callback re-entrancy.

## Android strategy

Android is a candidate first integration target, but the application-level playback experiment may run in CopyACGN independently. CME's Android adapter should be designed after that experiment clarifies required source types, output surfaces, lifecycle behavior, seeking, audio focus, and track-selection requirements. The bootstrap repository does not yet link Android Media3 or the Android NDK.
