// gpu_bench_opt.cu - gpu_bench.cu plus the speed-ups of GPU_SPEEDUP_RESEARCH.md.
// One binary runs both: --opt 0 is exactly the old code path, --opt 1 the new one.
//
// What --opt 1 changes (same colouring rules, same random draws):
//  A. pinned host buffer, ONE async copy per batch (deletions and insertions in one
//     array), no wait between deletions and insertions, the "table half full" counter
//     read in the same small copy as the queue sizes. One wait per batch.
//  B. batches of <= --onemax updates (default 2048) run as ONE kernel of one block
//     (1024 threads): deletions, insertions and every fix round, with block barriers
//     between steps. No host round trips inside a batch.
//     Bigger batches: one kernel for deletions+insertions, then the fix loop as before
//     (one small copy per round).
//  C. warp-aggregated atomics for the queue counter and the hash "used" counter;
//     recolour statistics are summed per block in shared memory.
//  D. one WARP per queued vertex in the fix and check steps (32 threads share a
//     vertex's neighbour list), for both naive and G1. G1 tries its first 32 random
//     colours in parallel and keeps the first free one, so it picks the same colour
//     as the sequential loop would. Naive finds the smallest free colour with a vote.
//  Timing: --opt 1 rows time the whole batch (ins_us / del_us = -1).
//
// ---- original header of gpu_bench.cu:
// gpu_bench.cu - batch-parallel naive and G1 colouring on the GPU, compared
// with the sequential CPU versions (baselines.hpp NaiveDyn, g1.hpp G1).
//
// Build on a machine with CUDA:   nvcc -O3 -std=c++17 -Iinclude -o gpu_bench GPU_benchmarksuites/gpu_bench.cu
// Build without a GPU (test only): g++ -O2 -std=c++17 -fopenmp -Iinclude -x c++ -o gpu_emu GPU_benchmarksuites/gpu_bench.cu
//   (same code; each "GPU thread" becomes a loop step on CPU threads, with real atomics,
//    so races between threads are exercised too)
//
//   ./gpu_bench --graph data/x_adj.tsv [--seed 1] [--batches 100,1000,10000,100000]
//               [--updates 200000] [--algos naive,g1] [--cpu 1] [--check 1] [--header]
//
// Protocol = bench.cpp: U = input graph, Delta = max degree of U, a random 10% of U
// starts absent, the other 90% is inserted ("load"), then --updates random updates
// (half inserts, half deletes). Each batch of B updates = B/2 deletions, then B/2
// insertions. The GPU handles a whole batch at once:
//   1. all deletions in parallel, 2. all insertions in parallel (each finds clashes),
//   3. repeat: every clashing vertex picks a new colour in parallel; then look for
//      clashes between vertices that changed at the same time; stop when none are left.
// The CPU versions do the same updates one at a time.
//
// The graph on the GPU: U stored once as CSR with a present/absent flag per slot, so an
// update just flips two flags. For G1 each adjacency list is sorted by level (high
// first), so NB>=(v) and NB>(v) are prefixes. LEU (colour counts of lower-or-equal
// neighbours) is one GPU hash table (v,colour) -> count, rebuilt when it fills up.
#include <chrono>
#include <cstring>
#include "baselines.hpp"
#include "g1.hpp"

#ifdef __CUDACC__
#include <cuda_runtime.h>
#include <cooperative_groups.h>
namespace cg = cooperative_groups;
#define DEV __device__
#else
#include <omp.h>
#define DEV
#endif

using namespace dc;
typedef unsigned long long u64;
constexpr u64 EMPTY = ~0ULL;

