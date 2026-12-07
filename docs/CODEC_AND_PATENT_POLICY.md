# Codec and Patent Policy

## Separate questions

Codec support requires several independent reviews:

1. **Copyright license:** May the source code and implementation be used and distributed under the project's policy?
2. **Patent rights:** Are relevant patent claims licensed, expired, unavailable, or otherwise subject to obligations in the intended jurisdictions and use cases?
3. **Specification and conformance:** Does the implementation correctly implement the selected profile, level, and feature subset?
4. **Distribution:** Are any notices, fees, reporting duties, or other conditions triggered by the intended product and distribution model?

Apache-2.0 governs copyright and includes a contributor patent grant within its defined scope. It does not automatically grant every patent license needed for every codec standard or every third-party implementation.

## No implicit codec approvals

No codec is approved merely because:

- Its specification is publicly available.
- Another open-source project implements it.
- A reference implementation uses a permissive source license.
- The project writes a new implementation from scratch.

## Codec approval record

Before implementation or release, document the codec name, profiles/levels, bit depths, chroma formats, target countries, intended distribution, available patent analyses or licensing programs, source-code provenance, and unresolved legal questions.

## Initial status

No audio or video codec is approved or implemented in the bootstrap repository. Candidate selection is deferred until the first media requirements and test corpus are established. Legal review is required before shipping codec support where patent exposure is uncertain.
