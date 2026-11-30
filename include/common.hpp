// common.hpp - shared pieces: RNG, a flat hash map, graphs, update streams.
// Everything is single-threaded, plain C++17.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <random>
#include <string>
#include <vector>

namespace dc {

[[noreturn]] inline void fail(const std::string& s) {
  std::fprintf(stderr, "error: %s\n", s.c_str());
  std::exit(1);
}

// ---------------------------------------------------------------- clash timer
// Built with -DDC_CLASH_TIMER, the insert code of naive / G1 / BCHN times only
// the step that fixes a clash (inserted edge with both ends the same colour),
// with the CPU cycle counter. Otherwise CLASH_BEGIN / CLASH_END are empty.
#if defined(DC_CLASH_TIMER) || defined(DC_PROFILE)
}  // namespace dc
#include <x86intrin.h>
#include <chrono>
namespace dc {
inline double ticks_per_ns() {  // measured once against the steady clock
  static double r = [] {
    auto t0 = std::chrono::steady_clock::now();
    uint64_t c0 = __rdtsc();
    while (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(200)) {
    }
    uint64_t c1 = __rdtsc();
    double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
    return (double)(c1 - c0) / ns;
  }();
  return r;
}
#endif
#ifdef DC_CLASH_TIMER
struct ClashStats {
  std::vector<uint64_t> ticks;  // one entry per clash fixed
};
inline ClashStats& clash_stats() {
  static ClashStats s;
  return s;
}
// one line on stderr: CLASH,<id>,clashes,avg_ns,median_ns,p99_ns,max_ns,total_ms
inline void clash_print(const std::string& id) {
  std::vector<uint64_t> t = clash_stats().ticks;
  double k = ticks_per_ns();
  std::sort(t.begin(), t.end());
  double sum = 0;
  for (uint64_t x : t) sum += (double)x;
  auto at = [&](double q) { return t.empty() ? 0.0 : t[(size_t)(q * (t.size() - 1))] / k; };
  std::fprintf(stderr, "CLASH,%s,%zu,%.1f,%.1f,%.1f,%.1f,%.3f\n", id.c_str(), t.size(),
               t.empty() ? 0.0 : sum / t.size() / k, at(0.5), at(0.99), at(1.0), sum / k / 1e6);
}
#define CLASH_BEGIN uint64_t clash_t0_ = __rdtsc();
#define CLASH_END dc::clash_stats().ticks.push_back(__rdtsc() - clash_t0_);
#else
#define CLASH_BEGIN
#define CLASH_END
#endif

// Built with -DDC_PROFILE, G1 and BCHN time each part of an update (PROF_*) and
// count hash-table lookups (HASH_OP). Parts never overlap. Otherwise empty.
#ifdef DC_PROFILE
struct Prof {
  uint64_t t[16] = {};
  int64_t c[16] = {};
  int64_t hash_ops = 0;
};
inline Prof& prof() {
  static Prof p;
  return p;
}
#define PROF_BEGIN(k) uint64_t prof_t##k = __rdtsc();
#define PROF_END(k) dc::prof().t[k] += __rdtsc() - prof_t##k, ++dc::prof().c[k];
#define HASH_OP ++dc::prof().hash_ops;
#else
#define PROF_BEGIN(k)
#define PROF_END(k)
#define HASH_OP
#endif

// ---------------------------------------------------------------- RNG
struct Rng {
  uint64_t s;
  explicit Rng(uint64_t seed = 1) : s(seed * 0x9e3779b97f4a7c15ULL + 12345) {}
  uint64_t next() {  // splitmix64
    uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }
  // uniform in [0, n); multiply-shift, bias < n / 2^32 (negligible here)
  uint32_t below(uint32_t n) { return (uint32_t)(((next() >> 32) * (uint64_t)n) >> 32); }
  double unif() { return (double)(next() >> 11) * 0x1.0p-53; }
};

inline uint64_t mix64(uint64_t x) {
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL;
  x ^= x >> 33;
  return x;
}
inline uint64_t pk(int32_t a, int32_t b) { return ((uint64_t)(uint32_t)a << 32) | (uint32_t)b; }

// ---------------------------------------------------------------- FlatMap
// Open addressing, linear probing, backward-shift deletion.
// -DDC_FLAT_LOAD=35 starts the table bigger (35% full instead of 60%); test only.
#ifndef DC_FLAT_LOAD
#define DC_FLAT_LOAD 60
#endif
// uint64 key -> int32 value. Missing keys read as 0.
struct FlatMap {
  static constexpr uint64_t EMPTY = ~0ULL;
  std::vector<uint64_t> k;
  std::vector<int32_t> v;
  uint64_t mask = 0;
  size_t sz = 0;
  explicit FlatMap(size_t cap = 16) { init(cap); }
  void init(size_t cap) {
    size_t c = 16;
    while (c * DC_FLAT_LOAD < cap * 100) c <<= 1;  // start load <= 0.6 (DC_FLAT_LOAD %)
    k.assign(c, EMPTY);
    v.assign(c, 0);
    mask = c - 1;
    sz = 0;
  }
  size_t size() const { return sz; }
  size_t slot(uint64_t key) const {
    HASH_OP
    size_t i = mix64(key) & mask;
    while (k[i] != EMPTY && k[i] != key) i = (i + 1) & mask;
    return i;
  }
  int32_t get(uint64_t key) const {
    size_t i = slot(key);
    return k[i] == key ? v[i] : 0;
  }
  bool contains(uint64_t key) const { return k[slot(key)] == key; }
  void grow() {
    std::vector<uint64_t> ok;
    std::vector<int32_t> ov;
    ok.swap(k);
    ov.swap(v);
    size_t c = (mask + 1) * 2;
    k.assign(c, EMPTY);
    v.assign(c, 0);
    mask = c - 1;
    for (size_t i = 0; i < ok.size(); ++i)
      if (ok[i] != EMPTY) {
        size_t j = slot(ok[i]);
        k[j] = ok[i];
        v[j] = ov[i];
      }
  }
  int32_t& ref(uint64_t key) {
    if ((sz + 1) * 10 > (mask + 1) * 6) grow();
    size_t i = slot(key);
    if (k[i] == EMPTY) {
      k[i] = key;
      v[i] = 0;
      ++sz;
    }
    return v[i];
  }
  void set(uint64_t key, int32_t val) { ref(key) = val; }
  void erase(uint64_t key) {
    size_t i = slot(key);
    if (k[i] != key) return;
    size_t j = i;
    for (;;) {
      j = (j + 1) & mask;
      if (k[j] == EMPTY) break;
      size_t h = mix64(k[j]) & mask;
      // keep k[j] where it is if its home lies cyclically in (i, j]
      bool keep = (i <= j) ? (h > i && h <= j) : (h > i || h <= j);
      if (keep) continue;
      k[i] = k[j];
      v[i] = v[j];
      i = j;
    }
    k[i] = EMPTY;
    --sz;
  }
  // counter update; the entry disappears when it reaches 0
  void add(uint64_t key, int32_t d) {
    int32_t& r = ref(key);
    r += d;
    if (r == 0) erase(key);
  }
  template <class F>
  void for_each(F f) const {
    for (size_t i = 0; i < k.size(); ++i)
      if (k[i] != EMPTY) f(k[i], v[i]);
  }
};

// ---------------------------------------------------------------- graphs
struct Edge {
  int32_t u, v;
};
struct Graph {
  int32_t n = 0;
  std::vector<Edge> edges;  // simple, undirected, u < v
};

inline void normalize(Graph& g) {
  auto& e = g.edges;
  for (auto& x : e)
    if (x.u > x.v) std::swap(x.u, x.v);
  e.erase(std::remove_if(e.begin(), e.end(), [](const Edge& x) { return x.u == x.v; }), e.end());
  std::sort(e.begin(), e.end(),
            [](const Edge& a, const Edge& b) { return a.u != b.u ? a.u < b.u : a.v < b.v; });
  e.erase(std::unique(e.begin(), e.end(),
                      [](const Edge& a, const Edge& b) { return a.u == b.u && a.v == b.v; }),
          e.end());
}

// "u v [w]" lines (GraphChallenge / SNAP tsv); vertices relabelled 0..n-1.
inline Graph load_tsv(const std::string& path) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) fail("cannot open " + path);
  std::vector<char> buf(1 << 24);
  std::vector<int64_t> raw;
  int64_t cur = 0, a = 0;
  int field = 0;
  bool in_num = false, comment = false, line_start = true;
  size_t got;
  while ((got = std::fread(buf.data(), 1, buf.size(), f)) > 0) {
    for (size_t i = 0; i < got; ++i) {
      char ch = buf[i];
      if (line_start && (ch == '#' || ch == '%')) comment = true;
      line_start = false;
      if (ch == '\n') {
        if (in_num && !comment && field == 1) raw.push_back(a), raw.push_back(cur);
        in_num = comment = false;
        field = 0;
        line_start = true;
        cur = 0;
        continue;
      }
      if (comment) continue;
      if (ch >= '0' && ch <= '9') {
        cur = cur * 10 + (ch - '0');
        in_num = true;
      } else if (in_num) {
        if (field == 0) a = cur;
        else if (field == 1) raw.push_back(a), raw.push_back(cur);
        ++field;
        in_num = false;
        cur = 0;
      }
    }
  }
  std::fclose(f);
  int64_t mx = 0;
  for (int64_t x : raw) mx = std::max(mx, x);
  std::vector<int32_t> id(mx + 1, -1);
  int32_t nxt = 0;
  for (int64_t x : raw)
    if (id[x] < 0) id[x] = nxt++;
  Graph g;
  g.n = nxt;
  g.edges.resize(raw.size() / 2);
  for (size_t i = 0; i < g.edges.size(); ++i) g.edges[i] = {id[raw[2 * i]], id[raw[2 * i + 1]]};
  normalize(g);
  return g;
}

