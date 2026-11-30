// g1.hpp - fully dynamic (Delta+1)-colouring of Ghaffari & Koo,
// arXiv 2512.09218 v3, sequential Algorithms 1-4.
//
//  * every vertex v draws a level l(v) once: P[l = k] = 2^-k for k = 1..L,
//    remaining mass 2^-L on L+1, where L = ceil(log2 Delta). Never changes.
//  * LEU(v) = multiset of colours of neighbours w with l(w) <= l(v).
//    A_v = colours in [0, Delta] with LEU count 0 (never empty: |LEU| <= deg).
//  * NB>=(v) = neighbours with l(w) >= l(v);  NB>(v) = those with l(w) > l(v).
//  * InsertEdge(u,v): update structures; let v be the endpoint with the larger
//    (level, timestamp); if c(u) = c(v) Recolor(v); Refresh(u); Refresh(v).
//  * DeleteEdge: update structures only.
//  * Refresh(v): with probability 1e-4 / theta(v), Recolor(v);
//    theta(v) = ceil(Delta * 2^-l(v) / 100).
//  * Recolor(v): t(v) = now; take c(v) out of LEU(w) for w in NB>=(v);
//    c(v) = uniform sample of A_v; put it into LEU(w) for w in NB>=(v);
//    for w in NB>(v): if c(w) = c(v) Recolor(w); Refresh(w).
//
// Data structures (ours): NB>=(v) as a vector + a global position map so an
// edge is removed in O(1); LEU as one global hash map (v,colour) -> count.
// Sampling: rejection on [0, Delta] (expected O(1) trials whenever
// |LEU(v)| <= Delta/2), exact O(Delta) scan after 64 failed trials. The
// paper uses a dedicated O(1) structure instead (its Section 4).
#pragma once
#include "common.hpp"

namespace dc {

struct G1 {
  int32_t n = 0, Delta = 0, L = 0;
  std::vector<int8_t> lv;
  std::vector<int32_t> col, dle;  // dle[v] = |LEU(v)| (with multiplicity)
  std::vector<int64_t> ts;
  int64_t now = 0;
  std::vector<std::vector<int32_t>> up;  // NB>=(v)
  FlatMap pos;                           // (v,w) -> index of w in up[v]
  FlatMap leu;                           // (v,colour) -> count
  Rng rng;
  double refresh_scale = 1.0;  // 0 disables Refresh (for ablation only)
  // statistics
  int64_t recolors = 0, evictions = 0, refreshes = 0, fallbacks = 0, trials = 0;

  G1(int32_t n_, int32_t Delta_, uint64_t seed, size_t m_hint = 0)
      : n(n_), Delta(std::max(1, Delta_)), rng(seed) {
    L = std::max(1, (int)std::ceil(std::log2((double)Delta)));
    lv.resize(n);
    col.resize(n);
    dle.assign(n, 0);
    ts.resize(n);
    up.resize(n);
    pos.init(m_hint + 16);
    leu.init(m_hint + 16);
    for (int32_t v = 0; v < n; ++v) {
      int k = 1;
      while (k <= L && (rng.next() & 1)) ++k;
      lv[v] = (int8_t)k;
      col[v] = (int32_t)rng.below(Delta + 1);  // empty graph: anything is proper
      ts[v] = v;                               // distinct timestamps
    }
    now = n;
  }

  int32_t num_colours() const { return Delta + 1; }

  // (level, timestamp) lexicographic comparison
  bool higher(int32_t a, int32_t b) const {
    return lv[a] != lv[b] ? lv[a] > lv[b] : ts[a] > ts[b];
  }

  void up_add(int32_t v, int32_t w) {
    pos.set(pk(v, w), (int32_t)up[v].size());
    up[v].push_back(w);
  }
  void up_del(int32_t v, int32_t w) {
    uint64_t key = pk(v, w);
    int32_t i = pos.get(key);
    int32_t last = up[v].back();
    up[v][i] = last;
    pos.set(pk(v, last), i);
    up[v].pop_back();
    pos.erase(key);
  }

  void link(int32_t u, int32_t v) {
    if (lv[u] <= lv[v]) up_add(u, v), leu.add(pk(v, col[u]), 1), ++dle[v];
    if (lv[v] <= lv[u]) up_add(v, u), leu.add(pk(u, col[v]), 1), ++dle[u];
  }
  void unlink(int32_t u, int32_t v) {
    if (lv[u] <= lv[v]) up_del(u, v), leu.add(pk(v, col[u]), -1), --dle[v];
    if (lv[v] <= lv[u]) up_del(v, u), leu.add(pk(u, col[v]), -1), --dle[u];
  }

