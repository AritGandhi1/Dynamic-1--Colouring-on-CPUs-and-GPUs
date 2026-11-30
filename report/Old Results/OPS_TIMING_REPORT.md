# Time per operation: BCHN vs G1 vs baseline

Measured on your laptop on 17 Nov 2026. All numbers are new runs, not copied from older results.

**Compared:**
- **G1**: Ghaffari & Koo colouring.
- **BCHN**: Bhattacharya et al. colouring. We ran two settings: β = 25 (the paper's setting, all vertices end up on one level) and β = 2 (more levels).
- **Naive**: the best simple baseline we have. On a clash, one endpoint takes the smallest free colour.
- **Static**: colour the whole graph again from scratch (CSR build + greedy). This is the "rebuild" baseline.

**Setup:**
- Intel i5-1235U laptop, 1 thread, pinned to one CPU core at high priority.
- 3 graphs, 3 seeds each. The tables show the median of the 3 seeds.
- First, 90% of each graph's edges are added one at a time to an empty graph ("build").
- Then 200,000 updates: 100,000 edge insertions and 100,000 edge deletions, each one timed by type.
- All 45 runs passed the full correctness check at the end.

Times are in **µs** (microseconds, millionths of a second) unless a table says otherwise. Lower is better.

## 1. Insert one edge (µs)

| graph | naive | **G1** | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 0.13 | **0.28** | 0.27 | 0.81 |
| Flickr | 0.17 | **0.22** | 0.36 | 1.06 |
| roadNet-CA | 0.45 | **0.53** | 0.85 | 0.80 |

## 2. Delete one edge (µs)

| graph | naive | **G1** | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 0.27 | **0.51** | 0.59 | 1.03 |
| Flickr | 0.41 | **0.29** | 0.86 | 1.26 |
| roadNet-CA | 0.47 | **0.39** | 1.03 | 0.99 |

## 3. Build: creating the structure and adding the starting graph

"Create" is making the empty structure. "Add edges" is adding 90% of the edges one by one. "Total" is the two added together.

| graph | edges added | | naive | **G1** | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|---|---|
| Slashdot | 453,807 | create (ms) | 5.5 | **7.3** | 8.4 | 8.8 |
| | | add edges, per edge (µs) | 0.16 | **0.24** | 0.31 | 0.77 |
| | | **total (s)** | 0.08 | **0.12** | 0.15 | 0.36 |
| Flickr | 2,085,254 | create (ms) | 20.4 | **22.0** | 31.4 | 31.1 |
| | | add edges, per edge (µs) | 0.15 | **0.28** | 0.31 | 0.98 |
| | | **total (s)** | 0.34 | **0.61** | 0.68 | 2.09 |
| roadNet-CA | 2,489,947 | create (ms) | 31.7 | **62.7** | 50.8 | 55.6 |
| | | add edges, per edge (µs) | 0.46 | **0.62** | 0.76 | 0.72 |
| | | **total (s)** | 1.18 | **1.61** | 1.94 | 1.85 |

For comparison, **recolouring the whole graph from scratch** (static) on the final graph:

| graph | build CSR (ms) | greedy colouring (ms) | total (ms) |
|---|---|---|---|
| Slashdot | 6.3 | 5.7 | 11.9 |
| Flickr | 24.4 | 19.1 | 44.3 |
| roadNet-CA | 115.9 | 53.0 | 168.6 |

Static is much faster to build once (it gets all the edges at the same time). But each change then means redoing all of it, while G1 handles a change in under 1 µs.

## 4. Other numbers from the same runs

| graph | | naive | G1 | BCHN β=25 | BCHN β=2 | static |
|---|---|---|---|---|---|---|
| Slashdot | colours used | 54 | 2,553 | 2,553 | 2,553 | 38 |
| | peak memory (MB) | 55 | 66 | 117 | 83 | |
| Flickr | colours used | 259 | 5,426 | 5,426 | 5,426 | 206 |
| | peak memory (MB) | 210 | 441 | 452 | 312 | |
| roadNet-CA | colours used | 6 | 13 | 13 | 13 | 5 |
| | peak memory (MB) | 307 | 558 | 590 | 590 | |

## 5. What this means

- **G1 beats BCHN almost everywhere.** Against BCHN β = 25, G1 is up to 3× faster on deletes, up to 1.6× faster on inserts, and 1.1–1.25× faster on the total build. There are two exceptions: inserts on Slashdot are a tie (0.28 vs 0.27 µs), and creating the empty structure on roadNet-CA is faster for BCHN (51 vs 63 ms).
- **BCHN with more levels (β = 2) is the slowest.** Moving vertices between levels costs time.
- **Naive is fastest on inserts and on building.** G1 is faster than naive on deletes on Flickr and roadNet-CA. Naive is fast because these random updates almost never cause a colour clash. It has no speed guarantee on bad inputs; G1 and BCHN do.
- **G1 and BCHN use far more colours** (Δ+1, for example 2,553 on Slashdot vs 54 for naive). That is the cost of their speed guarantee.
- **Every operation takes about 1 µs or less** for all methods, so the differences are small in absolute terms.

## 6. Notes

- **Seed spread:** most cells are within about ±10% across seeds. A few single runs were slower, probably because of other programs on the laptop: G1 on Slashdot (one seed had 0.50 µs insert), and roadNet-CA for G1 and BCHN β = 2. The median hides these.
- **Deletes look slower than inserts for naive and BCHN.** One possible reason: each block of updates runs its deletes first, so the deletes find less of the data already in fast memory (cache). We have not checked this.
- **Not run here:** cit-Patents and graph500. They need 2 to 7 GB of memory and the laptop had about 3 GB free. The older cloud run (`dyncolor/results/summary.md`) has them, but only as one mixed update time, with no insert/delete split.
- **orientation-g1** (the parallel batch version of G1) is left out. It only reports time per batch, with inserts and deletes mixed together, so it doesn't give per-operation times.

## 7. Real timestamped streams (added 17 Nov 2026)

Sections 1–6 use random updates. This section uses **real edge streams** instead: every edge arrives in the order it really happened.

**Setup:**
- 5 SNAP temporal graphs: email-Eu (an email network), MathOverflow, AskUbuntu and SuperUser (Q&A sites), and Wikipedia talk pages.
- Edges are added in time order, starting from an empty graph.
- An edge is **deleted** once it hasn't been used for a while. We tested two windows: 30 days and 365 days.
- Δ is the most neighbours any vertex ever has in the window. All methods use the same Δ.
- Same laptop, one pinned CPU, 3 seeds, median shown. All 120 runs passed the full correctness check at the end.

### Stream sizes

| graph | window | vertices | edges at peak | Δ | inserts | deletes |
|---|---|---|---|---|---|---|
| email-Eu | 30 d | 986 | 4,873 | 132 | 37,484 | 36,391 |
| email-Eu | 365 d | 986 | 13,820 | 317 | 16,505 | 8,711 |
| MathOverflow | 30 d | 24,759 | 5,343 | 244 | 233,278 | 230,423 |
| MathOverflow | 365 d | 24,759 | 45,340 | 879 | 199,915 | 172,589 |
| AskUbuntu | 30 d | 157,222 | 11,732 | 604 | 473,163 | 463,181 |
| AskUbuntu | 365 d | 157,222 | 109,762 | 3,114 | 458,253 | 348,662 |
| SuperUser | 30 d | 192,409 | 13,648 | 716 | 750,669 | 739,021 |
| SuperUser | 365 d | 192,409 | 129,492 | 5,096 | 722,251 | 592,955 |
| Wiki talk | 30 d | 1,094,018 | 185,364 | 29,546 | 3,032,490 | 2,864,122 |
| Wiki talk | 365 d | 1,094,018 | 1,560,405 | 95,457 | 2,799,887 | 1,240,975 |

### Insert one edge (µs)

| graph | window | naive | **G1** | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|---|
| email-Eu | 30 d | 0.057 | **0.082** | 0.108 | 0.200 |
| email-Eu | 365 d | 0.068 | **0.093** | 0.152 | 0.254 |
| MathOverflow | 30 d | 0.057 | **0.082** | 0.091 | 0.164 |
| MathOverflow | 365 d | 0.089 | **0.114** | 0.150 | 0.312 |
| AskUbuntu | 30 d | 0.094 | **0.115** | 0.140 | 0.232 |
| AskUbuntu | 365 d | 0.158 | **0.185** | 0.280 | 0.549 |
| SuperUser | 30 d | 0.092 | **0.130** | 0.188 | 0.247 |
| SuperUser | 365 d | 0.159 | **0.215** | 0.300 | 0.703 |
| Wiki talk | 30 d | 0.180 | **0.227** | 0.306 | 0.521 |
| Wiki talk | 365 d | 0.223 | **0.261** | 0.347 | 0.806 |

### Delete one edge (µs)

| graph | window | naive | **G1** | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|---|
| email-Eu | 30 d | 0.089 | **0.081** | 0.181 | 0.232 |
| email-Eu | 365 d | 0.078 | **0.123** | 0.167 | 0.262 |
| MathOverflow | 30 d | 0.048 | **0.077** | 0.114 | 0.172 |
| MathOverflow | 365 d | 0.070 | **0.116** | 0.195 | 0.275 |
| AskUbuntu | 30 d | 0.061 | **0.096** | 0.144 | 0.211 |
| AskUbuntu | 365 d | 0.133 | **0.203** | 0.372 | 0.517 |
| SuperUser | 30 d | 0.071 | **0.128** | 0.224 | 0.242 |
| SuperUser | 365 d | 0.161 | **0.213** | 0.476 | 0.666 |
| Wiki talk | 30 d | 0.155 | **0.229** | 0.408 | 0.503 |
| Wiki talk | 365 d | 0.213 | **0.326** | 0.505 | 0.769 |

### Whole stream, and colours used

| graph | window | time naive (s) | time G1 (s) | time BCHN β=25 (s) | time BCHN β=2 (s) | colours naive | colours G1 / BCHN |
|---|---|---|---|---|---|---|---|
| email-Eu | 30 d | 0.005 | 0.006 | 0.011 | 0.016 | 25 | 133 |
| email-Eu | 365 d | 0.002 | 0.003 | 0.004 | 0.006 | 35 | 304 |
| MathOverflow | 30 d | 0.024 | 0.037 | 0.048 | 0.078 | 28 | 245 |
| MathOverflow | 365 d | 0.030 | 0.043 | 0.064 | 0.110 | 52 | 880 |
| AskUbuntu | 30 d | 0.073 | 0.099 | 0.133 | 0.208 | 24 | 605 |
| AskUbuntu | 365 d | 0.119 | 0.155 | 0.258 | 0.432 | 46 | 3,115 |
| SuperUser | 30 d | 0.122 | 0.192 | 0.307 | 0.365 | 30 | 717 |
| SuperUser | 365 d | 0.211 | 0.281 | 0.499 | 0.902 | 54 | 5,097 |
| Wiki talk | 30 d | 0.990 | 1.345 | 2.097 | 3.020 | 40 | 29,547 |
| Wiki talk | 365 d | 0.889 | 1.134 | 1.598 | 3.210 | 86 | 95,458 |

### What this shows

- **Naive is still the fastest on real streams.** G1 is 1.2–1.4× slower on inserts and 1.3–1.8× slower on deletes. The one exception is deletes on email-Eu with 30 days, where G1 is a bit faster.
- **G1 is still faster than BCHN everywhere:** 1.1–1.6× on inserts and 1.4–2.2× on deletes, against BCHN β = 25.
- **Why naive doesn't slow down:** naive has to fix a clash on 7–16% of inserts, far more often than G1 (under 0.5%). But on average it only looks at about 1 neighbour per insert (0.6–1.9). Most clashes happen at vertices with few neighbours.
- **Naive's slowest single fix was much bigger.** Once on Wiki talk with 365 days, it had to look at 27,316 neighbours for a single insert. That is rare, so it barely changes the average. G1 never has to do a scan like that.
- **We checked whether naive's choice of which end to recolour was the reason.** Naive recolours the endpoint with the larger id, and on these graphs that is usually the newer vertex. We reran naive recolouring the smaller id instead (SuperUser and Wiki talk, both windows). The average times stayed the same (for example 0.220 vs 0.223 µs per insert on Wiki talk with 365 days), and the biggest single scan grew to 89,599. Raw data: `dyncolor/results/stream_bench_naive_smallid.csv`.

**Bottom line:** on these real streams, naive is faster on average. G1's advantage is that no single update can get very slow. These tests measured averages, so that advantage doesn't show up in the tables yet.

## 8. Time spent only on fixing clashes (added 17 Nov 2026)

The earlier tables time **every** insert, and most inserts don't clash. Here we time **only the clash fix**: the step that runs when a new edge joins two vertices of the same colour. For G1 and BCHN this includes any chain of follow-up recolours. G1's random "refresh" recolours are not counted.

**Setup:** same laptop, one pinned CPU core, 3 seeds, median shown. Each clash fix is timed with the CPU's cycle counter, which costs about 0.01 µs. The 3 graphs use the 200,000 random updates from sections 1–2. The streams are the ones from section 7.

### 3 graphs, random updates

**Average time to fix one clash (µs)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 0.195 | 9.980 | 7.012 | 7.503 |
| Flickr | 0.411 | 13.401 | 41.657 | 36.958 |
| roadNet-CA | 0.065 | 0.441 | 1.046 | 1.067 |

**Slowest single clash fix (µs)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 7.3 | 136.2 | 40.0 | 67.6 |
| Flickr | 4.0 | 41.2 | 143.3 | 167.6 |
| roadNet-CA | 9.7 | 13.2 | 10.0 | 12.9 |

**Number of clashes**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 2,950 | 17 | 20 | 20 |
| Flickr | 3,957 | 13 | 18 | 18 |
| roadNet-CA | 31,978 | 6,475 | 6,483 | 6,483 |

**Total time spent fixing clashes (ms)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 0.57 | 0.23 | 0.12 | 0.15 |
| Flickr | 1.62 | 0.17 | 0.79 | 0.67 |
| roadNet-CA | 2.08 | 2.87 | 6.78 | 6.92 |

### Real timestamped streams

**Average time to fix one clash (µs)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| email-Eu 30 d | 0.042 | 0.712 | 1.259 | 0.817 |
| email-Eu 365 d | 0.045 | 1.433 | 2.228 | 1.835 |
| MathOverflow 30 d | 0.034 | 0.413 | 0.696 | 0.648 |
| MathOverflow 365 d | 0.047 | 1.483 | 2.440 | 2.024 |
| AskUbuntu 30 d | 0.026 | 0.685 | 1.102 | 1.405 |
| AskUbuntu 365 d | 0.036 | 3.757 | 7.524 | 8.000 |
| SuperUser 30 d | 0.029 | 1.290 | 1.576 | 1.716 |
| SuperUser 365 d | 0.045 | 4.428 | 6.860 | 7.376 |
| Wiki talk 30 d | 0.060 | 41.858 | 1.945 | 2.156 |
| Wiki talk 365 d | 0.086 | 37.450 | 4.215 | 3.477 |

**Slowest single clash fix (µs)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| email-Eu 30 d | 17.7 | 17.9 | 19.1 | 18.9 |
| email-Eu 365 d | 19.5 | 18.2 | 21.2 | 20.3 |
| MathOverflow 30 d | 20.0 | 19.7 | 20.1 | 22.0 |
| MathOverflow 365 d | 22.1 | 25.7 | 30.7 | 39.8 |
| AskUbuntu 30 d | 24.5 | 25.9 | 22.1 | 31.6 |
| AskUbuntu 365 d | 24.2 | 127.5 | 200.9 | 267.8 |
| SuperUser 30 d | 25.7 | 39.8 | 32.6 | 39.1 |
| SuperUser 365 d | 34.6 | 60.3 | 257.9 | 309.2 |
| Wiki talk 30 d | 54.4 | 904.2 | 33.5 | 75.9 |
| Wiki talk 365 d | 78.4 | 541.9 | 34.2 | 38.1 |

**Number of clashes**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| email-Eu 30 d | 2,940 | 153 | 130 | 129 |
| email-Eu 365 d | 2,014 | 54 | 58 | 55 |
| MathOverflow 30 d | 22,076 | 825 | 804 | 807 |
| MathOverflow 365 d | 14,060 | 201 | 208 | 208 |
| AskUbuntu 30 d | 77,671 | 735 | 754 | 770 |
| AskUbuntu 365 d | 70,471 | 133 | 153 | 153 |
| SuperUser 30 d | 105,884 | 982 | 992 | 974 |
| SuperUser 365 d | 91,694 | 143 | 143 | 143 |
| Wiki talk 30 d | 285,743 | 95 | 97 | 97 |
| Wiki talk 365 d | 259,997 | 21 | 34 | 34 |

**Total time spent fixing clashes (ms)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| email-Eu 30 d | 0.12 | 0.11 | 0.15 | 0.10 |
| email-Eu 365 d | 0.09 | 0.08 | 0.13 | 0.11 |
| MathOverflow 30 d | 0.74 | 0.34 | 0.57 | 0.53 |
| MathOverflow 365 d | 0.66 | 0.30 | 0.51 | 0.41 |
| AskUbuntu 30 d | 2.02 | 0.51 | 0.81 | 1.05 |
| AskUbuntu 365 d | 2.57 | 0.50 | 1.07 | 1.22 |
| SuperUser 30 d | 3.11 | 1.27 | 1.56 | 1.67 |
| SuperUser 365 d | 4.13 | 0.63 | 0.98 | 1.05 |
| Wiki talk 30 d | 17.23 | 3.98 | 0.19 | 0.21 |
| Wiki talk 365 d | 22.28 | 0.79 | 0.13 | 0.09 |

### What this shows

- **One naive clash fix is very cheap:** 0.03 to 0.4 µs on average, about 7 to 700 times faster than one G1 fix. Naive just reads the neighbours' colours in a straight line through memory, which a CPU does very fast. Even its slowest fix in this test (on Wiki talk, 365 days) took under 80 µs. In section 7 the biggest naive fix looked at 27,316 neighbours (89,599 when recolouring the smaller id); this test used the normal larger-id rule.
- **One G1 or BCHN fix costs more.** Each neighbour they touch means updating a colour-count table (a hash table). That jumps around in memory, so each step is much slower. G1 also sometimes has to recolour several vertices in a row. On Wiki talk, G1's slowest single fix took up to 0.9 ms. In this test, G1 does **not** have a smaller worst case than naive.
- **But naive has far more clashes:** 5 to 12,000 times more than G1. Naive uses few colours, so a new edge often joins two vertices of the same colour. G1 and BCHN use Δ+1 colours, so this is rare.
- **In total, G1 spends less time on clashes than naive** on almost every graph: up to 28× less (Wiki talk, 365 days). roadNet-CA is the only exception (2.9 vs 2.1 ms). BCHN spends the least on Wiki talk.
- **So why was naive faster overall?** Clash fixing is a tiny part of the total. On Wiki talk with 365 days, naive spent 22 ms fixing clashes out of 0.89 s in total. Most of the time goes to the everyday work done on every insert and delete, and there naive does less (adding the edge to lists and, for G1, keeping its colour-count table up to date). G1 wins on clash time but loses on that everyday work.

Raw data: `dyncolor/results/clash_bench.csv`. Rerun: build `bench_clash.exe` / `stream_clash.exe` with `-DDC_CLASH_TIMER`, then `./run_clash_bench.sh`. Tables: `python scripts/clash_table.py results/clash_bench.csv`.

## 9. Clash-only timing, run again (added 17 Nov 2026)

This repeats section 8 exactly: same programs, graphs, streams and seeds, on the same laptop (one pinned CPU core, median of 3 seeds). The point is to check that section 8's numbers are repeatable.

### How much the numbers changed from section 8

We compared 52 results: every graph or stream with every method (the build phase is not included).

| measure | typical change | within ±10% | biggest changes |
|---|---|---|---|
| number of clashes | +0.0% | 52 of 52 | none (identical) |
| average time per clash fix | -1.9% | 46 of 52 | -18% (Wiki talk 30 d, bchn) and +4% (email-Eu 365 d, bchn) |
| total time fixing clashes | -1.7% | 46 of 52 | -18% (Wiki talk 30 d, bchn) and +5% (email-Eu 365 d, bchn) |
| slowest single clash fix | -4.2% | 34 of 52 | -56% (roadNet-CA, naive) and +115% (Flickr, naive) |

### 3 graphs, random updates (run 2)

**Average time to fix one clash (µs)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 0.203 | 9.977 | 7.083 | 7.092 |
| Flickr | 0.404 | 12.949 | 41.073 | 35.033 |
| roadNet-CA | 0.065 | 0.431 | 1.030 | 1.045 |

**Slowest single clash fix (µs)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 5.7 | 135.1 | 41.4 | 56.9 |
| Flickr | 8.5 | 37.1 | 139.7 | 161.0 |
| roadNet-CA | 4.3 | 8.7 | 10.1 | 13.2 |

**Total time spent fixing clashes (ms)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| Slashdot | 0.59 | 0.23 | 0.12 | 0.13 |
| Flickr | 1.60 | 0.17 | 0.78 | 0.63 |
| roadNet-CA | 2.09 | 2.79 | 6.71 | 6.74 |

### Real timestamped streams (run 2)

**Average time to fix one clash (µs)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| email-Eu 30 d | 0.041 | 0.696 | 1.239 | 0.824 |
| email-Eu 365 d | 0.045 | 1.451 | 2.215 | 1.912 |
| MathOverflow 30 d | 0.033 | 0.401 | 0.663 | 0.640 |
| MathOverflow 365 d | 0.047 | 1.417 | 2.446 | 2.011 |
| AskUbuntu 30 d | 0.026 | 0.684 | 1.093 | 1.351 |
| AskUbuntu 365 d | 0.036 | 3.651 | 6.999 | 7.798 |
| SuperUser 30 d | 0.029 | 1.284 | 1.573 | 1.706 |
| SuperUser 365 d | 0.043 | 4.335 | 6.359 | 7.101 |
| Wiki talk 30 d | 0.056 | 37.828 | 1.702 | 1.765 |
| Wiki talk 365 d | 0.076 | 32.461 | 3.734 | 2.864 |

**Slowest single clash fix (µs)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| email-Eu 30 d | 16.2 | 17.1 | 18.5 | 19.8 |
| email-Eu 365 d | 19.4 | 20.9 | 20.7 | 22.4 |
| MathOverflow 30 d | 19.7 | 18.3 | 21.0 | 21.0 |
| MathOverflow 365 d | 22.9 | 23.8 | 35.5 | 40.3 |
| AskUbuntu 30 d | 23.6 | 25.5 | 20.9 | 26.5 |
| AskUbuntu 365 d | 24.1 | 121.8 | 189.2 | 257.3 |
| SuperUser 30 d | 24.9 | 38.0 | 28.1 | 38.5 |
| SuperUser 365 d | 26.5 | 56.1 | 249.3 | 293.4 |
| Wiki talk 30 d | 68.6 | 803.6 | 30.0 | 43.2 |
| Wiki talk 365 d | 73.7 | 483.3 | 29.7 | 31.1 |

**Total time spent fixing clashes (ms)**

| graph | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|
| email-Eu 30 d | 0.12 | 0.11 | 0.14 | 0.10 |
| email-Eu 365 d | 0.09 | 0.08 | 0.13 | 0.11 |
| MathOverflow 30 d | 0.73 | 0.33 | 0.53 | 0.53 |
| MathOverflow 365 d | 0.66 | 0.29 | 0.51 | 0.41 |
| AskUbuntu 30 d | 2.00 | 0.51 | 0.80 | 1.01 |
| AskUbuntu 365 d | 2.54 | 0.49 | 1.03 | 1.19 |
| SuperUser 30 d | 3.12 | 1.26 | 1.56 | 1.66 |
| SuperUser 365 d | 3.95 | 0.62 | 0.91 | 1.01 |
| Wiki talk 30 d | 15.88 | 3.59 | 0.17 | 0.17 |
| Wiki talk 365 d | 19.86 | 0.68 | 0.11 | 0.09 |

The number of clashes is exactly the same as in section 8 (same seeds, so the same updates and the same random choices), so that table is not repeated.

### What this shows

- **Section 8 is repeatable.** The number of clashes is identical. The average and total times moved by about 2% typically, and 46 of 52 cells stayed within ±10%.
- **The slowest single fix moves the most** (from −56% to +115%), as expected. It is one measurement, so one interruption from Windows changes it. These are tiny times (naive's roadNet-CA maximum went from 9.7 to 4.3 µs).
- **All conclusions from section 8 still hold:**
  - One naive fix is about 7 to 680 times cheaper than one G1 fix.
  - G1's slowest fix on Wiki talk is still far above naive's (0.80 ms vs 0.07 ms).
  - G1 still spends less total time on clashes than naive everywhere except roadNet-CA (2.79 vs 2.09 ms), up to 29× less (Wiki talk, 365 days).

Raw data: `dyncolor/results/clash_bench_run2.csv`.

## 10. Big graphs built so that naive has many expensive clashes (added 17 Nov 2026)

Sections 1–9 use random or real updates, and there naive is fastest overall. This section asks the opposite question: **what happens when the updates are chosen to hit naive's weak spot?** This is a worst case built on purpose for naive. It is not typical data.

**How the updates are built.** Naive's weak spot is a clash at a vertex with very many neighbours (a "hub"). To fix it, naive looks at every neighbour. So each update here adds an edge from a hub H to a vertex x that has **the same colour as H** in naive's colouring, then deletes it again. Every such insert is a clash for naive, and naive must recolour H by looking at all of H's neighbours. Naive never uses randomness, so we can work out this list of updates in advance by running naive once. The list is fixed before the timed runs and does not depend on G1's or BCHN's random choices. That is the setting their guarantees are meant for.

**The two graphs:**
- **Hub graph (made up):** 1,000,000 vertices joined by 1.5M random edges, plus 50 hubs, each joined to about 40,000 random vertices. In total 3.46M edges, and Δ ≈ 39,290.
- **Flickr (real):** the same graph as sections 1–4 (2.32M edges, Δ = 5,426). The hubs are its 50 vertices with the most neighbours.

**Setup:** all edges of the graph are first added one by one in random order ("build"). Then come the hub updates: 500,000 updates (250,000 inserts + 250,000 deletes) on both graphs, and also 2,000,000 updates on Flickr. Same laptop, one pinned CPU core, 3 seeds, median shown. All 36 runs passed the full correctness check at the end.

### Total time: build + updates (seconds)

| graph | updates | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|---|
| Hub graph | 500,000 | 16.76 | **1.57** | 2.10 | 3.01 |
| Flickr | 500,000 | **0.57** | 0.68 | 0.77 | 2.42 |
| Flickr | 2,000,000 | 1.19 | **0.75** | 0.88 | 2.58 |

### Split into build and updates (seconds)

| graph | updates | | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|---|---|
| Hub graph | 500,000 | build | **1.26** | 1.55 | 2.08 | 2.99 |
| | | updates | 15.50 | **0.017** | **0.017** | 0.018 |
| Flickr | 500,000 | build | **0.35** | 0.65 | 0.73 | 2.38 |
| | | updates | 0.213 | **0.024** | 0.037 | 0.037 |
| Flickr | 2,000,000 | build | **0.36** | 0.66 | 0.74 | 2.43 |
| | | updates | 0.834 | **0.093** | 0.142 | 0.145 |

### Time per update, and other numbers

| graph | | naive | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|---|---|
| Hub graph | time per update (µs) | 30.99 | 0.034 | 0.034 | 0.037 |
| | recolours during the updates | 250,000 | 0 | 0 | 0 |
| | colours used | 12 | 39,291 | 39,291 | 39,291 |
| | peak memory (MB) | 351 | 432 | 843 | 602 |
| Flickr (2M updates) | time per update (µs) | 0.417 | 0.047 | 0.071 | 0.073 |
| | recolours during the updates | 1,000,000 | 17 | 1 | 1 |
| | colours used | 577 | 5,427 | 5,427 | 5,427 |
| | peak memory (MB) | 216 | 443 | 454 | 458 |

Naive looked at about 9.8 billion neighbours in total on the hub graph, about 39,000 for each hub insert.

### What this shows

- **On the hub graph, naive is much slower overall: 10.7× slower than G1** (16.76 s vs 1.57 s), 8.0× slower than BCHN β=25 and 5.6× slower than BCHN β=2. Just the updates take naive about 900× longer than G1 (15.5 s vs 0.017 s).
- **Why:** every hub insert is a clash for naive, and each fix looks at about 39,000 neighbours (31 µs). G1 and BCHN almost never clash on these same updates. They use Δ+1 colours chosen at random, so a new edge almost never joins two vertices of the same colour. Their cost per update stays about 0.03 µs.
- **On Flickr the hubs are smaller (at most 5,426 neighbours), so the effect is smaller.** With 500,000 updates, naive is **still fastest overall** (0.57 s vs 0.68 s for G1). Its faster build covers its slower updates. With 2,000,000 updates, naive falls behind: **G1 is 1.6× faster** and BCHN β=25 is 1.35× faster. BCHN β=2 is still slower than naive, because its build alone takes 2.4 s. The switch-over point is about 800,000 updates.
- **Naive is still faster at building the graph** in every case. G1 and BCHN only win once there are enough expensive clashes to make up for that.
- **Naive also uses more colours under this attack**: 577 on Flickr instead of 259 with random updates. That is still far fewer than G1's and BCHN's 5,427.

**Bottom line:** when clashes happen at big hubs again and again, naive's cost grows with the hub size and it loses clearly, here by up to 10.7× overall. G1 and BCHN stay just as fast no matter which updates arrive. That is the benefit of their guarantees. On random and real updates (sections 1–9), this situation does not come up, and naive stays fastest.

Raw data: `dyncolor/results/adversary_bench.csv` (500,000 updates) and `dyncolor/results/adversary_bench_flickr_1M.csv` (Flickr, 2,000,000 updates). Code: `dyncolor/src/adversary_bench.cpp`. Rerun: `./run_adversary_bench.sh`. For the 2M Flickr run, set `TOGGLES=1000000` and use the Flickr graph only.

## 11. GPU versions of naive and G1 (added 17 Nov 2026)

**Question:** on a GPU, does G1 beat naive? A GPU fixes a whole batch of clashes at the same time, so a batch has to wait for its slowest fix. Naive has rare big fixes, so the guess was that G1 would come out ahead.

**How the GPU versions work** (`dyncolor/src/gpu_bench.cu`). Updates arrive in batches of B (half deletes, half inserts):
1. All deletes in the batch are done at the same time, then all inserts.
2. Every vertex with a clash picks a new colour at the same time, one GPU thread per vertex. Naive takes the smallest free colour. G1 takes a random free colour, as on the CPU.
3. Two neighbours that changed in the same step might now clash, so the GPU checks for this. Anything still clashing tries again in another "round". This repeats until no clashes are left.

**Setup:** Google Colab, **Tesla T4 GPU** and an Intel Xeon 2.0 GHz CPU. Same 3 graphs and same update rules as sections 1–2: 90% of edges built first, then 200,000 updates. Batch sizes 100, 1,000, 10,000 and 100,000. 3 seeds, median shown. "CPU" means the normal one-at-a-time versions, run on the same Colab machine, so the comparison is fair. The Colab CPU is a bit slower than the laptop. GPU times include sending each batch to the GPU and waiting for the result. **All 90 runs passed the correctness check.**

### Time per update (µs)

"Speed-up" compares each method with its own CPU version. **Bold** = faster of the two on the GPU.

| graph | batch size | naive GPU | G1 GPU | naive speed-up | G1 speed-up |
|---|---|---|---|---|---|
| Slashdot | CPU (1 at a time) | 0.280 | 0.373 | | |
| | 100 | 0.695 | **0.574** | 0.4× | 0.6× |
| | 1,000 | 0.177 | **0.080** | 1.6× | 4.7× |
| | 10,000 | 0.039 | **0.021** | 7.2× | 17.8× |
| | 100,000 | 0.016 | **0.008** | 17.5× | 46.0× |
| Flickr | CPU (1 at a time) | 0.413 | 0.506 | | |
| | 100 | 1.724 | **0.545** | 0.2× | 0.9× |
| | 1,000 | 0.538 | **0.103** | 0.8× | 4.9× |
| | 10,000 | 0.133 | **0.040** | 3.1× | 12.7× |
| | 100,000 | 0.049 | **0.021** | 8.5× | 24.3× |
| roadNet-CA | CPU (1 at a time) | 0.734 | 0.866 | | |
| | 100 | **0.642** | 0.874 | 1.1× | 1.0× |
| | 1,000 | **0.093** | 0.161 | 7.9× | 5.4× |
| | 10,000 | **0.016** | 0.032 | 46.7× | 27.2× |
| | 100,000 | **0.009** | 0.014 | 79.8× | 62.3× |

**Best GPU result compared with the fastest CPU method (naive):** Slashdot 35× faster (G1, B=100,000), Flickr 20× faster (G1, B=100,000), roadNet-CA 80× faster (naive, B=100,000).

### Why: rounds and the slowest thread

"Rounds" = fix-up rounds per batch (average / most). "Slowest" = the most neighbours a single GPU thread had to look at in one fix.

| graph | batch size | rounds naive | rounds G1 | slowest naive | slowest G1 |
|---|---|---|---|---|---|
| Slashdot | 100 | 0.71 / 1 | 0.01 / 1 | 1,861 | 206 |
| | 100,000 | 2.50 / 3 | 1.00 / 1 | 2,358 | 80 |
| Flickr | 100 | 0.86 / 1 | 0.01 / 1 | 1,301 | 368 |
| | 100,000 | 5.00 / 5 | 1.00 / 1 | 1,453 | 541 |
| roadNet-CA | 100 | 1.00 / 1 | 1.08 / 3 | 8 | 6 |
| | 100,000 | 2.00 / 2 | 3.00 / 3 | 7 | 6 |

Colours used are about the same as on the CPU: naive 56 / 260 / 6, G1 2,553 / 5,426 / 13.

### Insert vs delete on the GPU, batch 100,000 (µs per update)

| graph | naive insert | naive delete | G1 insert | G1 delete |
|---|---|---|---|---|
| Slashdot | 0.029 | 0.003 | 0.010 | 0.006 |
| Flickr | 0.093 | 0.004 | 0.034 | 0.008 |
| roadNet-CA | 0.014 | 0.005 | 0.018 | 0.010 |

### Building the graph (90% of edges), in seconds

| graph | CPU naive | CPU G1 | GPU naive, B=100,000 | GPU G1, B=100,000 |
|---|---|---|---|---|
| Slashdot | 0.092 | 0.121 | 0.016 | **0.008** |
| Flickr | 0.509 | 0.960 | 0.113 | **0.049** |
| roadNet-CA | 1.852 | 2.153 | 0.040 | **0.038** |

### What this shows

- **The guess was right on the social graphs (Slashdot, Flickr): on the GPU, G1 beats naive at every batch size**, by 1.2× to 5.2×. On the CPU it was the other way round.
- **Why G1 wins there:**
  - Naive has many clashes (3–4% of inserts), so almost every batch needs a fix round. In that round, one thread may have to look at about 1,300 to 2,400 neighbours by itself, and the whole batch waits for it.
  - G1 rarely clashes, so most batches need no fix round at all (0.01 rounds per batch at B=100).
  - With big batches, naive also needs more rounds (up to 5 on Flickr). Neighbours fixed at the same time all pick the same smallest colour and clash again. G1 picks random colours, so one round is enough.
- **On roadNet-CA naive wins on the GPU too** (1.4× to 2.0×). Every vertex has at most 12 neighbours, so there is no slow thread to wait for. G1 needs more rounds here (up to 3), because one recolour can push a higher-level neighbour to recolour too.
- **Small batches are not worth it.** At B=100 the GPU is about as fast as the CPU or slower, because each batch has a fixed cost (starting GPU work and waiting for it). The GPU pays off from about B=1,000 and is much faster at B=10,000 and above.
- **Big batches are much faster than the CPU:** G1 is up to 46× faster than its CPU version, naive up to 80×. Building the graph is also faster on the GPU at B=100,000 (4.5× to 49× faster than the same method on the CPU).

**Bottom line:** the GPU turns the result around on graphs with big hubs. G1 is faster than naive there, because G1 avoids clashes and naive's batches wait for slow fixes. On a road network with no hubs, naive stays faster.

Raw data: `dyncolor/results/gpu_bench.csv` (machine: `results/gpu_name.txt`). Tables: `python scripts/gpu_table.py results/gpu_bench.csv`. Notebook: `dyncolor/gpu_colab.ipynb`.

## Files

| file | what |
|---|---|
| `dyncolor/results/ops_bench.csv` | raw numbers, one row per run (new columns: `setup_ms`, `ins_us`, `del_us`) |
| `dyncolor/results/ops_bench.log` | run log |
| `dyncolor/src/bench.cpp` | benchmark, now with separate insert/delete/create timers and `--pin` (original kept as `bench.cpp.orig`) |
| `dyncolor/run_ops_bench.sh` | reruns everything: `./run_ops_bench.sh ../data results/ops_bench.csv` |
| `dyncolor/scripts/ops_table.py` | prints these tables from the CSV |
| `data/` | the 3 graph files (SNAP, via GraphChallenge) |
| `data/temporal/` | the 5 timestamped SNAP graphs (section 7) |
| `dyncolor/src/stream_bench.cpp` | real-stream benchmark (section 7) |
| `dyncolor/run_stream_bench.sh`, `dyncolor/scripts/stream_table.py` | rerun section 7 and print its tables |
| `dyncolor/results/stream_bench.csv` | raw numbers for section 7, one row per run |
| `dyncolor/results/clash_bench.csv` | raw numbers for section 8 (clash fixes only) |
| `dyncolor/results/clash_bench_run2.csv` | raw numbers for section 9 (section 8 run again) |
| `dyncolor/results/adversary_bench*.csv`, `dyncolor/src/adversary_bench.cpp`, `dyncolor/run_adversary_bench.sh` | section 10 (updates built to make naive clash at hubs) |
| `dyncolor/run_clash_bench.sh`, `dyncolor/scripts/clash_table.py` | rerun section 8 and print its tables |
| `dyncolor/src/gpu_bench.cu`, `dyncolor/gpu_colab.ipynb`, `dyncolor/results/gpu_bench.csv` | section 11 (GPU versions, run on Colab T4) |
