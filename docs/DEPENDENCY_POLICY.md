# Dependency Policy

## License requirements

CME does not permit GPL- or LGPL-licensed dependencies in its build or runtime dependency graphs. This restriction applies regardless of whether a dependency is linked statically, linked dynamically, loaded as a plugin, or launched as a separate process.

Preferred licenses include:

- Apache-2.0
- MIT
- BSD-2-Clause and BSD-3-Clause
- zlib

A preferred license is not an automatic approval. Every dependency still requires review of its exact version, license text, transitive dependencies, optional build features, generated code, bundled assets, and distribution model.

## Prohibited by default

- GPL and LGPL libraries or copied implementation code.
- Components whose license or provenance cannot be established.
- Unreviewed code copied from another media player or decoder.
- Build options that silently enable additional restricted components.

## Required dependency record

Before adding a dependency, record:

1. Name, exact version, upstream URL, and commit/tag.
2. SPDX license identifier and the exact license file.
3. Transitive and optional dependencies enabled by the selected build.
4. Whether source is vendored, linked, generated, or used only as a developer tool.
5. Runtime and distribution implications.
6. Codec patent or trademark considerations, where relevant.
7. Reviewer and approval date.

## OS-provided frameworks

Operating-system SDKs and native media APIs may be evaluated as platform facilities, but their terms, redistribution rules, and platform constraints must still be documented. They must not be used to disguise a prohibited third-party dependency.

## Build reproducibility

Pin dependency versions. Prefer reproducible builds and explicit feature flags. CI should expose the dependency inventory and fail when an unapproved dependency is added.
