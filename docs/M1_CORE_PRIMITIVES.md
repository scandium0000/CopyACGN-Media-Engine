# M1 Core Primitives

**API release:** library version 0.2.0, C ABI version 2.

**Status:** implementation delivered for review; cross-platform CI and extended fuzzing remain pending.

## Included

- Stable status enumeration and status-to-text mapping.
- Per-thread diagnostic record retrievable through `cme_get_last_error`.
- Normalized signed rational numbers with overflow checks.
- Explicit known/unknown timestamps.
- Opaque byte buffers with an explicit maximum capacity.
- Borrowed-buffer Packet and Frame descriptors with timing validation.
- Internal big-endian byte reader and MSB-first bit reader.
- Unit tests for API errors, rational edge cases, buffer bounds/aliasing, descriptor validation, and reader boundaries.
- Optional libFuzzer entry point for byte and bit readers.

## ABI and ownership rules

The public API remains C-compatible. C++ exceptions do not cross the C ABI. Functions that can fail return `cme_status`; the calling thread can then retrieve a copied `cme_error` record.

`cme_buffer` is opaque and owned by the handle returned from `cme_buffer_create`. It must be released with `cme_buffer_destroy`. Its logical size and allocated capacity are both bounded by the configured `max_capacity`. Automatic growth uses a capped geometric policy to avoid reallocating on every small append; explicit `reserve` requests at least the requested capacity. Growing the logical size zero-initializes newly exposed bytes. A pointer returned by `cme_buffer_data` or `cme_buffer_const_data` is invalidated by modifying operations that reallocate storage and must never be used beyond the current logical size.

`cme_packet::payload` and `cme_frame::data` are borrowed references. The descriptor does not retain or destroy the buffer. The buffer must remain alive while any descriptor refers to it. This is intentionally explicit for M1; reference-counted packet ownership and queue transfer semantics are not introduced yet.

Rational values are normalized with a positive denominator. A packet/frame time base must have positive numerator and denominator. Unknown timestamps have the VALID flag cleared; zero is a valid timestamp when the VALID flag is set. Duration values, when valid, must be non-negative.

## Reader rules

`ByteReader` and `BitReader` are internal C++ implementation utilities, not exported C ABI types. Byte reads are big-endian. Bit reads are most-significant-bit first. A failed read or skip leaves the reader position unchanged.

## Build and tests

Normal build:

```bash
cmake -S . -B build -DCME_BUILD_TESTS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Optional Clang/libFuzzer build:

```bash
cmake -S . -B build-fuzz -DCME_BUILD_TESTS=OFF -DCME_BUILD_FUZZERS=ON -DCMAKE_CXX_COMPILER=clang++
cmake --build build-fuzz --config Debug --parallel
./build-fuzz/cme_fuzz_readers -max_len=4096 -max_total_time=60
```

The fuzz target is opt-in and is not part of the standard cross-platform CI build. A successful compile does not substitute for a sustained fuzzing run or independent media-format conformance tests.

## Not included

- Container demuxers or format parsers.
- Codec decoders or encoder functionality.
- Packet queues, reference-counted payload ownership, or scheduling.
- Audio/video output or Android integration.
- A guarantee of thread safety for individual buffer handles. Different threads may use independent handles; concurrent access to the same handle requires external synchronization.
