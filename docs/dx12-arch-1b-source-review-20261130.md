# ARCH-1b — ObjectPartsRange source review

Date: 2026-11-30. Tracker: #50. Documentation only. No production code changes, merge, issue closure, cleanup or new storage authorization.

## Decision

SOURCE and limited independent portable CPU checks: PASS WITH NOTES. No blocking defect found in the supplied range extraction. MSVC CPU, GR serial/parallel/verify, affected native/feature-off compilation and the local implementation commit remain pending. Do not label ARCH-1b or full ARCH-1 accepted before those gates. ARCH-1–5 remain PARTIAL; gameplay NOT RUN. Do not rerun the water GPU or full PSO matrix for this CPU-only extraction without a demonstrated affected GPU contract.

## Inputs and provenance

Reviewed exact uploaded `arch-1b-object-parts-range.patch`, `source-preflight.json`, `result.md`. Reported base: local `5f0ea195b87c57ae26cd7d2266695f8526b3230f` on `feature/dx12-arch-foundation`; remote branch lookup returned 404. Remote documentation HEAD checked before this review: `5af15648800e6b2ec454b39bdb3aa4e42285282a`. No independent access to the complete local checkout/ancestry.

| Input | Independently calculated SHA-256 |
| --- | --- |
| patch, 8311 bytes | `f55527f1dcfae0b50000fac14eadb7199757cb09993bae8372ff4e48869ad820` |
| source-preflight.json | `e9c2bca27c0f92e17907c08fe252da07a266d990430d56808b461a10134333f5` |
| result.md | `cf2357d255611779606b0f96d0279a19d5dea054e79b3b0c2f9167e8be037032` |

Patch: three files, +98/-5. Header/test old blob IDs match published R6 files; StaticScene old blob matches the retained cumulative ARCH-0–5a patch output. Reconstructed the exact AuxGeometry header from published R6 and applied the new hunks: old blob `679ddc128ed1e88a2bf4cf4af3c4ca51969431c4`, new blob `e8781dfdce54a36c51ab156b518bedd17b779b62`, new SHA-256 `c09ad78c0071821627a83e3e1ec71d33baffa1094bab51ea2be49ea5b0251945`. Full final StaticScene and full TestPoses source were not independently reconstructed.

All 11 canonical/extracted hash pairs in source-preflight.json match each other. This confirms the supplied record is internally consistent, not independent rehashing of the local fixture inputs, old serial/parallel/verify logs or GR library. Those bytes and the referenced run-windows.ps1 were not supplied in this handoff.

## Contract review

`ObjectPartsRange` returns `optional<span<const uint32_t>>`; nullopt rejects the object/range, an engaged empty span is valid. It preserves generation!=0, boneCount<=kMaxBones and the original ObjectPoseRangeValid checks. Mesh checks use `firstMesh <= size` followed by `meshCount <= size-firstMesh` before subspan, without unchecked sum or size_t narrowing.

The actual recorder calls the helper then `value_or(empty span)`. This deliberately preserves the old consumer's no-draw behavior for both rejection and a valid empty range; it does NOT propagate a new rejection reason through the entire pipeline. The distinction remains available at the helper API. Do not turn this compatibility adapter into an unrelated behavior change.

No copying, sorting, deduplication or allocation is introduced in the helper. The view borrows the original immutable handles; their storage must remain valid throughout existing GR consumers. The helper is not a replacement for surrounding session/epoch/registry identity guards or the separate objectMesh handle/skin/requiredBones checks. Those surrounding checks are reported unchanged and are outside the supplied StaticScene hunk.

## Independent portable tests

Compiled the exact hash-verified patched header with minimal type-only substitutes for DirectXMath, SurfaceMode and BoneLocalBounds. Ran the exact 85-line added TestPoses block on a synthetic valid Frame (not the complete engine fixture). Tested 2,079,000 combinations of generation, bone count, pose offset/count and mesh offset/count against both a separate wide-arithmetic oracle and the exact old consumer predicate/result. Includes UINT32_MAX, poseCount beyond UINT32_MAX, SIZE_MAX, empty storage, valid-empty at end, ordered duplicate handles and returned pointer/length.

Both g++ C++20 -O2 and clang++ C++20 with AddressSanitizer/UndefinedBehaviorSanitizer passed: 59,360 accepted cases, 4,327,213 checks per run; no sanitizer diagnostics. These runs do not replace MSVC, actual DirectXMath/engine compilation, snapshot production, GR execution or gameplay acceptance. They do not establish ABI or performance improvement.

## Minimal remaining Windows gate

After explicit owner storage approval, run one source-backed production CPU fixture and poses serial/parallel/verify. Compare the retained original pose oracle (IDs, bones, poses_hash, center), not whole stdout, because the new test deliberately adds a PASS line. Verify GR mismatches=0 and include provenance of the real header. Perform the reported targeted native StaticScene/GameVisuals and feature-off device compilation using actual project flags; do not describe translation-unit checks as a full feature-off link or game acceptance.

No new algorithm work is requested. Preserve existing identity checks, snapshot lifetime and draw membership. Commit the three-file behavior-preserving slice locally only after applicable gates, with exact patch/source hashes and primary logs. Unexpected membership, ordering or ABI changes are blockers, not scope expansion.

## Budget boundary

Owner-supplied measurement: 128,418,963,551 bytes (128.42 decimal GB / 119.60 GiB), 51,181 files in 72 temporary directories; existing 100GB limit exceeded. Requested additional exception 64 MiB, expected retained outputs about38 MiB, stated stop threshold52 MiB. The 12 MiB margin is a proposed guard, not proof of a hard peak cap; include temporary outputs/PCH/PDB/cache growth and reserve sufficient headroom before each child process.

A narrowly scoped 64 MiB exception is technically reasonable to recommend, but this review does not grant it on behalf of the owner or renew previous expired exceptions. Windows remains HOLD until approval. No automatic deletion or full engine/GPU rebuild. Inventory/storage normalization is separate work and must not delete active references.

## References

- [Prior ARCH-5c acceptance and ARCH-1b scope](dx12-arch-5c-acceptance-arch-1b-20261130.md).
- [Microsoft span: non-owning contiguous view](https://learn.microsoft.com/en-us/cpp/standard-library/span-class).
- [Microsoft optional: contained value and value_or](https://learn.microsoft.com/en-us/cpp/standard-library/optional-class).

Central `docs/08-roadmap.md` is not modified by this review file. Its previously pending synchronization remains separate; no claim that central NEXT/status rows have been updated.