inline Graph gen_er(int32_t n, int64_t m, uint64_t seed) {
  Rng r(seed);
  Graph g;
  g.n = n;
  while ((int64_t)g.edges.size() < m + m / 8 + 8)
    g.edges.push_back({(int32_t)r.below(n), (int32_t)r.below(n)});
  normalize(g);
  if ((int64_t)g.edges.size() > m) {
    std::mt19937_64 mt(seed);
    std::shuffle(g.edges.begin(), g.edges.end(), mt);
    g.edges.resize(m);
    normalize(g);
  }
  return g;
}

// R-MAT (0.57, 0.19, 0.19, 0.05): skewed, social-network-like degrees.
inline Graph gen_rmat(int scale, int64_t m, uint64_t seed) {
  Rng r(seed);
  Graph g;
  g.n = 1 << scale;
  for (int64_t i = 0; i < m; ++i) {
    int32_t u = 0, v = 0;
    for (int b = 0; b < scale; ++b) {
      double x = r.unif();
      int bu = 0, bv = 0;
      if (x < 0.57) {
      } else if (x < 0.76) bv = 1;
      else if (x < 0.95) bu = 1;
      else bu = bv = 1;
      u = (u << 1) | bu;
      v = (v << 1) | bv;
    }
    g.edges.push_back({u, v});
  }
  std::vector<int32_t> perm(g.n);
  std::iota(perm.begin(), perm.end(), 0);
  std::mt19937_64 mt(seed);
  std::shuffle(perm.begin(), perm.end(), mt);
  for (auto& e : g.edges) e = {perm[e.u], perm[e.v]};
  normalize(g);
  return g;
}

