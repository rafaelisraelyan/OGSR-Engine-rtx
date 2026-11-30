# ARCH-5c acceptance / ARCH-1b next slice

Date: 2026-11-30. Tracker: #50. Documentation only; no production merge, issue closure, gameplay launch, cleanup or new storage exception.

## Decision

ARCH-5c: SOURCE, portable CPU and targeted MSVC/GPU evidence review **PASS WITH NOTES** for the external-backbuffer / opaqueColor water-section contract. This supersedes the pending Windows status in [the earlier ARCH-5b/5c review](dx12-arch-5b-5c-independent-review-20261130.md). Stop expanding this water fixture; next is the bounded Render Scene ARCH-1b range-validation extraction. Full ARCH-1–5 remain PARTIAL; gameplay NOT RUN. The unrelated WARP PSO GBV crash, CSM issue #25, final-transition lifetime and partial-write graph expansion gates remain open.

## Reviewed inputs and provenance

Remote documentation HEAD checked: `af69681fb7536cf867291de1657cc4b203d9b020`. Remote `feature/dx12-arch-foundation` lookup still returned 404. Reported local candidate `5f0ea195b87c57ae26cd7d2266695f8526b3230f`, parent `25ec8e96a7615cc8247dfad398f60ec302aea072`; ancestry and exact commit-to-patch equality are recorded in commit-verification.json, not independently fetched from GitHub.

| Uploaded input | Independently calculated SHA-256 |
| --- | --- |
| ARCH-5c-primary-logs.zip | `b5ed92febeab67ecf69e17c74ef75332c173498a053a71934874b32bbdb4e664` |
| arch-5c-backbuffer-read.patch | `ec2537176e469aaf59339853483f4bd12a96aeaef69efaddce5d09af8cbbfce4` |
| result.md | `98e45f3d81e086d52be58a61ac3da99cc72b3764253e0a0af076985eeab2ddd0` |

ZIP CRC PASS, 16 entries. Archived patch/report match the separately uploaded bytes. Reconstructed exact ARCH-5a graph header and CPU fixture from retained cumulative patch, applied the unchanged ARCH-5c delta, and independently matched both final Git blob IDs and manifest SHA-256:

- GameDx12PassGraph.h: blob `d9daed6486eea8a48f765b9c7d52bcec2f85c558`, SHA256 `f0dfde13479cd22d565bf8e068a14463ee869839cc30fc3d5c199ab30f2c6c48`.
- test-f43-pass-graph.cpp: blob `195f44ef75fdbbe29003a82168207f00135ff8eb`, SHA256 `f2feafb817ad9a80156d6d04706aa8389430021a223b2f7eacd900b68bfd119c`.

Recompiled and ran that CPU fixture with g++ C++20 -O2 -Wall -Wextra -pedantic and a minimal D3D12 enum shim: exit0/PASS. This is portable policy validation, not a Windows/GPU execution.

The CL include traces name the intended current checkout graph header in both CPU and GPU builds. CPU trace uses mixed separators; normalizing separators identifies the same path. First wrapper manifest correctly remains FAIL, but CpuBuild and CpuRun each returned0 and cpu.log reports PASS. Second manifest explicitly reuses those results. No compiler error/warning lines found in the supplied CPU/GPU build logs.

Generated NativeFrame SHA256 `D176A2FD376EECFB07B362E67B36DCD1DB5396B0F389BEF62A6EB5DA26B313DA`, production-shadow.inc `93CC0F7A98DDFB2164E629B4840DF3C468CB9E32526F6088BCA69080F53582F5`, and common csm-warp.exe `021491E38F25F2BA7DF0E37E6FBA4FED8D41ACA8AC667C57917D9FDE9DA3B8EF` are consistently recorded in report/manifests. Their bytes are not in this archive, so those hashes were not independently recalculated. Earlier ARCH-5b final v2 fixture-source packaging gap is unchanged; do not require a GPU rerun solely to attach it.

## Primary GPU evidence

