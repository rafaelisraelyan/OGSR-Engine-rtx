# V-ENV-06B-04A–04D — независимое ревью (2026-12-03)

## Решение

**04A: reproduced spatial quality FAIL. 04B–04D: NOT RUN / blocked by 04A.** Закрыть испытанный угловой Sky Cache, не продолжать подбор фильтров/плотностей в этом пакете. Это не доказательство невозможности любого небесного кэша и не результат теста частоты обновления. Последняя принятая основа — 03A поверх 02E; A0/FIX-01 default, B0/02E opt-in. R2 guard reuse остаётся quality-only reference, NO BENEFIT. Все прежние численные FAIL/INCOMPLETE и ограничения production сохраняются.

Владелец уточнил приоритет: завершить только короткие проверки camera-centric cloud transport в той же сборке, затем V-ENV-07 cloud-to-ground shadows и V-ENV-08 integration при выполнении существующих зависимостей. Не начинать новые большие циклы standalone-оптимизаций. Это ревью не разрешает source merge, изменение default, игровой порт или автоматическое прохождение прежних гейтов.

## Воспроизводимость

- Архив `V-ENV-06B-04A-04D-review.zip` 4,858,950 B, SHA256 `b4b75a353b2b55be6c2f6f16ec3f6ce78042ed593130ce3ee40a734fd5032060`. 195 файлов, CRC PASS, 194/194 hashes verified; unique safe paths and complete manifest.
- `node verify-review.cjs` on Node 22.16.0/Linux: exit 0, four offline replays match, freeze hashes verified. Overcast error reproduced .34524956345558167. Exit 0 means successful reproduction, not quality PASS. Protocol timestamp not independently verified.
- 128 supplied raw/source/patch files byte-compared with original 02E, 03A–03D and 06B-01 archives, all match. Actual git apply of retained 02E cumulative then 03A incremental reproduces 6/6 and 5/5 supplied postimages. The new offline patch reconstructs score-angular.cjs exactly. No new shader patch, GPU product or game source change.
- Separate NumPy evaluator of all ten scene/stride combinations: 13,682 accepted sky samples, no accepted ground, all six L/T channel absolute max/RMS/p95 statistics agree within 2.50e-16. Author Node replay covers other recorded metrics and controls; no new Windows/GPU execution.

## Main findings

| Case (denser supplied lattice) | T680 max error | T680 p95 | Accepted sky |
|---|---:|---:|---:|
| Overcast 64×28 | .3452495635 | .1670366453 | 884/896 |
| Cloud-off 64×28 | .0455179811 | .0433685780 | 884/896 |
| Day both 64×28 | .5498639345 | .2863751642 | 884/896 |
| Zero sources 64×28 | .5498639345 | .2863751642 | 884/896 |
| Interrupt 2 128×57 | .2493027747 | .0589362010 | 3456/3714 |

Limit max .035, p95 .0075. Both tested strides fail every physical development scene; no holdout run. Native and perspective use identical supplied physical inputs, different directions. In Overcast (24,3), T reference .8065698147, predicted .4613202512. In day_both (24,10), reference .6268331409, largest of four taps .2154040933; any convex mix has error at least .4114290476. This is stronger evidence than merely a poor choice of bilinear weights for that witness. Fine lattice in the tested scope still very coarse (64×28 covers 360×135°, ~5.625×4.821°). No inference of universal failure at higher angular sampling or different cache representations. Actual cadence quality/speed 1/2/4/5 NOT RUN; physical tiny-loss class NOT COVERED.

Historical 14 slow-frame timings independently recalculated from uint64: mean .522128 ms, p50 .523456, p95 .5310576, max .531328. RTX 5070 Laptop, 128×72 perspective primary transport; not full EXE FPS. No new cache timing/GBV. Full transition GBV stays INCOMPLETE. Historical A0/B0 4.477798e-5 vs 3.1e-5 FAIL, weak-L FAIL, REF-01 D INCONCLUSIVE retained.

Storage author scans sum monitored C:/D: roots to 145652106044 B; report states owner granted storage exception, while included earlier storage RUN.md records STORAGE BLOCKED before exception. This is documentary evidence, not independent disk scan or confirmation of a new persistent limit. Respect current actual owner-approved storage policy and do not delete files. No new build executed for 04A.

## Next decision — short only

Prefer one targeted same-build check rather than a new cache system: measure original view and shadow work for selected Clear/Partly/Overcast/RainSF scenes. Existing SharedCloudSpan already bounds the layer and SharedCloudAt rejects zero extinction; inspect potential conservative per-midpoint rejection without changing the existing air/cloud grid. If no inexpensive proof of zero exists, drop that experiment. A separate cheap test of existing shadow-step control (actual baseline e.g. 6 vs 3, not new physics) may establish a quality/performance tradeoff without new PSO or volume cache if available. Preserve exact baseline and compare linear L/T/tau and visual details under same inputs; no density cutoff or permanent change on author PASS. Do not promise improvement. Then transition to V-ENV-07 at owner decision, irrespective of negative optimization result, subject to existing gates; no automatic V-ENV-08. Central roadmap and engine sources unchanged.
