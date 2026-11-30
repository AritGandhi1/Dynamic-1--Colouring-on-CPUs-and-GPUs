# dyncolor: G1 (Ghaffari–Koo) and Bhattacharya et al., end to end in C++

Two fully dynamic (Δ+1)-colouring algorithms, both implemented from the papers in plain sequential C++17. Edges are inserted and deleted one at a time, and the colouring stays proper after every update. The folder also includes two baselines, tests that re-check everything after every update, and a benchmark on 5 real graphs.

Labels:
- **[Paper says]**: stated in the paper.
- **[Follows]**: follows logically from what is stated.
- **[Interpretation]**: our reading.
- **[Proposal]**: our own choice.
- **[Measured]**: our own runs.

**Machine:** 1 CPU thread of a 4-core cloud VM with 15 GB RAM. There is no GPU.

[Final report](report/research-report.pdf) and [research poster](report/research-poster.pdf).

## Quick start

```bash
make            # builds tests and bench in CPU_benchmarksuites/bin/ (g++ or clang++, C++17, no dependencies)
./CPU_benchmarksuites/bin/tests 3       # 3 seeds; prints "N checks passed, 0 failed"
make tests_asan && ./CPU_benchmarksuites/bin/tests_asan 1     # same tests under AddressSanitizer + UBSan
./CPU_benchmarksuites/bin/bench --header --graph /path/soc-Slashdot0902_adj.tsv --algo g1 --check 2
bash CPU_benchmarksuites/run_bench.sh /path/to/data results/bench.csv   # everything, 3 seeds
python3 scripts/summarize.py results/bench.csv results/summary.md
```

The graphs are the GraphChallenge SNAP `.tsv` files, from `https://graphchallenge.s3.amazonaws.com/snap/<name>/<name>_adj.tsv`.

The CPU shell runners live in `CPU_benchmarksuites/`. Run the Windows campaign drivers in its `fresh_cpu/` and `cpu_restart/` subfolders from the project root. Each campaign writes to its corresponding folder under `results/`.

The CUDA sources, baseline and optimized Colab notebooks, and GPU table scripts live in `GPU_benchmarksuites/`.

## Files

| file | what |
|---|---|
| `include/common.hpp` | RNG, flat hash map, TSV loader, generators, random update stream, properness checker |
| `include/g1.hpp` | **G1**, Ghaffari & Koo, arXiv 2512.09218 v3, Algorithms 1–4 (sequential) |
| `include/bchn.hpp` | **BCHN**, Bhattacharya, Chakrabarty, Henzinger & Nanongkai, SODA 2018 (arXiv 1711.04355), Section 3 |
| `include/baselines.hpp` | naive dynamic first-fit, and static greedy (recolour from scratch) |
| `CPU_benchmarksuites/tests/` | correctness tests (see Testing) |
| `src/bench.cpp` | one algorithm on one graph per process, CSV output |
| `CPU_benchmarksuites/run_bench.sh`, `scripts/summarize.py` | full benchmark, then medians as markdown |
| `results/` | `bench.csv` (raw), `summary.md` (tables), `bench.log` |

## 1. The two algorithms, in simple words

Both algorithms keep a proper colouring with the colours 0..Δ, where Δ is a fixed upper bound on the maximum degree (here, the max degree of the whole input graph). A deletion never breaks a colouring. An insertion breaks it only if both endpoints have the same colour, and then one endpoint must recolour. Both algorithms rely on two ideas:
- **Random colours.** The (oblivious) adversary cannot predict them, so a recolour rarely clashes again.
- **Levels.** A high-level vertex is "responsible" for its lower-level neighbours, which keeps the work per update small.

### G1: Ghaffari & Koo (arXiv 2512.09218 v3, Theorem 1.1, Algorithms 1–4)
- **Random levels.** Every vertex gets a random level once: level k with probability 2^-k, for k = 1..⌈log₂Δ⌉, plus one top level. It never changes **[Paper says]**.
- **Who recolours.** When an inserted edge is monochromatic, the endpoint with the higher (level, last-recolour time) recolours **[Paper says]**.
- **Recolour v.** Pick a uniformly random colour that no neighbour **at the same or a lower level** uses. Higher-level neighbours are ignored, so a higher neighbour w may now clash. If it does, w recolours too. The chain can only climb levels **[Paper says]**.
- **Refresh.** With the tiny probability 10⁻⁴/θ(v), a touched vertex recolours anyway. v3 needs this for its proof **[Paper says]**.
- **Guarantee:** O(1) expected **worst-case** time per update, against an oblivious adversary **[Paper says, Thm 1.1]**.

