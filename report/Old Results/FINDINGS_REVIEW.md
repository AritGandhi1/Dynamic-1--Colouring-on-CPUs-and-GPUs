# Review of all findings: naive vs G1 (Ghaffari–Koo) vs BCHN

Written 17 Nov 2026. This brings together every test we have run so far. The detailed tables are in `OPS_TIMING_REPORT.md` (sections 1–11), `dyncolor/README.md`, `dyncolor/results/summary.md` and `orientation-g1/orientation-g1/docs/BENCHMARK_REPORT.md`. Every number here comes from one of those files.

## The short answer

| situation | fastest | by how much |
|---|---|---|
| CPU, random updates, one at a time | **naive** | G1 is 1.1–2.3× slower, about equal on Flickr |
| CPU, real timestamped streams | **naive** | G1 is 1.2–1.8× slower |
| CPU, total time spent only on fixing clashes | **G1** (almost always) | up to 29× less than naive |
| CPU, updates built to make naive clash at big hubs | **G1** | 10.7× faster overall on a 3.46M-edge hub graph |
| GPU (batches), social graphs (Slashdot, Flickr) | **G1** | 1.2–5.2× faster than GPU naive |
| GPU (batches), road network | **naive** | 1.4–2.0× faster than GPU G1 |
| G1 vs BCHN, anywhere | **G1** | 1.0–4.8× faster |
| fewest colours | **naive** (or recolouring from scratch) | e.g. 54 vs 2,553 on Slashdot |

**In one sentence:** naive is fastest on normal data when updates come one at a time, but G1 wins when clashes at big hubs pile up, whether because the updates are hostile or because many updates are handled together on a GPU. G1 is better than BCHN in every test.

## 1. What was compared

**Methods:**
- **Naive:** on a clash (an inserted edge whose two ends have the same colour), the larger-id end takes the smallest colour none of its neighbours use. It is simple, has no speed guarantee, and uses few colours.
- **G1:** Ghaffari & Koo's algorithm. Each vertex gets a random level once. Colours are random from 0..Δ, and a table counts the colours of the lower-level neighbours. It has a speed guarantee.
- **BCHN:** Bhattacharya, Chakrabarty, Henzinger & Nanongkai. Vertices are kept in levels by degree. We ran β = 25 (the paper's setting, which leaves every vertex on one level) and β = 2 (more levels, which is outside the paper's proven range).
- **Static:** colour the whole graph again from scratch.

**Graphs:** Slashdot (504k edges, Δ = 2,552), Flickr (2.32M, Δ = 5,425), roadNet-CA (2.77M, Δ = 12). The older cloud run also used cit-Patents (16.5M) and graph500 (31.7M, Δ = 107,400). There are also 5 real timestamped streams (email-Eu, MathOverflow, AskUbuntu, SuperUser, Wiki talk) and 2 graphs built for section 6.

**Machines:**
- Your laptop (Intel i5-1235U, one pinned core): sections 3–6.
- A cloud CPU VM: the older 5-graph run and the orientation-g1 work.
- Google Colab (Tesla T4 GPU and a Xeon 2.0 GHz CPU): section 7.

Numbers from different machines should not be compared with each other directly.

**Correctness:** every run in every test passed a full check at the end. The colouring was proper, and for G1 and BCHN the internal tables were also rebuilt and compared. That is 88 runs (old CPU), 45 (laptop CPU), 120 (streams), 2 × 48 (clash timing), 36 (clash-heavy) and 90 (GPU). The CPU code also passes 152 checks after every single update, including under memory-error checkers.

## 2. Earlier work: orientation and parallel G1 (`orientation-g1/`)

This was the first BTP piece. It has a batch-dynamic low out-degree orientation (Blelloch et al.) and a batch-parallel G1, written so they can compile for a GPU.

