# Contributing to CME

CME is in an early design and bootstrap stage. Small, reviewable changes are preferred.

## Before submitting a change

1. Read `docs/PROJECT_CHARTER.md`, `docs/ARCHITECTURE.md`, and `docs/DEPENDENCY_POLICY.md`.
2. Keep public interfaces C-compatible unless an approved design decision says otherwise.
3. Do not add a third-party dependency before documenting its license, transitive dependencies, build options, and runtime role.
4. Do not copy implementation code from another decoder or media engine without a recorded provenance and license review.
5. Add tests for new parsing, bitstream, timing, and memory-management behavior.

## Build and test

```bash
cmake -S . -B build -DCME_BUILD_TESTS=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

## Contributions and licensing

By intentionally submitting a contribution for inclusion in CME, you agree that the contribution is provided under the Apache License, Version 2.0, unless a separate written agreement states otherwise. Do not submit code unless you have the right to contribute it.