  void insert_edge(int32_t u, int32_t v) {
    PROF_BEGIN(0)
    link(u, v);
    if (higher(u, v)) std::swap(u, v);  // v = larger (level, timestamp)
    PROF_END(0)
    if (col[u] == col[v]) {
      CLASH_BEGIN
      PROF_BEGIN(1)
      recolor(v);
      PROF_END(1)
      CLASH_END
    }
    PROF_BEGIN(2)
    refresh(u);
    refresh(v);
    PROF_END(2)
  }
  void delete_edge(int32_t u, int32_t v) {
    PROF_BEGIN(3)
    unlink(u, v);
    PROF_END(3)
  }

  double theta(int32_t v) const {
    return std::max(1.0, std::ceil(Delta * std::ldexp(1.0, -lv[v]) / 100.0));
  }
  void refresh(int32_t v) {
    if (refresh_scale > 0 && rng.unif() < refresh_scale * 1e-4 / theta(v)) {
      ++refreshes;
      recolor(v);
    }
  }

  int32_t sample(int32_t v) {
    for (int t = 0; t < 64; ++t) {
      ++trials;
      int32_t c = (int32_t)rng.below(Delta + 1);
      if (!leu.contains(pk(v, c))) return c;
    }
    ++fallbacks;  // exact: uniform over the free colours
    int32_t f = 0;
    for (int32_t c = 0; c <= Delta; ++c) f += !leu.contains(pk(v, c));
    int32_t r = (int32_t)rng.below(f);
    for (int32_t c = 0; c <= Delta; ++c)
      if (!leu.contains(pk(v, c)) && r-- == 0) return c;
    fail("G1: no free colour (cannot happen)");
  }

  void recolor(int32_t v) {
    ++recolors;
    ts[v] = now++;
    const auto& U = up[v];
    PROF_BEGIN(11)
    for (int32_t w : U) leu.add(pk(w, col[v]), -1);
    PROF_END(11)
    PROF_BEGIN(12)
    int32_t c = sample(v);
    PROF_END(12)
    col[v] = c;
    PROF_BEGIN(14)
    for (int32_t w : U) leu.add(pk(w, c), 1);
    PROF_END(14)
    // recursion only touches strictly higher levels, so U and c(v) stay put
    for (size_t i = 0; i < U.size(); ++i) {
      int32_t w = U[i];
      if (lv[w] > lv[v]) {
        if (col[w] == c) ++evictions, recolor(w);
        refresh(w);
      }
    }
  }

  // ------------------------------------------------------------ checker
  // Recomputes NB>= and LEU from the true edge list and compares.
  std::string check(const std::vector<Edge>& e) const {
    std::string s = check_proper(n, e, col, Delta + 1);
    if (!s.empty()) return "G1: " + s;
    size_t up_total = 0;
    FlatMap want(e.size() + 16);
    std::vector<int32_t> d(n, 0);
    for (auto& x : e) {
      for (int k = 0; k < 2; ++k) {
        int32_t a = k ? x.v : x.u, b = k ? x.u : x.v;
        if (lv[a] <= lv[b]) {  // b in NB>=(a), a in LEU(b)
          ++up_total;
          uint64_t key = pk(a, b);
          if (!pos.contains(key)) return "G1: missing NB>= entry";
          int32_t i = pos.get(key);
          if (i < 0 || i >= (int32_t)up[a].size() || up[a][i] != b) return "G1: bad position";
          want.add(pk(b, col[a]), 1);
          ++d[b];
        }
      }
    }
    size_t have = 0;
    for (int32_t v = 0; v < n; ++v) have += up[v].size();
    if (have != up_total || pos.size() != up_total) return "G1: NB>= has extra entries";
    if (want.size() != leu.size()) return "G1: LEU size mismatch";
    std::string err;
    want.for_each([&](uint64_t k, int32_t c) {
      if (err.empty() && leu.get(k) != c) err = "G1: LEU count mismatch";
    });
    if (!err.empty()) return err;
    for (int32_t v = 0; v < n; ++v)
      if (d[v] != dle[v]) return "G1: |LEU| mismatch";
    return "";
  }
};

}  // namespace dc
