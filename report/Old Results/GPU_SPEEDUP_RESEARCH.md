# Making the GPU colouring faster (research, 17 Nov 2026)

Code looked at: `dyncolor/src/gpu_bench.cu`. Numbers: `results/gpu_bench.csv` (Colab Tesla T4).
Nothing here has been run yet. Gains marked "guess" are estimates.

## The short answer

- **Small batches are slow because the CPU waits for the GPU 3–5 times per batch**, not because the kernels do much work. Each wait costs about 12–15 µs.
- A batch of 100 costs about **60–90 µs**. Almost all of that is waiting, copying and launching.
- **Biggest fix:** send the batch once, let the GPU run delete → insert → all fix rounds on its own, and only read the answer at the end. (Guess: 60–90 µs → 15–25 µs per batch.)
- **Atomics:** an atomic is cheap when threads hit different places. It is slow only when many threads hit **the same place at the same time**, because they queue up. The fix is not "more atomics" but **fewer threads touching the same place**: add up inside a warp or block first, then do one atomic, or give each hub to one owner.
- **Hubs:** one thread walks a hub's whole list alone (up to 1,300–2,400 neighbours for naive). Give big vertices a whole warp (32 threads).

## 1. Where the time goes now

What one batch does today (G1, 1 fix round):

| step | what happens | waits for GPU? |
|---|---|---|
| delete | copy ids in, launch `KDel`, `dsync()` | 2 (copy, sync) |
| insert | copy ids in, launch `KIns` | 1 (copy) |
| fix round | copy `qn` out, launch `KG1Fix` + `KG1Check`, memset | 1 per round |
| end of fix | copy `qn` out again (to see it is 0) | 1 |
| rebuild check | copy `h.used` out | 1 |
| end | `dsync()` | 1 |

Why each copy is a wait: the host arrays are normal `std::vector` memory, so `cudaMemcpy` blocks until done.

What the measurements say (from `gpu_bench.csv`, batch 100, so 50 deletes + 50 inserts):

| graph, algo | delete step | insert step | fix rounds per batch |
|---|---|---|---|
| Slashdot, G1 | ~16 µs | ~41 µs | 0.01 |
| roadNet, naive | ~13 µs | ~51 µs | 1.0 |
| roadNet, G1 | ~18 µs | ~70 µs | 1.1 (max 3) |
| Flickr, naive | ~20 µs | **~167 µs** | 0.86 |

- The delete step does almost nothing but still costs 13–18 µs: that is one copy + one launch + one wait.
- Slashdot G1 insert has almost no fix rounds but costs ~41 µs: 3 waits.
- Each extra fix round adds ~15–20 µs.
- Flickr naive is the exception: ~167 µs is real work. One thread scans a hub's 1,300+ neighbours alone (see section 4).
- At batch 100,000 the same fixed cost is under 10% of the time. That is why big batches are fast.

Not a problem: table rebuilds. They happen only 1–13 times per whole run (`rebuilds` column).

## 2. Fixes for launch / wait cost (ranked, easiest first)

**A. Stop waiting in the middle (easy).**
- Use pinned host memory (`cudaMallocHost`) for the ids and `cudaMemcpyAsync`. Copies then queue up instead of blocking.
- Remove the `dsync()` after delete. Delete and insert go to the same stream, so order is kept anyway.
- Check `h.used` on the GPU: the kernel sets a "table is half full" flag; read it only at the end, or every 100 batches.
- Send deletes and inserts in **one** copy (one array, a split index).
- Guess: about half the fixed cost goes.
- Source: NVIDIA, "How to Optimize Data Transfers in CUDA" (pinned memory, async copies).

**B. Let the GPU run the fix loop itself (medium). This removes the per-round `qn` copy.**
Three ways, pick one:
1. **CUDA Graph with a "while" node** (CUDA 12.4 or newer; check `nvcc --version` on Colab). Record delete, insert, fix, check once. A small kernel sets "keep going" if `qn > 0`. One launch per batch. Sources: NVIDIA blog "Dynamic Control Flow in CUDA Graphs with Conditional Nodes"; NVIDIA "Getting Started with CUDA Graphs".
2. **One block for small batches (simplest).** A batch of 100–1,000 fits in one block of 1,024 threads. Do delete, insert and every fix round in one kernel, with `__syncthreads()` between steps. Block barriers cost well under 1 µs. One launch, one copy out.
3. **One persistent kernel for any batch size** (cooperative launch + `grid.sync()`). Same idea for big batches. Source: Gupta et al., "A Study of Persistent Threads Style GPU Programming" (InPar 2012); CUDA cooperative groups docs.
- Kernels must then read the queue size from GPU memory (loop `for i = tid; i < *qn; i += stride`) instead of the host sizing the launch.
- Guess: batch 100 drops to roughly 15–25 µs total, so about 0.15–0.25 µs per update. That would beat the CPU (0.37 µs for G1 on Slashdot) instead of losing to it.

**C. Fuse kernels (small extra).**
- `KDel` + `KIns` can be one kernel for G1, because they only add/subtract counts and do not change colours. Careful case: an edge deleted and re-inserted in the same batch. Cancel those on the host first.
- `Fix` + `Check` cannot be fused without a barrier (Check needs all Fixes done). With option B.2 or B.3 the barrier is cheap, so they become one kernel anyway.

**D. Fix the timing too.** The benchmark adds a forced wait between delete and insert so it can time them apart. Time the whole batch instead, and use `nsys` once on Colab to see the real split.

## 3. Atomics: where they are and what to do

Hot spots in today's code (many threads, **same** address):