- **No GPU was used.** All numbers come from the OpenMP build on a 4-core cloud Xeon. The CUDA build compiled but was never run.
- **Orientation:** updating was much faster than recomputing, 168× to 12,056× at batch size 100, falling to 8.6×–35× at batch 1,000,000. The out-degree bound held on every graph (e.g. 9 vs a bound of 20 on roadNet).
- **Parallel G1 vs recolouring from scratch:** faster for small and medium batches (17×–569× at batch 100). It falls to about 1× somewhere between 2% and 30% of the edges.
- **Parallel G1 vs parallel naive:** G1 was usually **slower** (0.2–0.8× naive's speed). It was faster only at some batch sizes on Flickr and graph500 (1.2–1.8×). This is the same pattern as the one-at-a-time CPU results.
- **Colours:** G1 used about Δ+1 colours (2,553 on Slashdot, 107,400 on graph500). Greedy used about 38 and 240.

## 3. CPU, one update at a time, random updates

From the older cloud run (5 graphs) and the newer laptop run (3 graphs, inserts and deletes timed apart). The setup: 90% of edges added first, then 200,000 random updates (half inserts, half deletes).

**Time per update (µs), older cloud run:**

| graph | naive | G1 | BCHN β=2 | BCHN β=25 |
|---|---|---|---|---|
| roadNet-CA | 0.53 | 0.60 | 1.16 | 1.20 |
| Slashdot | 0.19 | 0.33 | 1.19 | 0.46 |
| Flickr | 0.35 | 0.33 | 1.60 | 0.76 |
| cit-Patents | 0.45 | 1.02 | 1.63 | 1.04 |
| graph500 | 0.42 | 0.94 | 2.71 | 1.00 |

**Laptop run, insert / delete (µs):**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 0.13 / 0.27 | 0.28 / 0.51 | 0.27 / 0.59 | 0.81 / 1.03 |
| Flickr | 0.17 / 0.41 | 0.22 / 0.29 | 0.36 / 0.86 | 1.06 / 1.26 |
| roadNet-CA | 0.45 / 0.47 | 0.53 / 0.39 | 0.85 / 1.03 | 0.80 / 0.99 |

**Findings:**
- **Naive is fastest** almost everywhere. G1 is faster than naive only on some deletes (Flickr, roadNet-CA) and roughly ties on Flickr in the old run.
- **G1 beats BCHN almost everywhere:** 1.6–4.8× against β = 2, 1.0–2.3× against β = 25. BCHN's levels cost time and gave no benefit on these graphs.
- **Every method takes about 1 µs or less per update.** The differences are real, but small in absolute terms.
- **Colours:** naive uses 6–349, G1 and BCHN use Δ+1 (13 to 107,401), and recolouring from scratch uses 5–232.
- **Recolouring from scratch** only becomes cheaper than updating for batches above about 13,000 to 3.8 million updates, depending on graph and method.

**Why naive wins here:** random updates almost never cause expensive clashes, and naive does very little work on an update without a clash. G1 and BCHN do extra bookkeeping on every update (hash-table counts, level checks, random refresh draws), even when nothing clashes.

## 4. CPU, real timestamped streams

The 5 SNAP temporal graphs, with edges added in time order. An edge is deleted once it has been unused for 30 or 365 days.

- **Naive is still fastest:** G1 is 1.2–1.4× slower on inserts and 1.3–1.8× slower on deletes. The one exception is deletes on email-Eu (30 days), where G1 is a bit faster.
- **G1 beats BCHN everywhere:** 1.1–1.6× on inserts, 1.4–2.2× on deletes (against β = 25).
- **Naive clashes far more often** (7–16% of inserts against under 0.5% for G1), but most clashes are at vertices with few neighbours, so they stay cheap on average.
- **Naive's biggest single fix:** it once looked at **27,316 neighbours** for one insert (Wiki talk, 365 days). When naive was changed to recolour the smaller-id end, the biggest fix grew to 89,599 neighbours. The average time did not change.

## 5. CPU, timing only the clash-fixing step (run twice)

This test timed only the step that fixes a clash, using the CPU's cycle counter. The whole test was then repeated to check the numbers.

**Average time to fix one clash (µs), random updates, first run:**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 0.195 | 9.98 | 7.01 | 7.50 |
| Flickr | 0.411 | 13.40 | 41.66 | 36.96 |
| roadNet-CA | 0.065 | 0.44 | 1.05 | 1.07 |

**Total time spent fixing clashes (ms), selected:**

| graph | naive | G1 | BCHN β=25 |
|---|---|---|---|
| Slashdot (random) | 0.57 | 0.23 | 0.12 |
| roadNet-CA (random) | 2.08 | 2.87 | 6.78 |
| SuperUser 365 d | 4.13 | 0.63 | 0.98 |
| Wiki talk 365 d | 22.28 | 0.79 | 0.13 |

**Findings:**
- **One naive fix is cheap:** about 7–700× cheaper than one G1 fix. Naive reads neighbour colours in a straight line through memory. G1 and BCHN update a hash table for every neighbour they touch, which is slow.
- **G1's slowest single fix was worse than naive's:** up to 0.9 ms on Wiki talk, against naive's slowest of under 0.08 ms. So on the CPU, G1 did not have a smaller worst case in practice.
- **Naive has 5–12,000× more clashes**, so **G1's total clash time is lower** on every graph and stream except roadNet-CA (up to 28–29× lower).
- **Clashes are a tiny part of the total.** On Wiki talk (365 days), naive spent 22 ms on clashes out of about 0.89 s. That is why naive still wins overall.
- **The rerun matched:** the clash counts were identical, the averages and totals moved by about 2% (46 of 52 within ±10%), and every conclusion held. Only the slowest-single-fix numbers moved a lot (−56% to +115%), because each is one measurement.

## 6. CPU, graphs built so that naive keeps clashing at big hubs

Each update adds an edge from a big hub to a vertex with the same colour as the hub in naive's colouring, then removes it. So every insert forces naive to look at all the hub's neighbours. The update list was worked out in advance by running naive, and it does not depend on G1's or BCHN's random choices. **This is a worst case built on purpose for naive.**

**Total time, build + updates (s):**

| graph | updates | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|---|
| Hub graph (3.46M edges, hubs with about 39,000 neighbours) | 500k | 16.76 | **1.57** | 2.10 | 3.01 |
| Flickr | 500k | **0.57** | 0.68 | 0.77 | 2.42 |
| Flickr | 2M | 1.19 | **0.75** | 0.88 | 2.58 |

**Findings:**
- **On the hub graph, naive loses clearly:** 10.7× slower than G1 and 8.0× slower than BCHN β = 25. Each forced fix costs naive 31 µs. G1 and BCHN stay at about 0.03 µs per update, because random colours almost never clash with these updates.
- **On Flickr the hubs are smaller (at most 5,426 neighbours),** so naive only falls behind after about 800,000 updates. Its faster build covers the slower updates until then.
- **Naive is still faster at building the graph** in every case.
- Under this attack naive also used more colours (577 on Flickr instead of 259).

## 7. GPU (Colab Tesla T4), batches of updates

The new GPU versions of naive and G1 (`dyncolor/src/gpu_bench.cu`) handle a batch of updates together. All deletes, then all inserts, then every clashing vertex recolours at the same time. Any new clashes between neighbours that changed together are fixed in further rounds. The CPU comparison runs the normal one-at-a-time versions on the same Colab machine.

**Time per update (µs):**

| graph | batch | naive GPU | G1 GPU | faster |
|---|---|---|---|---|
| Slashdot | CPU (1 at a time) | 0.280 | 0.373 | naive |
| | 1,000 | 0.177 | 0.080 | G1 2.2× |
| | 100,000 | 0.016 | 0.008 | G1 2.0× |
| Flickr | CPU (1 at a time) | 0.413 | 0.506 | naive |
| | 1,000 | 0.538 | 0.103 | G1 5.2× |
| | 100,000 | 0.049 | 0.021 | G1 2.3× |
| roadNet-CA | CPU (1 at a time) | 0.734 | 0.866 | naive |
| | 1,000 | 0.093 | 0.161 | naive 1.7× |
| | 100,000 | 0.009 | 0.014 | naive 1.5× |

**Findings:**
- **On Slashdot and Flickr, G1 beats naive on the GPU at every batch size (1.2–5.2×).** This is the reverse of the CPU result, and it matches the prediction made before the test.
- **Why:**
  - Naive clashes on 3–4% of inserts, so almost every batch needs a fix round. In that round, one thread may look at 1,300–2,400 neighbours on its own, and the whole batch waits for it.
  - With big batches naive also needs up to 5 rounds, because neighbours fixed together pick the same smallest colour and clash again.
  - G1 rarely clashes and needs at most 1 round on these graphs.
- **On roadNet-CA naive still wins on the GPU** (1.4–2.0×). There are no hubs (at most 12 neighbours), so no thread is slow. G1 needs up to 3 rounds here, because one recolour can force a higher-level neighbour to recolour too.
- **Speed-up over the CPU:** at batch 100,000, G1 is up to 46× faster than its own CPU version, and naive up to 80×. Batches of 100 are no faster than the CPU, because each batch has a fixed start-up cost.

## 8. Speed-ups at a glance

"A is N× faster than B" = B's time ÷ A's time, on the same machine. Middle value of the seeds.

**Updating vs recolouring from scratch**

| what | speed-up |
|---|---|
| Orientation, batch-dynamic vs recompute (orientation-g1, CPU threads) | 168–12,056× at batch 100; 8.6–35× at batch 1,000,000 |
| Parallel G1 vs static recolour (orientation-g1, CPU threads) | 17–569× at batch 100; about 1× at 2–30% of the edges |
| One-at-a-time updates vs recolour from scratch (CPU) | updating is cheaper up to batches of about 13,000 to 3.8 million updates |

**G1 vs BCHN (CPU)**

| what | speed-up of G1 |
|---|---|
| random updates, against BCHN β=2 | 1.6–4.8× |
| random updates, against BCHN β=25 | 1.0–2.3× |
| real streams, against BCHN β=25 | 1.1–1.6× (inserts), 1.4–2.2× (deletes) |

**Naive vs G1 (CPU, one at a time)**

| what | result |
|---|---|
| random updates | naive 1.1–2.3× faster (about equal on Flickr) |
| real streams | naive 1.2–1.4× faster on inserts, 1.3–1.8× on deletes |
| total time fixing clashes only | G1 up to 29× less than naive (all graphs except roadNet-CA) |
| one single clash fix | naive about 7–700× cheaper |

**Updates built to make naive clash at hubs (CPU)**

| graph | G1 over naive | BCHN β=25 over naive | BCHN β=2 over naive |
|---|---|---|---|
| Hub graph, 500k updates (total time) | **10.7×** | 8.0× | 5.6× |
| Hub graph, update phase only | about 900× | about 900× | about 860× |
| Flickr, 500k updates (total time) | 0.84× (naive wins) | 0.74× | 0.23× |
| Flickr, 2M updates (total time) | **1.6×** | 1.35× | 0.46× |

**GPU (Colab T4), batch of 100,000 updates**

| graph | naive GPU vs naive CPU | G1 GPU vs G1 CPU | best GPU vs fastest CPU method | G1 GPU vs naive GPU |
|---|---|---|---|---|
| Slashdot | 17.5× | 46.0× | **35×** (G1) | G1 2.0× faster |
| Flickr | 8.5× | 24.3× | **20×** (G1) | G1 2.3× faster |
| roadNet-CA | 79.8× | 62.3× | **80×** (naive) | naive 1.5× faster |

Other GPU points:
- **G1 over naive on the GPU:** on Slashdot and Flickr, G1 is faster at every batch size, 1.2–5.2×. On roadNet-CA, naive is faster, 1.4–2.0×.
- **Building the graph:** the GPU is 4.5–49× faster than the same method on the CPU.
- **Batches of 100:** no speed-up (0.2–1.1×).

## 9. Overall conclusions

1. **On normal data, one update at a time, use naive.** It is the fastest and uses the fewest colours. Its rare big fixes are too rare to matter on average.
2. **G1 is the better of the two "guaranteed" algorithms.** It beat BCHN in almost every test, and BCHN's levels only added cost.
3. **G1's advantage is avoiding clashes, not fixing them cheaply.** One G1 fix is slower than one naive fix, but G1 has thousands of times fewer clashes. That only pays off when clashes are costly and common:
   - hostile updates aimed at big hubs (section 6), and
   - batch processing on a GPU, where every batch waits for its slowest fix (section 7).
4. **The cost of G1 and BCHN is colours.** They use Δ+1 colours (e.g. 2,553 against naive's 54 on Slashdot, 107,401 against 349 on graph500). If few colours matter, an extra colour-reduction step would be needed.
5. **For very large batches, recolouring from scratch can be cheaper** than any dynamic method (above about 13,000 to 3.8 million updates on the CPU, depending on graph and method).

## 10. Corrections and honest limits

**Corrections made along the way:**
- **The 89,599 claim.** In the first write-up of the clash-only timing, I wrote that naive's 89,599-neighbour fix took under 80 µs. That was wrong. The 89,599 came from the smaller-id test in section 4, which the clash test did not use. "Under 80 µs" is naive's slowest fix in the clash test itself, and the biggest naive fix with the normal rule looked at 27,316 neighbours. `OPS_TIMING_REPORT.md` section 8 has been corrected.
- **Rounded ratios.** Ratios in the text are rounded; for example "7 to 700×" is really 6.8× to 698×.

**Limits of the tests:**
- **Machines differ.** The laptop, the cloud VM and Colab have different CPUs. Compare numbers only within one test.
- **Seeds:** 3 seeds and the middle value are used for most tests, and most cells vary by about ±10%. The older cit-Patents and graph500 runs used 1 seed.
- **Slowest-single-update numbers are noisy.** One interruption from Windows can inflate a maximum.
- **The timer adds about 0.01 µs per clash fix.** That makes naive's tiny fixes (0.03–0.4 µs) look slightly slower, not faster.
- **Section 6 is a built worst case.** It shows what can happen, not what usually happens.
- **cit-Patents and graph500 were not run on the laptop** (they need 2–7 GB of memory, and only about 3 GB was free). They appear only in the older cloud run, and not in the GPU test.
- **The GPU test has no BCHN version.** We only built GPU naive and GPU G1.
- **GPU timings include sending each batch to the GPU and waiting for it.** The GPU G1 uses a hash table for its colour counts, not the special constant-time structure in the paper.
- **GPU naive uses one thread per vertex.** Splitting a big hub's work across many threads might help naive on the GPU. This was not tried.
- **G1 and BCHN run with their parameters as in the papers.** BCHN β = 2 is outside the paper's proven range and is included only to see the effect of levels.
- **No earlier implementation of either full algorithm was found** to compare against, but that search was not exhaustive.

## 11. Final summary

- **What we built:** sequential C++ versions of naive, G1 and BCHN, all checked after every update. Also a batch-dynamic orientation and parallel G1, and new GPU versions of naive and G1, run on a real GPU (Tesla T4).
- **What we found:**
  1. On normal data, one update at a time, **naive is the fastest** (1.1–2.3× faster than G1) and uses the fewest colours.
  2. **G1 is the best "guaranteed" algorithm.** It is 1.0–4.8× faster than BCHN, and BCHN's levels only add cost.
  3. **G1 wins when clashes at big vertices pile up.** It is 10.7× faster than naive on a graph built to make naive clash at hubs, and 1.2–5.2× faster than naive on the GPU on social graphs. The reason: G1 almost never clashes, while naive clashes often and each clash at a hub is slow (on a GPU, the whole batch waits for it).
  4. **The GPU is much faster than the CPU for big batches:** up to 35× (Slashdot), 20× (Flickr) and 80× (roadNet-CA) over the fastest CPU method, but no faster for batches of 100.
  5. **Updating beats recolouring from scratch** for small and medium batches, by up to thousands of times.
- **The price of G1 and BCHN:** Δ+1 colours (e.g. 2,553 vs naive's 54 on Slashdot).
- **Recommendation:**
  - Use **naive** for one-at-a-time updates on normal graphs when few colours matter.
  - Use **G1** when updates come in big batches on a GPU, when the graph has big hubs, or when you need protection against bad update patterns.
  - Use **recolouring from scratch** for very large batches.
- **Caveats in one line:** numbers are from 3 different machines, the hub test is a worst case built on purpose, there is no GPU BCHN, and the two largest graphs were only run on the older cloud CPU.

## 12. Where everything is

| what | file |
|---|---|
| all detailed tables (sections 1–11) | `OPS_TIMING_REPORT.md` |
| older 5-graph CPU run | `dyncolor/README.md`, `dyncolor/results/summary.md` |
| earlier orientation + parallel G1 work | `../orientation-g1/orientation-g1/docs/BENCHMARK_REPORT.md` |
| CPU code (naive, G1, BCHN) | `dyncolor/include/` |
| GPU code and Colab notebook | `dyncolor/src/gpu_bench.cu`, `dyncolor/gpu_colab.ipynb` |
| clash-heavy test | `dyncolor/src/adversary_bench.cpp`, `dyncolor/run_adversary_bench.sh` |
| raw results | `dyncolor/results/*.csv` |
