# ARCH-5b / ARCH-5c — independent evidence review

Date: 2026-11-30. Related tracker: #50. This is a docs-only review, not a production merge or owner gameplay acceptance. Central roadmap HEAD checked before review: `ed15ddebd52f0fc8894b297d3e31483af003cf4a`; concurrent V work remains unchanged.

## Decision

ARCH-5b: targeted GPU evidence review PASS WITH NOTES for the tested production water shader consumer. ARCH-5c: SOURCE and portable CPU PASS WITH NOTES; Windows BUILD / WARP / RTX remain NOT RUN. ARCH-1–5 remain PARTIAL; gameplay NOT RUN. No new storage exception, deletion, merge or issue closure is authorized by this report.

## Evidence and provenance

Received and directly inspected `result.md`, `ARCH-5b-primary-logs.zip`, and `arch-5c-backbuffer-read.patch`.

| File | Independently calculated SHA-256 |
| --- | --- |
| ARCH-5b-primary-logs.zip | `869b567f3ebc52619b72be31663483e8c333ca041dc42c7a681778c534bfcc52` |
| result.md | `1dc93883c4887d4d6563dae2deac43c3302a26d6c521dcf0a33a55720b3ab252` |
| arch-5c-backbuffer-read.patch | `ec2537176e469aaf59339853483f4bd12a96aeaef69efaddce5d09af8cbbfce4` |

ZIP CRC passed: 15 entries, 561298 uncompressed bytes. Archived result.md matches the separate upload byte-for-byte. Reported fixture commit: `25ec8e96a7615cc8247dfad398f60ec302aea072`; compared implementation refs: baseline `16686ae3aabfec2336cd329ed5c4c099add42869` and candidate `6e260ab024e0a47b1dbf8287f3c1c4195ad6076f`. Remote `feature/dx12-arch-foundation` lookup returned 404; local commit/tree ancestry is not independently verified.

The successful final fixture patch `arch-5b-water-consumer-v2.patch` is referenced but is NOT inside the supplied ZIP. Manifest records SHA-256 `82B1F8C63BD42BF0C0FC7C6DC3786A90D458E71C53A357BFD72EFE9ABBC5394C`; the earlier available patch has a different hash, `d2f4708300e6589f43e034d259bdb4dfd7bc775c7232b131cbdbe6297bfa7a04`, and is the first failing fixture. Final fixture/header changes, generated sources and EXE bytes cannot be independently rehashed from this package. Include final v2 patch or publish the approved source checkpoint in the next evidence handoff; no GPU rerun solely for packaging.

## ARCH-5b primary log checks

Compared candidate `water-parity-02/candidate/{warp,rtx}.log` with baseline retry `water-parity-03/{warp,rtx}.log` programmatically. All six waterMain lines per adapter match exactly, with initial and resized readbacks: 12 compared pixel values per adapter. These are selected fixture pixel values, not an independently compared full image or general water rendering result.

| Case | WARP baseline = candidate | RTX baseline = candidate |
| --- | --- | --- |
| section-1 | ffc08040 | ffc08040 |
| section-2 | ff3050a0 | ff3050a0 |
| wrong-unorm | ff7898d0 | ff7898cf |

Single/multi and initial/resized outputs match. Both adapters' successful logs end with production-water-consumer and Debug Layer + GBV PASS markers, zero reported expected clear-value warnings. Candidate exit0 and both baseline retry exit0 are recorded in manifests. Baseline retry reuses the already built executable by path; its recorded SHA-256 is `623A54E6D9467596C054D240D8EA794E8FC8792A314B7931756D279C97536553`. Candidate recorded executable SHA-256 is `F27B761C0122DC4707C11E4684E00E386B821F795118DB61A37A8513AA7217B2`. Binary identity is manifest-backed, not independently rehashed.

Scope is production waterMain, ps_5_0 banked shader ABI, ViewMode46, synthetic geometry, t4 sRGB input and s1 sampler. A fixture-specific root signature/CBV binding is used; this does not establish parity of every game root signature, all material techniques, nonuniform spatial filtering, real scene water, HDR or performance. The one-level difference in the negative control between adapters is not a same-adapter mismatch and stays within the stated +/-1 oracle.

