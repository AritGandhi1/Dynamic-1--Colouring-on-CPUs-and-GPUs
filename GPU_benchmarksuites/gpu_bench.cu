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
};
DEV inline void hadd(const Hash& h, int v, int c, int d) {
  u64 k = ((u64)(unsigned)v << 32) | (unsigned)c;
  u64 s = hmix(k) & h.mask;
  for (u64 probe = 0; probe <= h.mask; ++probe, s = (s + 1) & h.mask) {
    u64 cur = ld(&h.key[s]);
    if (cur == EMPTY) {
      cur = a_cas(&h.key[s], EMPTY, k);
      if (cur == EMPTY) {
        a_add(h.used, 1);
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
};
DEV inline void push(const DG& g, int* q, int* qn, int w, int stamp) {
  if (a_exch(&g.mark[w], stamp) != stamp) q[a_add(qn, 1)] = w;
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

// ---------------------------------------------------------------- host side
using Clock = std::chrono::steady_clock;
static double secs(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double>(b - a).count(); }

struct Result {
  double load_s = 0, del_s = 0, ins_s = 0;
  long long n_del = 0, n_ins = 0, batches = 0, rounds = 0, max_rounds = 0, recolours = 0, max_scan = 0,
            sum_scan = 0, fallbacks = 0, stuck = 0, rebuilds = 0, load_max_rounds = 0, load_recolours = 0;
  int colours = 0;
  std::string check = "skipped";
};

struct GpuColour {
  bool g1;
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

  GpuColour(const Graph& U, int Delta_, bool g1_, uint64_t seed, int max_batch) : g1(g1_), n(U.n), Delta(Delta_) {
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
    q = dalloc<int>(n), q2 = dalloc<int>(n), qn = dalloc<int>(1), qn2 = dalloc<int>(1);
    ids = dalloc<int>(std::max(1, max_batch));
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
      while (cap < 8 * (size_t)m) cap <<= 1;
      g.h.key = dalloc<u64>(cap), dset(g.h.key, 0xFF, cap);
      g.h.val = dalloc<int>(cap);
      g.h.used = dalloc<int>(1);
      g.h.mask = cap - 1;
    }
    dsync();
  }
  ~GpuColour() {
    dfree(g.off), dfree(g.su), dfree(g.sv), dfree(g.adj), dfree(g.eu), dfree(g.ev), dfree(g.fl);
    dfree(g.col), dfree(g.mark), dfree(g.inR), dfree(g.stat), dfree(q), dfree(q2), dfree(qn), dfree(qn2), dfree(ids);
    if (!g1) dfree(g.scratch);
    else dfree(g.lv), dfree(g.ge), dfree(g.gt), dfree(g.ts), dfree(g.refp), dfree(g.h.key), dfree(g.h.val), dfree(g.h.used);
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

static Result run_gpu(const Graph& U, int Delta, bool g1, uint64_t seed, int B, long long updates, int check) {
  UpdateStream S(U, 0.1, seed);
  GpuColour A(U, Delta, g1, seed, B);
  // load: the starting 90% of edges, B at a time
  auto t0 = Clock::now();
  std::vector<int> buf;
  for (size_t i = 0; i < S.pres.size(); i += B) {
    buf.assign(S.pres.begin() + i, S.pres.begin() + std::min(S.pres.size(), i + (size_t)B));
    A.ins(buf);
  }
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
    auto t1 = Clock::now();
    A.del(d);
    auto t2 = Clock::now();
    A.ins(in);
    auto t3 = Clock::now();
    A.res.del_s += secs(t1, t2), A.res.ins_s += secs(t2, t3);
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
                  int m, int Delta, const Result& R) {
  long long nu = R.n_del + R.n_ins;
  std::printf("%s,%s,%s,%d,%llu,%d,%d,%d,%.4f,%.4f,%.4f,%.4f,%lld,%lld,%.3f,%lld,%lld,%lld,%lld,%lld,%lld,%d,%lld,%lld,%s\n",
              gname.c_str(), algo, dev.c_str(), B, (unsigned long long)seed, n, m, Delta, R.load_s,
              1e6 * (R.del_s + R.ins_s) / std::max(1LL, nu), 1e6 * R.ins_s / std::max(1LL, R.n_ins),
              1e6 * R.del_s / std::max(1LL, R.n_del), R.n_ins, R.n_del,
              R.batches ? (double)R.rounds / R.batches : 0.0, R.max_rounds, R.recolours, R.max_scan, R.fallbacks,
              R.stuck, R.rebuilds, R.colours, R.load_max_rounds, R.load_recolours, R.check.c_str());
  std::fflush(stdout);
}

int main(int argc, char** argv) {
  std::string graph, batches = "100,1000,10000,100000", algos = "naive,g1";
  uint64_t seed = 1;
  long long updates = 200000;
  int cpu = 1, check = 1;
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
    else if (a == "--header") {
      std::printf(
          "graph,algo,device,batch,seed,n,m,Delta,load_s,upd_us,ins_us,del_us,n_ins,n_del,rounds_per_batch,"
          "max_rounds,recolours,max_scan,fallbacks,stuck,rebuilds,colours,load_max_rounds,load_recolours,check\n");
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
  for (int B : Bs) {
    if (do_naive) print(gname, "naive", "gpu", B, seed, U.n, m, Delta, run_gpu(U, Delta, false, seed, B, updates, check));
    if (do_g1) print(gname, "g1", "gpu", B, seed, U.n, m, Delta, run_gpu(U, Delta, true, seed, B, updates, check));
  }
  return 0;
}