### BCHN: Bhattacharya, Chakrabarty, Henzinger & Nanongkai (SODA 2018, arXiv 1711.04355, Section 3)
- **Levels by degree, not by luck.** A vertex's level is maintained so that:
  - it has at least β^(k−1) neighbours below it (Invariant 3.2);
  - it has at most β^(k+4) neighbours at its level or below (Invariant 3.3).
  - When an update breaks one of these, the vertex moves up or down (MAINTAIN-HP), and that can make neighbours move in turn **[Paper says]**.
- **Who recolours.** When an inserted edge is monochromatic, the endpoint that was recoloured more recently recolours **[Paper says]**.
- **Recolour v.** Pick a random colour that:
  - no neighbour at v's level or above uses;
  - and at most one neighbour below uses ("blank" or "unique").
  - If exactly one lower neighbour has the colour, that neighbour recolours next. The chain only goes down, so it has at most (number of levels) steps **[Paper says]**.
- **Guarantee:** O(log Δ) expected **amortized** time per update, against an oblivious adversary **[Paper says]**.

**The difference in one line.**
- G1 gets its levels for free by drawing them at random, and pays nothing to maintain them.
- BCHN maintains a degree-based hierarchy. Vertices move between levels as the graph changes, and that is where its O(log Δ) amortized cost comes from **[Interpretation]**.

## 2. How we implemented them

Both are sequential and single-threaded, with no batching. They share the same graph loader, update stream and checker.

### Data structures
- **Hash maps.** One flat hash map type (open addressing, linear probing, backward-shift deletion) holds every per-(vertex, x) map. Memory is O(m), not O(nΔ) **[Proposal]**.
- **G1:**
  - NB≥(v) is a vector plus a position map, so an edge is removed in O(1).
  - LEU(v), the colours of lower-or-equal neighbours, is a count map keyed by (v, colour).
  - An edge is stored once, at its lower-level endpoint, or at both if the levels are equal.
- **BCHN:**
  - Each vertex's neighbour array is split into slots: [all lower neighbours | level k | level k+1 | … | top].
  - Moving one neighbour between adjacent slots is one swap plus one boundary shift.
  - A vertex moving **up** from a to b only relabels slots: its "below" slot absorbs the slots for levels a..b−1.
  - A vertex moving **down** splits its old below slot by counting sort.
  - μ_v counts the colours of neighbours at v's level or above.
  - All of this is our layout. The paper describes the lists more abstractly **[Proposal]**.