First attempt correctly failed despite matching target pixels: primary log contains message961, ROOT_DESCRIPTOR_ACCESS_OUT_OF_BOUNDS, for a root CBV. Report says the successful fixture switches to a bounded 768-byte descriptor-heap CBV. Successful reruns do not establish the original diagnostic's underlying cause; final source delta is not supplied. First baseline WARP attempt has no readback and manifest exit -1, so it remains failed/interrupted, not PASS. A later successful retry supersedes it only for the tested parity gate. The earlier, separate WARP PSO GBV1 access-violation issue remains OPEN.

No Windows build or GPU execution was independently run in this review environment.

## Storage

Parsed all 909 samples in the three storage JSONL files. Observed peak is 21516986 bytes = 20.52019691467285 MiB, below the authorized 256 MiB for ARCH-5b. Maximum reported positive growth of the monitored shared cache paths is zero. Minimum sampled free space: C 187731013632 bytes; D 136993222656 bytes. These are sampled measurements of listed directories and caches, not a proof of total workspace size or an unsampled absolute peak.

The previous >100GB workspace condition is not cleared by this small increment. The one-off ARCH-5b exception does not transfer to ARCH-5c. Before any new Windows build/GPU task, use an owner-approved budget or an owner-approved inventory/cleanup that restores compliance. No deletion of baseline, final binaries, PDBs, source patches or primary evidence is authorized here.

## ARCH-5c source and portable CPU checks

Patch has three files, +53/-6. Reconstructed exact ARCH-5a GameDx12PassGraph.h and test-f43-pass-graph.cpp from the retained cumulative patch, then applied the supplied ARCH-5c hunks without fuzz. Both old and new Git blob IDs match. Final hashes:

- GameDx12PassGraph.h Git blob `d9daed6486eea8a48f765b9c7d52bcec2f85c558`, SHA-256 `f0dfde13479cd22d565bf8e068a14463ee869839cc30fc3d5c199ab30f2c6c48`.
- test-f43-pass-graph.cpp Git blob `195f44ef75fdbbe29003a82168207f00135ff8eb`, SHA-256 `f2feafb817ad9a80156d6d04706aa8389430021a223b2f7eacd900b68bfd119c`.
- NativeFrame old blob matches retained ARCH-5a `f0016943182facec9092c8a897cfdea693ad7913`; reviewed its exact hunks, did not reconstruct its full final file.

Compiled and executed the exact patched CPU fixture with g++14.2, C++20, -O2 -Wall -Wextra -Werror and a minimal D3D12 enum shim. All six constexpr test groups passed. Additional independent tests passed: External emits no barriers but still rejects unordered RAW/WAR/WAW, undefined read, invalid access state and mismatched read states; ordered write/read and lifetimes remain valid. This is portable CPU validation, not an MSVC/native-runtime build or hardware test.

Copy declares a read of an initially defined external current backbuffer in COPY_SOURCE and writes graph-owned opaqueColor in COPY_DEST. Water declares only opaqueColor shader read. The two generated transitions remain for opaqueColor only. NativeFrame still records physical backbuffer transitions, CopyResource from this call's color resource and all fence/submission work. External means another state owner, not absence of dependency validation.

This is a per-section imported input contract, NOT whole-frame resource versioning or a general resource binding validator. The graph cannot by itself prove that NativeFrame imported the latest physical contents or performed the external transition. Existing order and two-section consumer tests establish that narrow runtime contract. NoPass final-transition lifetime and partial-write semantics from ARCH-5a remain separate expansion gates; do not extend retirement/aliasing or ordinary partial raster writes until addressed.

## Minimal next work

Under the existing budget rules: package the final ARCH-5b v2 fixture source and inventory the minimal additional build output needed for ARCH-5c. Once storage is permitted, run MSVC CPU graph tests and one current fixture build against the exact ARCH-5c working source; do not accidentally pass `WaterSourceRef=6e260ab0` and retest ARCH-5a. Record generated NativeFrame and graph header hashes. Compare its two-section production-water output to the retained ARCH-5b same-adapter baseline on WARP and RTX with validation, single/multi, resize and negative control. Reuse unchanged baseline executable and evidence; no full engine/PSO matrix rebuild solely for this small slice. Commit ARCH-5c locally only after applicable gates, then stop expanding this water fixture and select the next behavior-preserving scene/material/pass extraction from ARCH-0. No new particle/HUD/sky features in this task.

## API references

Microsoft resource barrier/state responsibility: https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12

Microsoft message961 definition: https://learn.microsoft.com/en-us/windows/win32/api/d3d12sdklayers/ne-d3d12sdklayers-d3d12_message_id