Programmatically compared all six waterMain lines from each ARCH-5c log with its archived ARCH-5b reference: exact equality, including initial/resized outputs, 12 selected pixel results per adapter. Both reference files also match the successful candidate logs in the previously uploaded ARCH-5b ZIP byte-for-byte, and their hashes match source-preflight.json.

| Case | WARP | RTX 5070 Laptop |
| --- | --- | --- |
| section-1 | ffc08040 | ffc08040 |
| section-2 | ff3050a0 | ff3050a0 |
| wrong UNORM t4 | ff7898d0 | ff7898cf |

Single/multi, both sections and resize match the same-adapter reference. Both logs contain Debug Layer + GBV PASS and zero expected clear-value warnings; no D3D12 error/warning diagnostic lines appear. Manifest records WaterBuildAndWARP=0, RTX=0 and ProvenanceAndParity=0. One-channel cross-adapter negative-control difference remains the known +/-1 oracle case, not a baseline/candidate mismatch.

Acceptance is restricted to the production waterMain ViewMode46 consumer on fixture geometry and uniform colors. It is not full-image, all-water-PSO, spatial filtering, real-scene, performance or general graph-lifetime acceptance. No Windows build or GPU test was run independently in this review environment. No newly rebuilt full game EXE is provided by this fixture-only gate.

## Storage

Parsed 63 samples in the two storage JSONL files. Maximum recorded ObservedPeakBytes=9,657,010 (9.209642 MiB), below the recorded authorized 33,554,432 bytes. Minimum sampled free C=187,724,136,448 bytes, D=138,287,415,296 bytes. commit-verification.json records retained run bytes7,269,643. These are measurements of monitored outputs/caches, not proof the overall >100GB workspace condition is resolved. The ARCH-5c exception ends here and does not authorize ARCH-1b builds or deletion.

## Next: Render Scene ARCH-1b

Use the existing local candidate above and existing CodeGraph for scoped caller/consumer navigation. No repeat ARCH-0 or water/PSO matrix.

Extract read-only objectParts range validation into GameDx12AuxGeometry.h near ObjectPoseRangeValid and connect it to the actual recorder. Validate the real local implementation first; the published R6 lambda and supplied intervening patches establish the starting contract, not independent access to the local commit.

Required invariants:

- Preserve existing generation, boneCount/kMaxBones, pose bounds, frame/session/epoch/registry checks. Do not silently relax validation while extracting the mesh range.
- Bounds check before subspan: firstMesh <= parts.size() and meshCount <= parts.size() - firstMesh. No unchecked firstMesh+meshCount arithmetic and no premature narrowing of size_t.
- A valid empty mesh range remains valid when all other guards pass, including firstMesh==size with count0; an invalid object/range remains rejected. Represent validity separately from span.empty(), e.g. a boolean predicate followed by subspan or an explicit result. Preserve the existing consumer's empty/no-draw behavior.
- Return only a borrowed immutable view of the existing storage. Keep mesh-handle order and repetitions, no copying/sorting/deduplication, allocation, registry replacement or extended lifetime. Preserve separate objectMesh handle/skin/bone compatibility checks.
- Extend the existing TestPoses/source-backed fixture to call the real helper and verify normal, empty, exact-end, past-end, oversized and overflow-like ranges, generation/pose failures, handle order/identity and unchanged source storage. Check serial/parallel/verify outputs against the same baseline. Do not test a duplicated stand-in implementation.
- Targeted MSVC CPU and affected native/feature-off compilation only as applicable. A pure range extraction does not require rerunning the water GPU matrix; any unexpected draw-membership/order/ABI change is a blocker for a behavior-preserving slice, not permission to change semantics.
- Observe the current storage policy; estimate any new outputs before building, do not roll over expired quota. Separate local commit and compact evidence; no new renderer features, cloud work, merge or issue closure.

Microsoft span ownership/reference: https://learn.microsoft.com/en-us/cpp/standard-library/span-class