inline Graph gen_star(int32_t n) {
  Graph g;
  g.n = n;
  for (int32_t i = 1; i < n; ++i) g.edges.push_back({0, i});
  return g;
}
inline Graph gen_clique(int32_t k) {
  Graph g;
  g.n = k;
  for (int32_t i = 0; i < k; ++i)
    for (int32_t j = i + 1; j < k; ++j) g.edges.push_back({i, j});
  return g;
}
inline Graph gen_grid(int32_t s) {
  Graph g;
  g.n = s * s;
  for (int32_t i = 0; i < s; ++i)
    for (int32_t j = 0; j < s; ++j) {
      int32_t x = i * s + j;
      if (j + 1 < s) g.edges.push_back({x, x + 1});
      if (i + 1 < s) g.edges.push_back({x, x + s});
    }
  return g;
}

inline int32_t max_degree(int32_t n, const std::vector<Edge>& e) {
  std::vector<int32_t> d(n, 0);
  for (auto& x : e) ++d[x.u], ++d[x.v];
  return n ? *std::max_element(d.begin(), d.end()) : 0;
}

// ---------------------------------------------------------------- updates
// The "universe" U = all edges of the input graph. A random holdout fraction
// starts absent; every update inserts an absent edge or deletes a present
// one, so every intermediate graph is a subgraph of U and max_degree(U) is a
// valid Delta for the whole run.
struct Update {
  bool ins;
  int32_t u, v;
};