// ---------------------------------------------------------------- portability layer
#ifdef __CUDACC__
#define CK(x)                                                                                    \
  do {                                                                                           \
    cudaError_t e_ = (x);                                                                        \
    if (e_ != cudaSuccess) fail(std::string("CUDA: ") + cudaGetErrorString(e_) + " at " #x);     \
  } while (0)
DEV inline int a_add(int* p, int d) { return atomicAdd(p, d); }
DEV inline void a_addll(long long* p, long long d) { atomicAdd((u64*)p, (u64)d); }
DEV inline u64 a_cas(u64* p, u64 c, u64 v) { return atomicCAS(p, c, v); }
DEV inline int a_exch(int* p, int v) { return atomicExch(p, v); }
DEV inline void a_maxll(long long* p, long long v) { atomicMax((u64*)p, (u64)v); }  // v >= 0
DEV inline void fence() { __threadfence(); }
template <class T> DEV inline T ld(const T* p) { return *(volatile const T*)p; }
template <class T> DEV inline void st(T* p, T v) { *(volatile T*)p = v; }
template <class F> __global__ void kgo(F f, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) f(i);
}
template <class F> void launch(int n, const F& f) {
  if (n > 0) kgo<<<(n + 255) / 256, 256>>>(f, n);
}
template <class T> T* dalloc(size_t n) {
  T* p = nullptr;
  CK(cudaMalloc(&p, std::max<size_t>(1, n) * sizeof(T)));
  CK(cudaMemset(p, 0, std::max<size_t>(1, n) * sizeof(T)));
  return p;
}
template <class T> void dfree(T* p) { cudaFree(p); }
template <class T> void h2d(T* d, const T* h, size_t n) { CK(cudaMemcpy(d, h, n * sizeof(T), cudaMemcpyHostToDevice)); }
template <class T> void d2h(T* h, const T* d, size_t n) { CK(cudaMemcpy(h, d, n * sizeof(T), cudaMemcpyDeviceToHost)); }
template <class T> void dset(T* d, int byte, size_t n) { CK(cudaMemset(d, byte, n * sizeof(T))); }
static void dsync() { CK(cudaDeviceSynchronize()); CK(cudaGetLastError()); }
// ---- opt additions (CUDA)
constexpr int WIDTH = 32;  // threads per vertex in the warp kernels
DEV inline int agg_inc(int* p) {  // warp-aggregated atomicAdd(p, 1): one atomic per warp
  cg::coalesced_group g = cg::coalesced_threads();
  int prev = 0;
  if (g.thread_rank() == 0) prev = atomicAdd(p, (int)g.size());
  return g.shfl(prev, 0) + (int)g.thread_rank();
}
DEV inline unsigned wballot(bool b) { return __ballot_sync(0xffffffffu, b); }
DEV inline int wffs(unsigned b) { return __ffs((int)b); }
DEV inline bool wany(bool b) { return __any_sync(0xffffffffu, b); }
DEV inline int wbcast0(int x) { return __shfl_sync(0xffffffffu, x, 0); }
DEV inline void wsync() { __syncwarp(); }
#define BARRIER() __syncthreads()
template <class F> __global__ void kwarp(F f, int n) {  // one warp per item
  __shared__ long long bs[8];
  if (threadIdx.x < 8) bs[threadIdx.x] = 0;
  __syncthreads();
  int w = (int)((blockIdx.x * (unsigned)blockDim.x + threadIdx.x) / WIDTH), lane = threadIdx.x % WIDTH;
  if (w < n) f(w, lane, bs);
  __syncthreads();
  if (threadIdx.x < 8 && bs[threadIdx.x]) {
    if (threadIdx.x == 1) atomicMax((u64*)&f.g.stat[1], (u64)bs[1]);
    else atomicAdd((u64*)&f.g.stat[threadIdx.x], (u64)bs[threadIdx.x]);
  }
}
template <class F> void launch_warp(int n, const F& f) {
  if (n > 0) kwarp<<<(n + 7) / 8, 256>>>(f, n);
}
template <class B> __global__ void kone(B b) {  // one block runs a whole batch
  __shared__ long long bs[8];
  if (threadIdx.x < 8) bs[threadIdx.x] = 0;
  __syncthreads();
  b(threadIdx.x, blockDim.x, bs);
  __syncthreads();
  if (threadIdx.x < 8 && bs[threadIdx.x]) {
    if (threadIdx.x == 1) atomicMax((u64*)&b.g.stat[1], (u64)bs[1]);
    else atomicAdd((u64*)&b.g.stat[threadIdx.x], (u64)bs[threadIdx.x]);
  }
}
template <class B> void launch_one(const B& b) { kone<<<1, 1024>>>(b); }
template <class T> T* halloc_pinned(size_t n) {
  T* p = nullptr;
  CK(cudaMallocHost(&p, std::max<size_t>(1, n) * sizeof(T)));
  return p;
}
template <class T> void hfree_pinned(T* p) { cudaFreeHost(p); }
template <class T> void h2d_async(T* d, const T* h, size_t n) { CK(cudaMemcpyAsync(d, h, n * sizeof(T), cudaMemcpyHostToDevice, 0)); }
template <class T> void d2h_async(T* h, const T* d, size_t n) { CK(cudaMemcpyAsync(h, d, n * sizeof(T), cudaMemcpyDeviceToHost, 0)); }
template <class T> void dset_async(T* d, int byte, size_t n) { CK(cudaMemsetAsync(d, byte, n * sizeof(T), 0)); }
static void ssync() { CK(cudaStreamSynchronize(0)); CK(cudaGetLastError()); }
static std::string device_name() {
  cudaDeviceProp p;
  CK(cudaGetDeviceProperties(&p, 0));
  return p.name;
}
#else
inline int a_add(int* p, int d) { return __atomic_fetch_add(p, d, __ATOMIC_RELAXED); }
inline void a_addll(long long* p, long long d) { __atomic_fetch_add(p, d, __ATOMIC_RELAXED); }
inline u64 a_cas(u64* p, u64 c, u64 v) {
  __atomic_compare_exchange_n(p, &c, v, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
  return c;
}
inline int a_exch(int* p, int v) { return __atomic_exchange_n(p, v, __ATOMIC_RELAXED); }
inline void a_maxll(long long* p, long long v) {
  long long c = __atomic_load_n(p, __ATOMIC_RELAXED);
  while (c < v && !__atomic_compare_exchange_n(p, &c, v, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
  }
}
inline void fence() { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
template <class T> inline T ld(const T* p) { return __atomic_load_n(p, __ATOMIC_RELAXED); }
template <class T> inline void st(T* p, T v) { __atomic_store_n(p, v, __ATOMIC_RELAXED); }
template <class F> void launch(int n, const F& f) {
#pragma omp parallel for schedule(dynamic, 64)
  for (int i = 0; i < n; ++i) f(i);
}
template <class T> T* dalloc(size_t n) { return (T*)std::calloc(std::max<size_t>(1, n), sizeof(T)); }
template <class T> void dfree(T* p) { std::free(p); }
template <class T> void h2d(T* d, const T* h, size_t n) { std::memcpy(d, h, n * sizeof(T)); }
template <class T> void d2h(T* h, const T* d, size_t n) { std::memcpy(h, d, n * sizeof(T)); }
template <class T> void dset(T* d, int byte, size_t n) { std::memset(d, byte, n * sizeof(T)); }
static void dsync() {}
static std::string device_name() { return "cpu-emulation-" + std::to_string(omp_get_max_threads()) + "thr"; }
// ---- opt additions (emulation): a "warp" is one CPU thread with one lane, so the
// warp code below runs its lane loops sequentially and gives the same answers
constexpr int WIDTH = 1;
inline int agg_inc(int* p) { return a_add(p, 1); }
inline unsigned wballot(bool b) { return b ? 1u : 0u; }
inline int wffs(unsigned b) { return __builtin_ffs((int)b); }
inline bool wany(bool b) { return b; }
inline int wbcast0(int x) { return x; }
inline void wsync() { fence(); }
#define BARRIER() _Pragma("omp barrier")
template <class F> void launch_warp(int n, const F& f) {
#pragma omp parallel for schedule(dynamic, 16)
  for (int i = 0; i < n; ++i) f(i, 0, f.g.stat);
}
template <class B> void launch_one(const B& b) {
  int T = omp_get_max_threads();
#pragma omp parallel num_threads(T)
  b(omp_get_thread_num(), omp_get_num_threads(), b.g.stat);
}
template <class T> T* halloc_pinned(size_t n) { return (T*)std::calloc(std::max<size_t>(1, n), sizeof(T)); }
template <class T> void hfree_pinned(T* p) { std::free(p); }
template <class T> void h2d_async(T* d, const T* h, size_t n) { std::memcpy(d, h, n * sizeof(T)); }
template <class T> void d2h_async(T* h, const T* d, size_t n) { std::memcpy(h, d, n * sizeof(T)); }
template <class T> void dset_async(T* d, int byte, size_t n) { std::memset(d, byte, n * sizeof(T)); }
static void ssync() {}
#endif

// ---------------------------------------------------------------- device helpers
DEV inline u64 hmix(u64 x) {
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL;
  x ^= x >> 33;
  return x;
}
DEV inline u64 rnd(u64 seed, u64 a, u64 b) { return hmix(hmix(seed * 0x9e3779b97f4a7c15ULL ^ a) + b * 0xbf58476d1ce4e5b9ULL); }
DEV inline double unif(u64 z) { return (double)(z >> 11) * (1.0 / 9007199254740992.0); }
DEV inline int below(u64 z, int n) { return (int)(((z >> 32) * (u64)n) >> 32); }

struct Hash {
  u64* key;
  int* val;
  int* used;
  u64 mask;
  int agg;  // opt: warp-aggregated "used" counter
};
DEV inline void hadd(const Hash& h, int v, int c, int d) {
  u64 k = ((u64)(unsigned)v << 32) | (unsigned)c;
  u64 s = hmix(k) & h.mask;
  for (u64 probe = 0; probe <= h.mask; ++probe, s = (s + 1) & h.mask) {
    u64 cur = ld(&h.key[s]);
    if (cur == EMPTY) {
      cur = a_cas(&h.key[s], EMPTY, k);
      if (cur == EMPTY) {
        if (h.agg) agg_inc(h.used);
        else a_add(h.used, 1);
        a_add(&h.val[s], d);
        return;
      }
    }
    if (cur == k) {
      a_add(&h.val[s], d);
      return;
    }
  }
}
DEV inline int hget(const Hash& h, int v, int c) {
  u64 k = ((u64)(unsigned)v << 32) | (unsigned)c;
  u64 s = hmix(k) & h.mask;
  for (u64 probe = 0; probe <= h.mask; ++probe, s = (s + 1) & h.mask) {
    u64 cur = ld(&h.key[s]);
    if (cur == k) return ld(&h.val[s]);
    if (cur == EMPTY) return 0;
  }
  return 0;
}

// all device pointers
struct DG {
  int n, Delta;
  u64 seed;
  long long *off, *su, *sv;  // CSR offsets; slot of each edge in its two lists
  int *adj, *eu, *ev;
  unsigned char* fl;  // slot present?
  int *col, *mark, *inR;
  int* scratch;  // naive: per-vertex colour marks, vertex v uses [off[v]+v, off[v+1]+v]
  // G1
  signed char* lv;
  int *ge, *gt;  // # neighbours (in U) with level >= / > own; they come first in the list
  u64* ts;
  float* refp;  // refresh probability 1e-4 / theta(v)
  Hash h;
  long long* stat;  // 0 recolours, 1 max scan, 2 total scan, 3 sample fallbacks, 4 stuck
  int agg;          // opt: warp-aggregated queue pushes
};
DEV inline void push(const DG& g, int* q, int* qn, int w, int stamp) {
  if (a_exch(&g.mark[w], stamp) != stamp) q[g.agg ? agg_inc(qn) : a_add(qn, 1)] = w;
}
DEV inline int higher(const DG& g, int a, int b) {
  if (g.lv[a] != g.lv[b]) return g.lv[a] > g.lv[b] ? a : b;
  return ld(&g.ts[a]) > ld(&g.ts[b]) ? a : b;
}

// ---------------------------------------------------------------- kernels
struct KDel {
  DG g;
  const int* ids;
  bool g1;
  DEV void operator()(int i) const {
    int e = ids[i];
    g.fl[g.su[e]] = 0;
    g.fl[g.sv[e]] = 0;
    if (g1) {
      int u = g.eu[e], v = g.ev[e];
      if (g.lv[u] <= g.lv[v]) hadd(g.h, v, g.col[u], -1);
      if (g.lv[v] <= g.lv[u]) hadd(g.h, u, g.col[v], -1);
    }
  }
};
struct KIns {
  DG g;
  const int* ids;
  bool g1;
  int *q, *qn, stamp;
  u64 salt;
  DEV void operator()(int i) const {
    int e = ids[i];
    int u = g.eu[e], v = g.ev[e];
    g.fl[g.su[e]] = 1;
    g.fl[g.sv[e]] = 1;
    if (!g1) {
      if (g.col[u] == g.col[v]) push(g, q, qn, u > v ? u : v, stamp);
      return;
    }
    if (g.lv[u] <= g.lv[v]) hadd(g.h, v, g.col[u], 1);
    if (g.lv[v] <= g.lv[u]) hadd(g.h, u, g.col[v], 1);
    if (g.col[u] == g.col[v]) push(g, q, qn, higher(g, u, v), stamp);
    if (unif(rnd(g.seed, salt + (u64)i, 1)) < g.refp[u]) push(g, q, qn, u, stamp);
    if (unif(rnd(g.seed, salt + (u64)i, 2)) < g.refp[v]) push(g, q, qn, v, stamp);
  }
};
// naive: every queued vertex takes the smallest colour not used by its neighbours
struct KNaiveFix {
  DG g;
  const int* q;
  int r;
  DEV void operator()(int i) const {
    int v = q[i];
    g.inR[v] = r;
    long long s0 = g.off[v], s1 = g.off[v + 1];
    int d = (int)(s1 - s0);
    int* mk = g.scratch + s0 + v;
    for (long long j = s0; j < s1; ++j)
      if (g.fl[j]) {
        int c = ld(&g.col[g.adj[j]]);
        if (c <= d) mk[c] = r;
      }
    int c = 0;
    while (mk[c] == r) ++c;
    st(&g.col[v], c);
    a_addll(&g.stat[0], 1);
    a_maxll(&g.stat[1], d);
    a_addll(&g.stat[2], d);
  }
};
// naive: two neighbours that changed in the same round and got the same colour:
// the larger id tries again next round
struct KNaiveCheck {
  DG g;
  const int* q;
  int r, *q2, *qn2;
  DEV void operator()(int i) const {
    int v = q[i], cv = g.col[v];
    for (long long j = g.off[v]; j < g.off[v + 1]; ++j)
      if (g.fl[j]) {
        int x = g.adj[j];
        if (x < v && g.inR[x] == r && g.col[x] == cv) {
          push(g, q2, qn2, v, r + 1);
          return;
        }
      }
  }
};
// G1 Recolor(v), without the recursion: c(v) leaves LEU(w) for w in NB>=(v),
// a random free colour (LEU(v) count 0) is drawn, and enters LEU(w)
struct KG1Fix {
  DG g;
  const int* q;
  int r, *q2, *qn2;
  DEV void operator()(int i) const {
    int v = q[i];
    g.inR[v] = r;
    st(&g.ts[v], ((u64)r << 32) | (u64)(unsigned)v);
    int old = g.col[v];
    long long s0 = g.off[v], s1 = s0 + g.ge[v];
    for (long long j = s0; j < s1; ++j)
      if (g.fl[j]) hadd(g.h, g.adj[j], old, -1);
    fence();
    int c = -1;
    for (int t = 0; t < 64 && c < 0; ++t) {
      int x = below(rnd(g.seed, ((u64)r << 32) | (u64)(unsigned)v, (u64)t + 7), g.Delta + 1);
      if (hget(g.h, v, x) <= 0) c = x;
    }
    if (c < 0) {  // exact: uniform over the free colours
      a_addll(&g.stat[3], 1);
      int f = 0;
      for (int x = 0; x <= g.Delta; ++x) f += hget(g.h, v, x) <= 0;
      if (f > 0) {
        int k = below(rnd(g.seed, ((u64)r << 32) | (u64)(unsigned)v, 99), f);
        for (int x = 0; x <= g.Delta && c < 0; ++x)
          if (hget(g.h, v, x) <= 0 && k-- == 0) c = x;
      }
    }
    if (c < 0) {  // nothing looked free (other threads mid-change): keep colour, retry
      c = old;
      a_addll(&g.stat[4], 1);
      push(g, q2, qn2, v, r + 1);
    }
    st(&g.col[v], c);
    for (long long j = s0; j < s1; ++j)
      if (g.fl[j]) hadd(g.h, g.adj[j], c, 1);
    a_addll(&g.stat[0], 1);
    a_maxll(&g.stat[1], g.ge[v]);
    a_addll(&g.stat[2], g.ge[v]);
  }
};
// G1: after the round, any clash on an edge (v, w) with w in NB>=(v): the endpoint with
// the larger (level, timestamp) recolours next round. That covers G1's evictions (w
// above v) and clashes between vertices that changed in the same round. Also Refresh(w)
// for w in NB>(v).
struct KG1Check {
  DG g;
  const int* q;
  int r, *q2, *qn2;
  DEV void operator()(int i) const {
    int v = q[i], cv = g.col[v];
    long long s0 = g.off[v], sg = s0 + g.gt[v], s1 = s0 + g.ge[v];
    for (long long j = s0; j < s1; ++j)
      if (g.fl[j]) {
        int w = g.adj[j];
        if (g.col[w] == cv) push(g, q2, qn2, higher(g, v, w), r + 1);
        if (j < sg && unif(rnd(g.seed, ((u64)r << 32) | (u64)(unsigned)v, 1000 + (u64)(j - s0))) < g.refp[w])
          push(g, q2, qn2, w, r + 1);
      }
  }
};
struct KRebuild {
  DG g;
  DEV void operator()(int e) const {
    if (!g.fl[g.su[e]]) return;
    int u = g.eu[e], v = g.ev[e];
    if (g.lv[u] <= g.lv[v]) hadd(g.h, v, g.col[u], 1);
    if (g.lv[v] <= g.lv[u]) hadd(g.h, u, g.col[v], 1);
  }
};

// ---------------------------------------------------------------- opt kernels
DEV inline void sadd(long long* bs, int k, long long d) { a_addll(&bs[k], d); }
DEV inline void smax(long long* bs, int k, long long d) { a_maxll(&bs[k], d); }

// warp versions of the four per-vertex steps. All WIDTH lanes of a warp call them
// together (lane = 0..WIDTH-1); bs = per-block statistics.
DEV inline void g1_fix_w(const DG& g, int v, int r, int* q2, int* qn2, int lane, long long* bs) {
  if (lane == 0) g.inR[v] = r, st(&g.ts[v], ((u64)r << 32) | (u64)(unsigned)v);
  int old = g.col[v];
  long long s0 = g.off[v], s1 = s0 + g.ge[v];
  for (long long j = s0 + lane; j < s1; j += WIDTH)
    if (g.fl[j]) hadd(g.h, g.adj[j], old, -1);
  wsync();
  fence();
  int c = -1;
  u64 key = ((u64)r << 32) | (u64)(unsigned)v;
  for (int base = 0; base < 64 && c < 0; base += WIDTH) {  // trials base..base+WIDTH-1 at once
    int t = base + lane;
    int x = below(rnd(g.seed, key, (u64)t + 7), g.Delta + 1);
    unsigned b = wballot(t < 64 && hget(g.h, v, x) <= 0);
    if (b) c = below(rnd(g.seed, key, (u64)(base + wffs(b) - 1) + 7), g.Delta + 1);
  }
  if (c < 0) {  // rare: exact scan by lane 0, as in KG1Fix
    if (lane == 0) {
      sadd(bs, 3, 1);
      int f = 0;
      for (int x = 0; x <= g.Delta; ++x) f += hget(g.h, v, x) <= 0;
      if (f > 0) {
        int k = below(rnd(g.seed, key, 99), f);
        for (int x = 0; x <= g.Delta && c < 0; ++x)
          if (hget(g.h, v, x) <= 0 && k-- == 0) c = x;
      }
      if (c < 0) {
        c = old;
        sadd(bs, 4, 1);
        push(g, q2, qn2, v, r + 1);
      }
    }
    c = wbcast0(c);
  }
  if (lane == 0) {
    st(&g.col[v], c);
    sadd(bs, 0, 1), smax(bs, 1, g.ge[v]), sadd(bs, 2, g.ge[v]);
  }
  for (long long j = s0 + lane; j < s1; j += WIDTH)
    if (g.fl[j]) hadd(g.h, g.adj[j], c, 1);
}
DEV inline void g1_check_w(const DG& g, int v, int r, int* q2, int* qn2, int lane) {
  int cv = g.col[v];
  long long s0 = g.off[v], sg = s0 + g.gt[v], s1 = s0 + g.ge[v];
  for (long long j = s0 + lane; j < s1; j += WIDTH)
    if (g.fl[j]) {
      int w = g.adj[j];
      if (g.col[w] == cv) push(g, q2, qn2, higher(g, v, w), r + 1);
      if (j < sg && unif(rnd(g.seed, ((u64)r << 32) | (u64)(unsigned)v, 1000 + (u64)(j - s0))) < g.refp[w])
        push(g, q2, qn2, w, r + 1);
    }
}
DEV inline void naive_fix_w(const DG& g, int v, int r, int lane, long long* bs) {
  if (lane == 0) g.inR[v] = r;
  long long s0 = g.off[v], s1 = g.off[v + 1];
  int d = (int)(s1 - s0);
  int* mk = g.scratch + s0 + v;
  for (long long j = s0 + lane; j < s1; j += WIDTH)
    if (g.fl[j]) {
      int c = ld(&g.col[g.adj[j]]);
      if (c <= d) st(&mk[c], r);
    }
  wsync();
  int c = -1;
  for (int base = 0; c < 0; base += WIDTH) {  // smallest colour nobody marked (one exists in 0..d)
    int x = base + lane;
    unsigned b = wballot(x > d || ld(&mk[x]) != r);
    if (b) c = base + wffs(b) - 1;
  }
  if (lane == 0) {
    st(&g.col[v], c);
    sadd(bs, 0, 1), smax(bs, 1, d), sadd(bs, 2, d);
  }
}
DEV inline void naive_check_w(const DG& g, int v, int r, int* q2, int* qn2, int lane) {
  int cv = g.col[v];
  bool hit = false;
  for (long long j = g.off[v] + lane; j < g.off[v + 1]; j += WIDTH)
    if (g.fl[j]) {
      int x = g.adj[j];
      if (x < v && g.inR[x] == r && g.col[x] == cv) hit = true;
    }
  if (wany(hit) && lane == 0) push(g, q2, qn2, v, r + 1);
}
struct KFixW {  // multi-block path: one warp per queued vertex
  DG g;
  const int* q;
  int r, *q2, *qn2;
  bool g1;
  DEV void operator()(int i, int lane, long long* bs) const {
    if (g1) g1_fix_w(g, q[i], r, q2, qn2, lane, bs);
    else naive_fix_w(g, q[i], r, lane, bs);
  }
};
struct KCheckW {
  DG g;
  const int* q;
  int r, *q2, *qn2;
  bool g1;
  DEV void operator()(int i, int lane, long long*) const {
    if (g1) g1_check_w(g, q[i], r, q2, qn2, lane);
    else naive_check_w(g, q[i], r, q2, qn2, lane);
  }
};
// deletions ids[0..nd) and insertions ids[nd..nd+ni) in one launch (they never share an edge)
struct KUpd {
  DG g;
  const int* ids;
  int nd;
  bool g1;
  int *q, *qn, stamp;
  u64 salt;
  DEV void operator()(int i) const {
    if (i < nd) KDel{g, ids, g1}(i);
    else KIns{g, ids + nd, g1, q, qn, stamp, salt}(i - nd);
  }
};
// a whole batch in one block: updates, then fix/check rounds until the queue is empty.
// ctr[0], ctr[1] = the two queue sizes, ctr[2] = hash "used", ctr[3] = rounds run (out),
// ctr[4] = 1 if the round limit was hit
struct KOneBatch {
  DG g;
  const int* ids;
  int nd, ni;
  bool g1;
  int *qa, *qb, *ctr, r0;
  u64 salt;
  DEV void operator()(int tid, int nthr, long long* bs) const {
    int* q = qa;
    int* q2 = qb;
    int* qn = ctr;
    int* qn2 = ctr + 1;
    int r = r0;
    for (int i = tid; i < nd + ni; i += nthr) KUpd{g, ids, nd, g1, q, qn, r, salt}(i);
    BARRIER();
    int wid = tid / WIDTH, nw = nthr / WIDTH, lane = tid % WIDTH, rounds = 0;
    for (;;) {
      int k = ld(qn);
      if (k == 0) break;
      if (rounds >= 100000) {
        if (tid == 0) st(&ctr[4], 1);
        break;
      }
      for (int i = wid; i < k; i += nw) {
        if (g1) g1_fix_w(g, q[i], r, q2, qn2, lane, bs);
        else naive_fix_w(g, q[i], r, lane, bs);
      }
      BARRIER();
      for (int i = wid; i < k; i += nw) {
        if (g1) g1_check_w(g, q[i], r, q2, qn2, lane);
        else naive_check_w(g, q[i], r, q2, qn2, lane);
      }
      BARRIER();
      if (tid == 0) st(qn, 0);
      int* t = q;
      q = q2, q2 = t;
      t = qn;
      qn = qn2, qn2 = t;
      ++r, ++rounds;
      BARRIER();
    }
    if (tid == 0) st(&ctr[3], rounds);
  }
};

// ---------------------------------------------------------------- host side
static int hash_mul = 8;  // hash slots >= hash_mul * m (test flag --hashmul; smaller = more rebuilds)
using Clock = std::chrono::steady_clock;
static double secs(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double>(b - a).count(); }

struct Result {
  double load_s = 0, del_s = 0, ins_s = 0, tot_s = 0;  // tot_s: whole batches (opt mode)
  long long n_del = 0, n_ins = 0, batches = 0, rounds = 0, max_rounds = 0, recolours = 0, max_scan = 0,
            sum_scan = 0, fallbacks = 0, stuck = 0, rebuilds = 0, load_max_rounds = 0, load_recolours = 0;
  int colours = 0;
  std::string check = "skipped";
};

struct GpuColour {
  bool g1, opt = false;
  int onemax = 2048;
  int *hbuf = nullptr, *hctr = nullptr, *dctr = nullptr;  // pinned ids / counters, device counters
  int n, Delta, m, L = 0;
  DG g{};
  int *q, *qn, *q2, *qn2, *ids;
  int r = 1;  // round counter, never reused
  u64 batch_no = 0;
  std::vector<int> h_col;
  std::vector<signed char> h_lv;
  std::vector<long long> h_su, h_sv;
  size_t cap = 0;
  Result res;

  GpuColour(const Graph& U, int Delta_, bool g1_, uint64_t seed, int max_batch, bool opt_ = false, int onemax_ = 2048)
      : g1(g1_), opt(opt_), onemax(onemax_), n(U.n), Delta(Delta_) {
    m = (int)U.edges.size();
    h_col.assign(n, 0);
    h_lv.assign(n, 1);
    std::vector<float> refp(n, 0.f);
    if (g1) {  // same draws as the CPU G1 constructor
      L = std::max(1, (int)std::ceil(std::log2((double)std::max(1, Delta))));
      Rng rng(seed);
      for (int v = 0; v < n; ++v) {
        int k = 1;
        while (k <= L && (rng.next() & 1)) ++k;
        h_lv[v] = (signed char)k;
        h_col[v] = (int)rng.below(Delta + 1);
        double th = std::max(1.0, std::ceil(Delta * std::ldexp(1.0, -k) / 100.0));
        refp[v] = (float)(1e-4 / th);
      }
    }
    // CSR of U, each list sorted by neighbour level (high first)
    std::vector<long long> off(n + 1, 0);
    for (auto& e : U.edges) ++off[e.u + 1], ++off[e.v + 1];
    for (int i = 0; i < n; ++i) off[i + 1] += off[i];
    std::vector<std::pair<int, int>> slot(2 * (size_t)m);  // (neighbour, edge id)
    std::vector<long long> p(off.begin(), off.end() - 1);
    for (int e = 0; e < m; ++e) {
      slot[p[U.edges[e].u]++] = {U.edges[e].v, e};
      slot[p[U.edges[e].v]++] = {U.edges[e].u, e};
    }
    std::vector<int> adj(2 * (size_t)m), ge(n), gt(n), eu(m), ev(m);
    h_su.assign(m, 0);
    h_sv.assign(m, 0);
    for (int v = 0; v < n; ++v) {
      auto b = slot.begin() + off[v], en = slot.begin() + off[v + 1];
      std::sort(b, en, [&](const std::pair<int, int>& x, const std::pair<int, int>& y) {
        return h_lv[x.first] != h_lv[y.first] ? h_lv[x.first] > h_lv[y.first] : x.first < y.first;
      });
      int cge = 0, cgt = 0;
      for (long long j = off[v]; j < off[v + 1]; ++j) {
        int w = slot[j].first, e = slot[j].second;
        adj[j] = w;
        if (h_lv[w] >= h_lv[v]) ++cge;
        if (h_lv[w] > h_lv[v]) ++cgt;
        if (U.edges[e].u == v) h_su[e] = j;
        else h_sv[e] = j;
      }
      ge[v] = cge, gt[v] = cgt;
    }
    for (int e = 0; e < m; ++e) eu[e] = U.edges[e].u, ev[e] = U.edges[e].v;

    g.n = n, g.Delta = Delta, g.seed = seed;
    g.off = dalloc<long long>(n + 1), h2d(g.off, off.data(), n + 1);
    g.su = dalloc<long long>(m), h2d(g.su, h_su.data(), m);
    g.sv = dalloc<long long>(m), h2d(g.sv, h_sv.data(), m);
    g.adj = dalloc<int>(2 * (size_t)m), h2d(g.adj, adj.data(), 2 * (size_t)m);
    g.eu = dalloc<int>(m), h2d(g.eu, eu.data(), m);
    g.ev = dalloc<int>(m), h2d(g.ev, ev.data(), m);
    g.fl = dalloc<unsigned char>(2 * (size_t)m);
    g.col = dalloc<int>(n), h2d(g.col, h_col.data(), n);
    g.mark = dalloc<int>(n);
    g.inR = dalloc<int>(n);
    g.stat = dalloc<long long>(8);
    // ctr[0], ctr[1] = queue sizes, ctr[2] = hash "used", ctr[3] = rounds, ctr[4] = error
    dctr = dalloc<int>(8);
    q = dalloc<int>(n), q2 = dalloc<int>(n), qn = dctr, qn2 = dctr + 1;
    ids = dalloc<int>(std::max(1, max_batch));
    hbuf = halloc_pinned<int>(std::max(1, max_batch));
    hctr = halloc_pinned<int>(8);
    g.agg = opt ? 1 : 0;
    if (!g1) {
      g.scratch = dalloc<int>(2 * (size_t)m + n + 1);
    } else {
      g.lv = dalloc<signed char>(n), h2d(g.lv, h_lv.data(), n);
      g.ge = dalloc<int>(n), h2d(g.ge, ge.data(), n);
      g.gt = dalloc<int>(n), h2d(g.gt, gt.data(), n);
      std::vector<u64> ts(n);
      for (int v = 0; v < n; ++v) ts[v] = (u64)v;
      g.ts = dalloc<u64>(n), h2d(g.ts, ts.data(), n);
      g.refp = dalloc<float>(n), h2d(g.refp, refp.data(), n);
      cap = 1 << 16;
      while (cap < (size_t)hash_mul * (size_t)m) cap <<= 1;
      g.h.key = dalloc<u64>(cap), dset(g.h.key, 0xFF, cap);
      g.h.val = dalloc<int>(cap);
      g.h.used = dctr + 2;
      g.h.mask = cap - 1;
      g.h.agg = opt ? 1 : 0;
    }
    dsync();
  }
  ~GpuColour() {
    dfree(g.off), dfree(g.su), dfree(g.sv), dfree(g.adj), dfree(g.eu), dfree(g.ev), dfree(g.fl);
    dfree(g.col), dfree(g.mark), dfree(g.inR), dfree(g.stat), dfree(q), dfree(q2), dfree(dctr), dfree(ids);
    hfree_pinned(hbuf), hfree_pinned(hctr);
    if (!g1) dfree(g.scratch);
    else dfree(g.lv), dfree(g.ge), dfree(g.gt), dfree(g.ts), dfree(g.refp), dfree(g.h.key), dfree(g.h.val);
  }

  // fix all clashes left by the insertions; returns rounds used
  long long fix() {
    long long rounds = 0;
    for (;;) {
      int k = 0;
      d2h(&k, qn, 1);
      if (k == 0) break;
      if (++rounds > 100000) fail("GPU fix loop does not stop");
      if (g1) {
        launch(k, KG1Fix{g, q, r, q2, qn2});
        launch(k, KG1Check{g, q, r, q2, qn2});
      } else {
        launch(k, KNaiveFix{g, q, r});
        launch(k, KNaiveCheck{g, q, r, q2, qn2});
      }
      dset(qn, 0, 1);
      std::swap(q, q2), std::swap(qn, qn2);
      ++r;
    }
    return rounds;
  }
  void maybe_rebuild() {
    if (!g1) return;
    int used = 0;
    d2h(&used, g.h.used, 1);
    if ((size_t)used * 2 < cap) return;
    dset(g.h.key, 0xFF, cap), dset(g.h.val, 0, cap), dset(g.h.used, 0, 1);
    launch(m, KRebuild{g});
    ++res.rebuilds;
  }
  void del(const std::vector<int>& e) {
    if (e.empty()) return;
    h2d(ids, e.data(), e.size());
    launch((int)e.size(), KDel{g, ids, g1});
    dsync();
  }
  void ins(const std::vector<int>& e) {
    if (e.empty()) return;
    h2d(ids, e.data(), e.size());
    launch((int)e.size(), KIns{g, ids, g1, q, qn, r, (++batch_no) << 32});
    long long rr = fix();
    maybe_rebuild();
    dsync();
    res.rounds += rr;
    res.max_rounds = std::max(res.max_rounds, rr);
    ++res.batches;
  }
  // opt mode: one whole batch (deletions d, then insertions in) with one host wait
  void batch_opt(const std::vector<int>& d, const std::vector<int>& in) {
    int nd = (int)d.size(), ni = (int)in.size(), nt = nd + ni;
    if (nt == 0) return;
    if (nd) std::memcpy(hbuf, d.data(), nd * sizeof(int));
    if (ni) std::memcpy(hbuf + nd, in.data(), ni * sizeof(int));
    h2d_async(ids, hbuf, nt);
    u64 salt = (++batch_no) << 32;
    long long rr = 0;
    if (nt <= onemax) {
      launch_one(KOneBatch{g, ids, nd, ni, g1, q, q2, dctr, r, salt});
      d2h_async(hctr, dctr, 5);
      ssync();
      if (hctr[4]) fail("GPU fix loop does not stop");
      rr = hctr[3];
      r += (int)rr;
    } else {
      launch(nt, KUpd{g, ids, nd, g1, q, qn, r, salt});
      for (;;) {
        d2h_async(hctr, dctr, 3);
        ssync();
        int k = hctr[qn == dctr ? 0 : 1];
        if (k == 0) break;
        if (++rr > 100000) fail("GPU fix loop does not stop");
        launch_warp(k, KFixW{g, q, r, q2, qn2, g1});
        launch_warp(k, KCheckW{g, q, r, q2, qn2, g1});
        dset_async(qn, 0, 1);
        std::swap(q, q2), std::swap(qn, qn2);
        ++r;
      }
      if (qn != dctr) std::swap(q, q2), std::swap(qn, qn2);  // both empty; keep q <-> ctr[0]
    }
    if (g1 && (size_t)hctr[2] * 2 >= cap) {  // rebuild, queued behind the batch, no wait
      dset_async(g.h.key, 0xFF, cap), dset_async(g.h.val, 0, cap), dset_async(g.h.used, 0, 1);
      launch(m, KRebuild{g});
      ++res.rebuilds;
    }
    if (nd == 0 && ni == 0) return;
    res.rounds += rr;
    res.max_rounds = std::max(res.max_rounds, rr);
    ++res.batches;
  }
  void read_stats() {
    long long s[8];
    d2h(s, g.stat, 8);
    res.recolours = s[0], res.max_scan = s[1], res.sum_scan = s[2], res.fallbacks = s[3], res.stuck = s[4];
    d2h(h_col.data(), g.col, n);
    res.colours = count_colours(h_col);
  }
  // proper colouring of exactly the present edges; for G1 also the LEU counts
  std::string verify(const Graph& U, const std::vector<int>& pres_ids) {
    std::vector<unsigned char> fl(2 * (size_t)m);
    d2h(fl.data(), g.fl, fl.size());
    std::vector<char> want(m, 0);
    for (int e : pres_ids) want[e] = 1;
    std::vector<Edge> cur;
    for (int e = 0; e < m; ++e) {
      if (fl[h_su[e]] != want[e] || fl[h_sv[e]] != want[e]) return "edge flags wrong";
      if (want[e]) cur.push_back(U.edges[e]);
    }
    std::string s = check_proper(n, cur, h_col, Delta + 1);
    if (!s.empty()) return s;
    if (g1) {
      std::vector<u64> key(cap);
      std::vector<int> val(cap);
      d2h(key.data(), g.h.key, cap), d2h(val.data(), g.h.val, cap);
      FlatMap exp(2 * cur.size() + 16);
      for (auto& x : cur) {
        if (h_lv[x.u] <= h_lv[x.v]) exp.add(pk(x.v, h_col[x.u]), 1);
        if (h_lv[x.v] <= h_lv[x.u]) exp.add(pk(x.u, h_col[x.v]), 1);
      }
      size_t nz = 0;
      for (size_t i = 0; i < cap; ++i)
        if (key[i] != EMPTY && val[i] != 0) {
          ++nz;
          if (exp.get(key[i]) != val[i]) return "LEU count wrong";
        }
      if (nz != exp.size()) return "LEU size wrong";
    }
    return "";
  }
};

static int edge_id(const Graph& U, int u, int v) {
  if (u > v) std::swap(u, v);
  Edge k{u, v};
  auto it = std::lower_bound(U.edges.begin(), U.edges.end(), k,
                             [](const Edge& a, const Edge& b) { return a.u != b.u ? a.u < b.u : a.v < b.v; });
  if (it == U.edges.end() || it->u != u || it->v != v) fail("edge not in U");
  return (int)(it - U.edges.begin());
}

static Result run_gpu(const Graph& U, int Delta, bool g1, uint64_t seed, int B, long long updates, int check,
                      bool opt = false, int onemax = 2048) {
  UpdateStream S(U, 0.1, seed);
  GpuColour A(U, Delta, g1, seed, B, opt, onemax);
  const std::vector<int> none;
  // load: the starting 90% of edges, B at a time
  auto t0 = Clock::now();
  std::vector<int> buf;
  for (size_t i = 0; i < S.pres.size(); i += B) {
    buf.assign(S.pres.begin() + i, S.pres.begin() + std::min(S.pres.size(), i + (size_t)B));
    if (opt) A.batch_opt(none, buf);
    else A.ins(buf);
  }
  if (opt) ssync();
  A.res.load_s = secs(t0, Clock::now());
  A.read_stats();
  A.res.load_max_rounds = A.res.max_rounds, A.res.load_recolours = A.res.recolours;
  A.res.rounds = A.res.max_rounds = A.res.batches = 0;
  dset(A.g.stat, 0, 8);
  long long done = 0;
  std::vector<int> d, in;
  while (done < updates) {
    auto Bt = S.next(std::min<long long>(B, updates - done), 0.5);
    if (Bt.empty()) break;
    d.clear(), in.clear();
    for (auto& x : Bt) (x.ins ? in : d).push_back(edge_id(U, x.u, x.v));
    if (opt) {
      auto t1 = Clock::now();
      A.batch_opt(d, in);
      A.res.tot_s += secs(t1, Clock::now());
    } else {
      auto t1 = Clock::now();
      A.del(d);
      auto t2 = Clock::now();
      A.ins(in);
      auto t3 = Clock::now();
      A.res.del_s += secs(t1, t2), A.res.ins_s += secs(t2, t3);
    }
    A.res.n_del += d.size(), A.res.n_ins += in.size();
    done += Bt.size();
  }
  A.read_stats();
  if (check) {
    std::string s = A.verify(U, S.pres);
    A.res.check = s.empty() ? "ok" : "FAIL:" + s;
  }
  return A.res;
}

template <class Algo>
static Result run_cpu(Algo& A, const Graph& U, uint64_t seed, int B, long long updates, int check, bool zero) {
  UpdateStream S(U, 0.1, seed);
  if (zero) std::fill(A.col.begin(), A.col.end(), 0);
  Result R;
  std::vector<Edge> init = S.present_edges();
  auto t0 = Clock::now();
  for (auto& x : init) A.insert_edge(x.u, x.v);
  R.load_s = secs(t0, Clock::now());
  long long done = 0, rec0 = A.recolors;
  while (done < updates) {
    auto Bt = S.next(std::min<long long>(B, updates - done), 0.5);
    if (Bt.empty()) break;
    size_t k = 0;
    while (k < Bt.size() && !Bt[k].ins) ++k;
    auto t1 = Clock::now();
    for (size_t j = 0; j < k; ++j) A.delete_edge(Bt[j].u, Bt[j].v);
    auto t2 = Clock::now();
    for (size_t j = k; j < Bt.size(); ++j) A.insert_edge(Bt[j].u, Bt[j].v);
    auto t3 = Clock::now();
    R.del_s += secs(t1, t2), R.ins_s += secs(t2, t3);
    R.n_del += k, R.n_ins += Bt.size() - k;
    done += Bt.size();
  }
  R.recolours = A.recolors - rec0;
  R.colours = count_colours(A.col);
  if (check) {
    std::string s = check_proper(A.n, S.present_edges(), A.col, A.Delta + 1);
    R.check = s.empty() ? "ok" : "FAIL:" + s;
  }
  return R;
}

static void print(const std::string& gname, const char* algo, const std::string& dev, int B, uint64_t seed, int n,
                  int m, int Delta, const Result& R, int opt = 0, int onemax = 0) {
  long long nu = R.n_del + R.n_ins;
  double tot = R.del_s + R.ins_s + R.tot_s;
  std::printf("%s,%s,%s,%d,%llu,%d,%d,%d,%.4f,%.4f,%.4f,%.4f,%lld,%lld,%.3f,%lld,%lld,%lld,%lld,%lld,%lld,%d,%lld,%lld,%s,%d,%d,%.2f\n",
              gname.c_str(), algo, dev.c_str(), B, (unsigned long long)seed, n, m, Delta, R.load_s,
              1e6 * tot / std::max(1LL, nu), opt ? -1.0 : 1e6 * R.ins_s / std::max(1LL, R.n_ins),
              opt ? -1.0 : 1e6 * R.del_s / std::max(1LL, R.n_del), R.n_ins, R.n_del,
              R.batches ? (double)R.rounds / R.batches : 0.0, R.max_rounds, R.recolours, R.max_scan, R.fallbacks,
              R.stuck, R.rebuilds, R.colours, R.load_max_rounds, R.load_recolours, R.check.c_str(),
              opt, onemax, R.batches ? 1e6 * tot / R.batches : 0.0);
  std::fflush(stdout);
}

int main(int argc, char** argv) {
  std::string graph, batches = "100,1000,10000,100000", algos = "naive,g1";
  uint64_t seed = 1;
  long long updates = 200000;
  int cpu = 1, check = 1, onemax = 2048;
  std::string opts = "0,1";
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto nx = [&]() { return std::string(i + 1 < argc ? argv[++i] : ""); };
    if (a == "--graph") graph = nx();
    else if (a == "--seed") seed = std::stoull(nx());
    else if (a == "--batches") batches = nx();
    else if (a == "--updates") updates = std::stoll(nx());
    else if (a == "--algos") algos = nx();
    else if (a == "--cpu") cpu = std::stoi(nx());
    else if (a == "--check") check = std::stoi(nx());
    else if (a == "--opts") opts = nx();  // which code paths: 0 = old, 1 = optimized
    else if (a == "--onemax") onemax = std::stoi(nx());
    else if (a == "--hashmul") hash_mul = std::stoi(nx());
    else if (a == "--header") {
      std::printf(
          "graph,algo,device,batch,seed,n,m,Delta,load_s,upd_us,ins_us,del_us,n_ins,n_del,rounds_per_batch,"
          "max_rounds,recolours,max_scan,fallbacks,stuck,rebuilds,colours,load_max_rounds,load_recolours,check,opt,onemax,"
          "batch_us\n");
    } else fail("unknown flag " + a);
  }
  if (graph.empty()) return 0;
  Graph U;
  std::string gname = graph;
  if (graph.rfind("rmat:", 0) == 0) {
    int sc = std::stoi(graph.substr(5));
    long long mm = std::stoll(graph.substr(graph.find(':', 5) + 1));
    U = gen_rmat(sc, mm, seed);
  } else {
    U = load_tsv(graph);
    size_t sl = gname.find_last_of("/\\");
    if (sl != std::string::npos) gname = gname.substr(sl + 1);
    if (gname.size() > 8 && gname.substr(gname.size() - 8) == "_adj.tsv") gname.resize(gname.size() - 8);
  }
  int Delta = max_degree(U.n, U.edges);
  std::string dev = device_name();
  std::fprintf(stderr, "[%s] n=%d m=%zu Delta=%d device=%s\n", gname.c_str(), U.n, U.edges.size(), Delta, dev.c_str());
  std::vector<int> Bs;
  for (size_t p = 0; p < batches.size();) {
    size_t c = batches.find(',', p);
    Bs.push_back(std::stoi(batches.substr(p, c - p)));
    p = c == std::string::npos ? batches.size() : c + 1;
  }
  bool do_naive = algos.find("naive") != std::string::npos, do_g1 = algos.find("g1") != std::string::npos;
  int m = (int)U.edges.size();
  if (cpu) {  // sequential CPU versions, chunks of 10,000 as in bench.cpp
    if (do_naive) {
      NaiveDyn A(U.n, Delta, m);
      print(gname, "naive", "cpu", 1, seed, U.n, m, Delta, run_cpu(A, U, seed, 10000, updates, check, true));
    }
    if (do_g1) {
      G1 A(U.n, Delta, seed, m);
      print(gname, "g1", "cpu", 1, seed, U.n, m, Delta, run_cpu(A, U, seed, 10000, updates, check, false));
    }
  }
  for (int B : Bs)
    for (int o : {0, 1}) {
      if (opts.find(char('0' + o)) == std::string::npos) continue;
      if (do_naive)
        print(gname, "naive", "gpu", B, seed, U.n, m, Delta, run_gpu(U, Delta, false, seed, B, updates, check, o, onemax), o, onemax);
      if (do_g1)
        print(gname, "g1", "gpu", B, seed, U.n, m, Delta, run_gpu(U, Delta, true, seed, B, updates, check, o, onemax), o, onemax);
    }
  return 0;
}