### Deviations from the papers (all labelled; none affects correctness)
| # | What | Paper | Ours | Why |
|---|---|---|---|---|
| 1 | G1 sampling | Lemma 4.4: rejection sampling while the used set is ≤ ¾(Δ+1); beyond that, a maintained complement set, for O(1) expected | Rejection sampling (the same as the paper's small case), then after 64 failures an exact O(Δ) scan | Simpler. The fallback count is reported (`fallbacks` column) **[Proposal]** |
| 2 | BCHN sampling | the paper's own structures, O(β^k) per call at level k | rejection on [0,Δ] with μ and below-counts, then an exact O(Δ) scan after 64 failures | Simpler. It still costs O(below-degree) per call for the below-colour counts **[Proposal]** |
| 3 | BCHN β | **β > 20** (a constant in the analysis); levels 4..log_β Δ | β is a parameter. We run β = 2, 4 and 25 | With β = 25, β⁴ = 390,625 > Δ on every graph here, so the whole hierarchy collapses to **one level** **[Measured]**. β = 2 and 4 keep a real hierarchy, but they lie outside the paper's proven range **[Follows]** |
| 4 | Initial colouring | any (the graph starts empty) | random in [0,Δ] (G1, BCHN). `--init zero` gives all-0 as a stress test; naive always starts at 0 | random is the natural start for random-colour algorithms **[Interpretation]** |
| 5 | Δ | fixed and known | max degree of the full input graph U. Every graph in the stream is a subgraph of U | gives a valid bound for the whole run **[Follows]** |

### Baselines
- **naive:** on a monochromatic insertion, the larger-id endpoint takes the smallest colour no neighbour uses. This costs O(degree) per conflict, with no work guarantee.
- **static:** first-fit greedy over the whole current graph, in vertex order. This is the "recolour from scratch" option. We time the CSR build and the greedy pass separately.

## 3. Testing (`./CPU_benchmarksuites/bin/tests 3`, 152 checks, all pass) **[Measured]**

After **every** update, an independent recomputation from the true edge list checks:
- the colouring is proper and every colour is in [0,Δ];
- **G1:** every NB≥ entry and its position, the exact LEU counts, and |LEU|;
- **BCHN:**
  - every neighbour sits in the right slot;
  - the slot boundaries are consistent;
  - every position is correct;
  - the exact μ counts;
  - **Invariants 3.2 and 3.3 at every vertex.**

The inputs are:
- random (Erdős–Rényi), R-MAT (skewed), star, clique and grid graphs, with 3 seeds;
- BCHN at β ∈ {2,3,4,25};
- "churn" (insert all, delete all, insert all), which forces moves down and up;
- long streams on dense graphs (many conflicts);
- forced recolours of random vertices (eviction cascades and unique-colour chains);
- refresh made 10⁴× more likely, to exercise that path.

The suite reports that each code path ran: G1 evictions and refreshes, and BCHN moves up, moves down and unique chains. It also checks that the checkers catch planted corruption: a monochromatic edge, a stale LEU or μ counter, and a vertex at the wrong level. The same suite runs clean under AddressSanitizer and UBSan.

The benchmark re-runs the full structure check (`--check 2`) at the end of every run on every real graph.

## 4. Benchmark protocol
- **Graphs:** 5 GraphChallenge/SNAP graphs. Δ is the maximum degree of the whole graph.
- **Load:** a random 10% of edges starts absent. The other 90% is inserted **one edge at a time** into the empty graph (timed as "load").
- **Updates:** then 200,000 random updates, 50% inserting an absent edge and 50% deleting a present one.
- **Seeds:** 3 seeds for the three smaller graphs; 1 seed for cit-Patents and graph500, because each of their runs takes minutes.
- **Isolation:** one algorithm per process, run one after another (never concurrently), on one thread.
- **Break-even batch size:** (CSR build + greedy time) / (per-update time). For a batch larger than this, recolouring from scratch is cheaper than applying the updates one by one.

## 5. Results **[Measured]**

These are medians over seeds; the full tables are in `results/summary.md` and the raw data in `results/bench.csv`.
- **Correctness:** all 88 runs passed the full structure check at the end (`full_ok`).
- **Fallbacks:** the exact sampling fallback (deviations 1 and 2) was **never** triggered (0 in every run).

### Time per update (µs), one thread
| graph | Δ | naive | **G1** | BCHN β=2 | BCHN β=4 | BCHN β=25 | BCHN levels (β=2 / 4 / 25) |
|---|---|---|---|---|---|---|---|
| roadNet-CA | 12 | 0.53 | **0.60** | 1.16 | 1.15 | 1.20 | 1 / 1 / 1 |
| soc-Slashdot0902 | 2,552 | 0.19 | **0.33** | 1.19 | 0.64 | 0.46 | 9 / 3 / 1 |
| flickrEdges | 5,425 | 0.35 | **0.33** | 1.60 | 0.98 | 0.76 | 10 / 4 / 1 |
| cit-Patents | 793 | 0.45 | **1.02** | 1.63 | 1.20 | 1.04 | 7 / 2 / 1 |
| graph500-scale21 | 107,400 | 0.42 | **0.94** | 2.71 | 2.54 | 1.00 | 14 / 6 / 1 |

### Colours used, and how big a batch must be before recolouring from scratch wins
| graph | static greedy | naive | G1 | BCHN | break-even batch, G1 | break-even batch, BCHN β=2 |
|---|---|---|---|---|---|---|
| roadNet-CA | 5 | 6 | 13 | 13 | 270k | 139k |
| soc-Slashdot0902 | 38 | 56 | 2,553 | 2,553 | 47k | 13k |
| flickrEdges | 206 | 257 | 5,426 | 5,426 | 184k | 38k |
| cit-Patents | 19 | 25 | 794 | 794 | 1.2M | 0.75M |
| graph500-scale21 | 232 | 349 | 107,401 | 107,401 | 1.7M | 0.6M |

Break-even = (CSR build + greedy) / (time per update). Below that batch size, applying the updates one by one is cheaper than recolouring the whole graph.

### What the numbers say
1. **G1 is faster than BCHN on every graph**:
   - against BCHN at β = 2, it is 1.6× (cit-Patents) to 4.8× (Flickr) faster;
   - against BCHN at the paper's β = 25, it is 1.0–2.3× faster;
   - its peak memory was lower than BCHN at β = 2 on 4 of the 5 graphs (graph500: 3.6 vs 4.6 GB; cit-Patents: 2.0 vs 3.7 GB), but higher on Flickr (452 vs 306 MB).
2. **BCHN's hierarchy costs time and buys nothing on these streams.**
   - BCHN gets faster as β grows and the number of levels shrinks. At β = 25, the paper's regime, every vertex stays on one level, because β⁴ > Δ on all 5 graphs.
   - With β = 2, vertices move up 0.002–0.017 times per update, and moved **down 0 times** in the 200k-update phase. Downward moves occur only in the churn tests.
3. **Real conflicts are rare in random streams.**
   - Both algorithms start with random colours over Δ+1, so an inserted edge is monochromatic with probability about 1/(Δ+1).
   - That gives 0.03 recolours per update on roadNet (Δ = 12) and about 10⁻⁴ or fewer on the social graphs.
   - So most of the measured time is bookkeeping (hash maps, levels), not recolouring.
   - Starting with all colours at 0 (`zero init`) raises recolours during the load phase by 7× (roadNet) to over 100× (social graphs), but changes the time per update by at most about 25%.
4. **Naive first-fit is the fastest and uses far fewer colours (6–349).** It has no work guarantee, but random streams never punish that. G1 and BCHN both use **Δ+1 colours** (13 to 107,401), because they sample uniformly from the whole palette. That is how they get their bounds **[Follows]**. This matches what we saw with the parallel G1 in `orientation-g1/`.
5. **Updating beats recolouring from scratch** for batches up to about 13k–3.8M updates, depending on the graph and algorithm. The bigger the graph, the larger the batch that dynamic handling can absorb.

### Which is better?
For implementation in practice, **G1 [Interpretation]**:
- It is simpler, with no level maintenance.
- It is 1.6–4.8× faster here than BCHN with a real hierarchy.
- It has the stronger guarantee: O(1) expected worst-case, against BCHN's O(log Δ) expected amortized **[Paper says]**.

BCHN is historically important. It was the first to reach O(log Δ) with (Δ+1) colours. But on these graphs its degree-based hierarchy is pure overhead.

Neither algorithm reduces the colour count. A smaller palette needs a different idea, such as the orientation-based design in `orientation-g1/docs/DESIGN_orientation_colouring.md`.

### Caveats
- **Single-update and sequential** by design ("don't overcomplicate"). The batch-parallel GPU version of G1 is the separate `orientation-g1/` code.
- **Random, oblivious update streams.** They do not stress worst cases, which is exactly where the guarantees matter. An adaptive adversary that targets the random colours is outside both papers' model **[Paper says]**.
- **BCHN at β = 2 and 4 is outside the paper's proven range (β > 20).** We include those runs only because β > 20 leaves no hierarchy on real graphs **[Follows]**.
- **Seeds:** 1 seed for cit-Patents and graph500 (one process takes minutes); 3 seeds elsewhere. The seed spread is in `results/summary.md` and is mostly within ±15%. The widest are roadNet G1 with zero init (0.51–0.71 µs) and Flickr BCHN β = 2 (1.47–1.98 µs).
- **Implementation status:** we found no earlier implementation of either full algorithm. A JGAA 2024 study (Theunis & Roeloffzen, Python) implements only Bhattacharya et al.'s warm-up. Our search was not exhaustive **[Interpretation]**.