struct UpdateStream {
  const Graph* g;
  std::mt19937_64 r;
  std::vector<int32_t> pres, abs_;  // edge ids
  UpdateStream(const Graph& G, double holdout, uint64_t seed) : g(&G), r(seed) {
    std::vector<int32_t> ids(G.edges.size());
    std::iota(ids.begin(), ids.end(), 0);
    std::shuffle(ids.begin(), ids.end(), r);
    size_t h = (size_t)(holdout * ids.size());
    abs_.assign(ids.begin(), ids.begin() + h);
    pres.assign(ids.begin() + h, ids.end());
  }
  std::vector<Edge> present_edges() const {
    std::vector<Edge> e;
    e.reserve(pres.size());
    for (int32_t id : pres) e.push_back(g->edges[id]);
    return e;
  }
  // b updates, a fraction p of them insertions (deletions first, then insertions)
  std::vector<Update> next(int64_t b, double p) {
    int64_t ni = std::min<int64_t>((int64_t)std::llround(b * p), (int64_t)abs_.size());
    int64_t nd = std::min<int64_t>(b - ni, (int64_t)pres.size());
    std::vector<int32_t> ins, del;
    for (int64_t i = 0; i < ni; ++i) {
      size_t j = r() % (abs_.size() - i);
      std::swap(abs_[j], abs_[abs_.size() - 1 - i]);
      ins.push_back(abs_[abs_.size() - 1 - i]);
    }
    for (int64_t i = 0; i < nd; ++i) {
      size_t j = r() % (pres.size() - i);
      std::swap(pres[j], pres[pres.size() - 1 - i]);
      del.push_back(pres[pres.size() - 1 - i]);
    }
    abs_.resize(abs_.size() - ni);
    pres.resize(pres.size() - nd);
    std::vector<Update> out;
    for (int32_t id : del) abs_.push_back(id), out.push_back({false, g->edges[id].u, g->edges[id].v});
    for (int32_t id : ins) pres.push_back(id), out.push_back({true, g->edges[id].u, g->edges[id].v});
    return out;
  }
};

// ---------------------------------------------------------------- checks
// "" if col is a proper colouring of (n, e) with colours in [0, ncol).
inline std::string check_proper(int32_t n, const std::vector<Edge>& e,
                                const std::vector<int32_t>& col, int32_t ncol) {
  for (int32_t v = 0; v < n; ++v)
    if (col[v] < 0 || col[v] >= ncol)
      return "colour out of range at vertex " + std::to_string(v);
  for (auto& x : e)
    if (col[x.u] == col[x.v])
      return "monochromatic edge " + std::to_string(x.u) + "-" + std::to_string(x.v);
  return "";
}

inline int32_t count_colours(const std::vector<int32_t>& col) {
  if (col.empty()) return 0;
  int32_t mx = *std::max_element(col.begin(), col.end());
  std::vector<char> seen(mx + 1, 0);
  int32_t k = 0;
  for (int32_t c : col)
    if (!seen[c]) seen[c] = 1, ++k;
  return k;
}

// Full adjacency (both directions) of an edge list, for checkers.
inline std::vector<std::vector<int32_t>> adjacency(int32_t n, const std::vector<Edge>& e) {
  std::vector<std::vector<int32_t>> a(n);
  for (auto& x : e) a[x.u].push_back(x.v), a[x.v].push_back(x.u);
  return a;
}

}  // namespace dc