| atomic | where | how hot |
|---|---|---|
| `qn` (queue size) | every `push` | every clash/refresh, all threads |
| `h.used` | every new hash key | every insert that makes a new key; all 2.3M threads in a rebuild |
| `stat[0..2]` | every recolour | every recolour thread |
| `(hub, colour)` count slot | `hadd` | many batch edges at one hub with same colour (big batches, skewed graphs; this is what PLAN_G1 C5 measured) |

Not hot: `mark[w]` exchange, and most `hadd` calls (different vertex/colour, so different slots).

Fixes, from simple to bigger:

1. **Warp-aggregated atomics for `qn`, `h.used` and stats.** The 32 threads of a warp count how many of them want to add (`__ballot_sync` + `__popc`), one thread does one `atomicAdd`, and each thread gets its own spot back. 32× fewer atomics on that address. Source: NVIDIA blog "CUDA Pro Tip: Optimized Filtering with Warp-Aggregated Atomics" (also says the compiler does this automatically only in simple cases).
2. **Stats: count per block in shared memory, flush once per block.** Or turn them off in timed runs.
3. **Don't count `h.used` at all.** Instead, set a flag if any probe gets too long. One flag write instead of a counter.
4. **Pre-combine the batch for hubs (the "other way" without atomics).** Sort the batch's count changes by key `(vertex, colour)`, add equal keys together (`cub::DeviceRadixSort` + `cub::DeviceReduce::ReduceByKey`), then apply one change per key. A hub then gets one update instead of thousands. Only worth it for big batches on skewed graphs; for small batches the sort costs more than it saves.
5. **One owner per hub.** Group the batch by endpoint (same sort), and let one warp handle all updates of one vertex. Inside the warp, add up with shuffles (`__shfl_down_sync`), then one write. No fight over the address at all.

Why "more atomics" lost before: putting atomics where many threads aim at one hub just makes them queue. Options 1, 4 and 5 all work by making fewer threads touch that one place.

## 4. Hubs: give big vertices more threads

- Today one thread handles one vertex, whatever its size. In `KNaiveFix` that thread reads up to 1,300–2,400 neighbours alone; in `KG1Fix` it does up to ~540 hash updates alone. The whole batch waits for the slowest thread.
- Known fix from GPU graph work: split the queue by size. Small vertices: 1 thread. Medium: 1 warp. Huge: 1 block. Sources: Merrill, Garland, Grimshaw, "Scalable GPU Graph Traversal" (PPoPP 2012); Gunrock (Wang et al., PPoPP 2016).
- Naive with a warp: the 32 threads each read 1/32 of the list and mark used colours in a shared-memory bit array; then find the first free colour with `__ballot_sync`/`__ffs`. Similar to Deveci et al., "Parallel Graph Coloring for Manycore Architectures" (IPDPS 2016), which uses bit sets for forbidden colours.
- G1 with a warp: the 32 threads share the ~540 `hadd` calls.
- Expected: the big win is Flickr naive (~167 µs insert step at batch 100). Small change for roadNet (no hubs).

## 5. Smaller items

- **Hash table is huge** (2^25 slots, about 400 MB for Flickr). Every lookup is a memory miss. A smaller table, or per-vertex count blocks sized by degree (like `orientation-g1/include/count_map.hpp`), would be faster per lookup. Medium work, medium gain.
- **Keys are never removed** (a count of 0 stays), so the table slowly fills and rebuilds. Fine for now, since rebuilds are rare.
- **Merging small batches** (wait until 1,000 updates pile up) also hides the fixed cost, but it delays answers, so it changes the problem. Mention it, don't rely on it.

## 6. Suggested order

1. A (pinned memory, async copies, fewer waits) + D (time whole batch). Quick, safe.
2. B.2 (one-block kernel for small batches). Biggest gain for batch 100–1,000.
3. Section 3 item 1 (warp-aggregated `push`/stats/`used`).
4. Section 4 (warp per hub), mainly for naive on Flickr.
5. Later: B.1 or B.3 for all batch sizes, pre-combining for big skewed batches, smaller hash table.

All need a Colab T4 run to confirm, with the same `--check 1` correctness check as now.

## Sources

- [NVIDIA: Dynamic Control Flow in CUDA Graphs with Conditional Nodes](https://developer.nvidia.com/blog/dynamic-control-flow-in-cuda-graphs-with-conditional-nodes)
- [NVIDIA: Getting Started with CUDA Graphs](https://developer.nvidia.com/blog/cuda-graphs)
- [NVIDIA: Employing CUDA Graphs in a Dynamic Environment](https://developer.nvidia.com/blog/employing-cuda-graphs-in-a-dynamic-environment/)
- [NVIDIA: CUDA Pro Tip, Optimized Filtering with Warp-Aggregated Atomics](https://developer.nvidia.com/blog/cuda-pro-tip-optimized-filtering-warp-aggregated-atomics/)
- [Deveci et al., Parallel Graph Coloring for Manycore Architectures (IPDPS 2016)](https://ieeexplore.ieee.org/document/7516086)
- [NVIDIA forum: many small kernels 10× slower than one kernel](https://forums.developer.nvidia.com/t/launch-of-many-small-kernels-10x-slower-compared-to-one-kernel/350194)
- Merrill, Garland, Grimshaw, "Scalable GPU Graph Traversal", PPoPP 2012.
- Wang et al., "Gunrock: A High-Performance Graph Processing Library on the GPU", PPoPP 2016.
- Gupta, Stuart, Owens, "A Study of Persistent Threads Style GPU Programming for GPGPU Workloads", InPar 2012.
- NVIDIA, "How to Optimize Data Transfers in CUDA C/C++" (pinned memory).
