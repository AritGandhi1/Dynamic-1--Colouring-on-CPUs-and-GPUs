# Why G1 (Ghaffari–Koo) beats BCHN (Bhattacharya et al.), and what slows each one down

Written 17 Nov 2026. All numbers were measured on your laptop (i5-1235U, one pinned core) unless stated otherwise.

## The short answer

**G1 wins because it does less bookkeeping on every update.**
- **G1 stores each edge once.** It lives in one neighbour list, and one colour count goes up in one table. BCHN stores each edge **twice** (in both endpoints' lists) and keeps a **second** colour-count table, with entries for both directions. So BCHN (β = 25) does about 1.5× as many hash-table lookups per insert and 1.5–1.8× as many per delete.
- **G1's levels never change.** Each vertex gets a random level once, at the start. BCHN's levels depend on how many neighbours a vertex has, so it has to keep checking them and sometimes move vertices between levels. That costs a lot when there are many levels (β = 2). At the paper's setting (β = 25), every vertex ends up on the same level, so the levels give nothing back, but BCHN still pays for all the bookkeeping that supports them.

**G1's own biggest drags:** deleting an edge (over 90% of delete time is updating its hash tables), and a random "refresh" check that runs on every insert and costs 16–17% of the insert time on the social graphs, even though it almost never does anything.

## 1. How much faster G1 is

Time per update (µs), from `OPS_TIMING_REPORT.md` sections 1–2 (median of 3 seeds):

| graph | | G1 | BCHN β=25 | BCHN β=2 | G1 faster than β=25 by | G1 faster than β=2 by |
|---|---|---|---|---|---|---|
| Slashdot | insert | 0.28 | 0.27 | 0.81 | about the same | 2.9× |
| | delete | 0.51 | 0.59 | 1.03 | 1.2× | 2.0× |
| Flickr | insert | 0.22 | 0.36 | 1.06 | 1.6× | 4.8× |
| | delete | 0.29 | 0.86 | 1.26 | 3.0× | 4.3× |
| roadNet-CA | insert | 0.53 | 0.85 | 0.80 | 1.6× | 1.5× |
| | delete | 0.39 | 1.03 | 0.99 | 2.6× | 2.5× |

On the real timestamped streams, G1 was also faster everywhere: 1.1–1.6× on inserts and 1.4–2.2× on deletes against BCHN β = 25. On the older 5-graph cloud run, it was 1.0–2.3× faster against β = 25 and 1.6–4.8× against β = 2.

## 2. How the two algorithms differ (in plain words)

| | G1 | BCHN |
|---|---|---|
| levels | random, picked once per vertex, **never change** | based on how many neighbours a vertex has, **kept up to date** after every update |
| where an edge is stored | only in the list of the **lower-level** end (both ends only if the levels are equal) | in **both** ends' lists, sorted into "slots" by level |
| colour counts kept | for each vertex: colours of its lower-or-equal-level neighbours (one table) | for each vertex: colours of its same-or-higher-level neighbours (μ table), **plus** a position table for both list entries |
| fixing a clash | the higher end picks a random free colour, and only its higher-level neighbours can be affected | the vertex counts the colours of **all** its lower-level neighbours, picks a colour, and may pass the problem down to one lower neighbour |
| guarantee (from the papers) | O(1) expected time per update, every update | O(log Δ) expected time per update, on average over many updates |
| colours | Δ+1 | Δ+1 |

## 3. Where the time goes (measured part by part)

We added timers around each part of an insert and a delete (code built with `-DDC_PROFILE`), and ran 3 graphs × 3 seeds. The timers themselves slow everything down by about 1.3–1.8×, so **look at the shares (%), not the absolute times**. "Hash lookups" counts every lookup in any hash table.

### Insert: share of time per part

| graph | method | lists + tables | μ table (BCHN only) | levels upkeep | refresh (G1 only) | clash fixing | other | hash lookups per insert |
|---|---|---|---|---|---|---|---|---|
| Slashdot | G1 | 73% | – | – | **17%** | 1% | 10% | 2.7 |
| | BCHN β=25 | 39% | **35%** | 3% | – | 0% | 23% | 4.0 |
| | BCHN β=2 | **69%** | 16% | 7% | – | 0% | 7% | **15.8** |
| Flickr | G1 | 62% | – | – | **16%** | 0% | 21% | 2.7 |
| | BCHN β=25 | 40% | **40%** | 2% | – | 1% | 16% | 4.1 |
| | BCHN β=2 | **62%** | 17% | **15%** | – | 0% | 6% | **15.4** |
| roadNet-CA | G1 | 77% | – | – | 10% | 6% | 8% | 3.0 |
| | BCHN β=25 | 51% | **29%** | 1% | – | 6% | 13% | 4.6 |
| | BCHN β=2 | 51% | **28%** | 2% | – | 6% | 13% | 4.6 |

For G1, "lists + tables" includes its single colour-count table. For BCHN, the μ table is shown separately, so the fair comparison is G1's "lists + tables" against BCHN's "lists + tables" **plus** "μ table":

| graph | G1 | BCHN β=25 | BCHN β=2 |
|---|---|---|---|
| Slashdot, insert (ns, with timers) | 307 | 425 | 1,007 |
| Flickr, insert | 274 | 627 | 1,351 |
| roadNet-CA, insert | 730 | 1,223 | 1,247 |

### Delete: share of time per part

| graph | method | lists + tables | μ table (BCHN only) | levels upkeep | other | hash lookups per delete |
|---|---|---|---|---|---|---|
| Slashdot | G1 | **97%** | – | – | 3% | 6.6 |
| | BCHN β=25 | 55% | **33%** | 2% | 10% | 11.6 |
| | BCHN β=2 | 71% | 22% | 3% | 4% | **21.3** |
| Flickr | G1 | **92%** | – | – | 8% | 6.6 |
| | BCHN β=25 | 58% | **35%** | 1% | 6% | 11.8 |
| | BCHN β=2 | 71% | 22% | 3% | 4% | **20.1** |
| roadNet-CA | G1 | **94%** | – | – | 6% | 6.6 |
| | BCHN β=25 | 49% | **39%** | 1% | 11% | 10.2 |
| | BCHN β=2 | 49% | 39% | 1% | 11% | 10.2 |

**Moves inside the neighbour lists** (swapping entries between level slots, each swap updating 2 hash entries): BCHN β=25 does 0.6–1.0 swaps per update. BCHN β=2 does 6.2–6.8 on Slashdot and Flickr. On roadNet-CA (Δ = 12), β = 2 also leaves every vertex on one level, so it behaves exactly like β = 25 there. G1 does no swaps.

Raw data: `dyncolor/results/prof_bench.csv`. Rerun: build `bench_prof.exe` with `-DDC_PROFILE`, then `./run_prof_bench.sh`.

## 4. What drags BCHN down

1. **Every edge is stored twice (the biggest cost).** An insert adds the edge to both endpoints' lists, records both positions in a hash table, and may swap entries to keep the level slots in order. A delete undoes all of that. This is 39–71% of BCHN's time.
2. **The second colour table (μ).** BCHN counts, for every vertex, the colours of its same-or-higher-level neighbours. At β = 25 all vertices are on one level, so every edge counts in **both** directions: two table updates per insert and two per delete. This alone is **28–40% of insert time and 33–39% of delete time** at β = 25, and it roughly equals G1's whole table cost.
3. **Keeping levels up to date (β = 2).** With many levels, vertices move up as they gain neighbours. Each move touches the vertex's neighbours' lists, and each update does about 6–7 list swaps. On Flickr this takes 15% of insert time on its own, and it is why β = 2 needs about 15–21 hash lookups per update instead of 4–12. This is why BCHN β = 2 is the slowest method everywhere.
4. **At the paper's β = 25, the levels are useless on real graphs.** Every vertex sits on one level (all 82,168 on Slashdot), because β⁴ is bigger than Δ. So BCHN pays for the machinery (double lists, the μ table, level checks costing 1–3%) but gets none of the savings the levels are meant to bring.
5. **Clash fixing looks at many neighbours.** BCHN counts the colours of all lower-level neighbours, then updates μ for its neighbours. One BCHN clash fix took 1.05 µs on roadNet-CA (vs 0.44 for G1) and 41.7 µs on Flickr (vs 13.4). But clashes are rare, so this is only 0–6% of insert time.
6. **More memory.** For example 117 MB vs 66 MB on Slashdot (β = 25). More memory means more cache misses on every lookup. This is not true everywhere: on Flickr, BCHN β = 2 used less memory than G1 (312 vs 441 MB).

## 5. What drags G1 down

1. **Deletes are G1's slowest operation.** A delete has to find the edge's position in the list (hash lookup), move the last entry into its place, update that entry's position, erase the old position, and lower a colour count (which may erase another entry). That is about 6.6 hash lookups, and **92–97% of delete time**. Erasing from these hash tables is slow, because later entries have to be shifted back.
2. **The refresh check on every insert (16–17% of insert time on the social graphs, 10% on roadNet).** G1 draws two random numbers and computes a probability per insert, to decide whether to recolour at random. This almost never happens (about 1 in 10,000 or less). The work is the same every time and could be made much cheaper, for example by pre-computing the probability per level. We have not tried that.
3. **Hash tables instead of the paper's special structure.** The paper uses a constant-time structure for the colour counts. We use a general hash table. Every access jumps to a random place in memory, and that is the main cost of "lists + tables".
4. **Clash fixes can be expensive.** One G1 fix has to update the colour counts of all the vertex's same-or-higher-level neighbours. It may also force a higher neighbour to recolour (an "eviction"), and so on. Per fix, G1 was faster than BCHN on Flickr and roadNet-CA, but slower on Slashdot (9.98 vs 7.01 µs) and **much slower on Wiki talk** (about 42 µs vs about 2 µs). We have not broken down exactly why on Wiki talk. The likely cause is chains of evictions at its very high degree (Δ = 29,546). Because G1 has very few clashes, this is still a tiny part of its total.
5. **roadNet-CA has many clashes.** Δ is only 12, so a random colour clashes about 1 time in 13. Clash fixing is 6% of G1's insert time there, the same as for BCHN.

## 6. Why the theory and the practice agree

- **G1 promises O(1) expected time on every update. BCHN promises O(log Δ), and only on average over many updates.** The measurements fit this: G1 does a fixed, small amount of work per update (about 3 lookups per insert, about 7 per delete). BCHN's work grows with the number of levels (4 → 16 lookups per insert going from β = 25 to β = 2).
- **BCHN's levels exist to make clash fixes cheap.** A vertex only needs to look at lower neighbours, and its own level bounds how many there are. G1 gets the same effect from random levels that never change, so there is nothing to maintain. That is the core design advantage.
- **Both pay with Δ+1 colours.** Neither one does better than the other on colours (2,553 on Slashdot for both).

## 7. Summary

| | G1 | BCHN |
|---|---|---|
| main reason for its speed / slowness | each edge stored and counted once; levels fixed at the start | each edge stored twice and counted in a second table; levels must be kept up to date |
| biggest drag | deletes (hash-table erases, 92–97% of delete time); refresh check (16–17% of inserts on social graphs) | double lists (39–71%); μ table (28–40%); level moves at β = 2 (up to 15% of inserts) |
| hash lookups per insert / delete | 2.7–3.0 / 6.6 | β=25: 4.0–4.6 / 10–12; β=2: 4.6–16 / 10–21 |
| speed vs the other (laptop) | 1.0–3.0× faster than BCHN β=25; 1.5–4.8× faster than β=2 | |
| colours | Δ+1 | Δ+1 |

**Bottom line:** G1 and BCHN aim for the same thing, cheap clash fixes using levels. G1 gets it with random levels that never change and edges stored once. BCHN gets it with levels that must be maintained and edges stored twice. On real graphs, BCHN's extra bookkeeping is never paid back, so G1 comes out faster.

**Easy wins we did not try:** making G1's refresh check cheaper (could save up to about 15% of insert time), and a faster delete for G1. For BCHN at β = 25, all the level machinery could be switched off when every vertex is on one level.

## Caveats

- **Timer overhead.** The part-by-part times include the timers' cost (1.3–1.8× slower overall). The shares are reliable to within a few percent, but not the absolute times. The totals in section 1 come from runs without timers.
- **Only 3 graphs** were broken down this way, all with random updates. The streams and the per-clash numbers come from the earlier tests (`OPS_TIMING_REPORT.md` sections 7–9).
- **Both algorithms are our own implementations** of the papers. Some choices are ours (hash tables, the list layout), and a different implementation could shift the shares.
- **BCHN β = 2 is outside the range the paper proves results for** (β > 20). We include it to show what the levels cost when they are actually used.
