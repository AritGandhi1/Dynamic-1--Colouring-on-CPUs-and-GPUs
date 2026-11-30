// g1_fast.hpp - G1Fast: the same algorithm as G1 (g1.hpp, Ghaffari & Koo
// arXiv 2512.09218 v3, Algorithms 1-4), with three implementation speed-ups.
// The colouring rule, the levels and the probabilities are unchanged.
//
//  1. FastMap (fastmap.hpp) instead of FlatMap for `pos` and `leu`:
//     erase marks a tombstone (no backward shift), and a counter update that
//     hits 0 erases the slot it already found (one probe, not two).
//  2. Cheaper delete: up_del finds the edge's slot once, erases it there,
//     and only touches the moved entry's position if an entry actually moved.
//  3. Cheaper Refresh: the probability 1e-4 / theta depends only on the level,
//     so it is pre-computed per level as a 32-bit threshold. One 64-bit random
//     number gives the two coins for Refresh(u) and Refresh(v) of an insert.
//     (Before: two random doubles, ldexp, ceil and a division per insert.)
#pragma once
#include "fastmap.hpp"

namespace dc {

struct G1Fast {
  int32_t n = 0, Delta = 0, L = 0;
  std::vector<int8_t> lv;
  std::vector<int32_t> col, dle;
  std::vector<int64_t> ts;
  int64_t now = 0;
  std::vector<std::vector<int32_t>> up;  // NB>=(v)
  FastMap pos;                           // (v,w) -> index of w in up[v]
  FastMap leu;                           // (v,colour) -> count
  Rng rng;
  double refresh_scale = 1.0;  // 0 disables Refresh; call set_refresh_scale() to change
  std::vector<uint32_t> thr;   // thr[level]: Refresh fires when a 32-bit draw is < thr
  int64_t recolors = 0, evictions = 0, refreshes = 0, fallbacks = 0, trials = 0;

  G1Fast(int32_t n_, int32_t Delta_, uint64_t seed, size_t m_hint = 0)
      : n(n_), Delta(std::max(1, Delta_)), rng(seed) {
    L = std::max(1, (int)std::ceil(std::log2((double)Delta)));
    lv.resize(n);
    col.resize(n);
    dle.assign(n, 0);
    ts.resize(n);
    up.resize(n);
    pos.init(m_hint + 16);
    leu.init(m_hint + 16);
    for (int32_t v = 0; v < n; ++v) {  // same draws as G1
      int k = 1;
      while (k <= L && (rng.next() & 1)) ++k;
      lv[v] = (int8_t)k;
      col[v] = (int32_t)rng.below(Delta + 1);
      ts[v] = v;
    }
    now = n;
    set_refresh_scale(1.0);
  }
  void set_refresh_scale(double s) {
    refresh_scale = s;
    thr.assign(L + 2, 0);
    for (int l = 1; l <= L + 1; ++l) {
      double th = std::max(1.0, std::ceil(Delta * std::ldexp(1.0, -l) / 100.0));
      double p = s * 1e-4 / th;
      thr[l] = p >= 1.0 ? 0xFFFFFFFFu : (uint32_t)(p * 4294967296.0);
    }
  }

  int32_t num_colours() const { return Delta + 1; }
  bool higher(int32_t a, int32_t b) const {
    return lv[a] != lv[b] ? lv[a] > lv[b] : ts[a] > ts[b];
  }

  void up_add(int32_t v, int32_t w) {
    pos.set(pk(v, w), (int32_t)up[v].size());
    up[v].push_back(w);
  }
  void up_del(int32_t v, int32_t w) {
    size_t s = pos.find(pk(v, w));
    int32_t i = pos.v[s];
    pos.erase_at(s);
    int32_t last = up[v].back();
    up[v].pop_back();
    if (last != w) {
      up[v][i] = last;
      pos.set_existing(pk(v, last), i);
    }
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
    if (higher(u, v)) std::swap(u, v);
    PROF_END(0)
    if (col[u] == col[v]) {
      CLASH_BEGIN
      PROF_BEGIN(1)
      recolor(v);
      PROF_END(1)
      CLASH_END
    }
    PROF_BEGIN(2)
    if (refresh_scale <= 0) return;
    uint64_t r = rng.next();  // two independent 32-bit coins
    if ((uint32_t)r < thr[lv[u]]) ++refreshes, recolor(u);
    if ((uint32_t)(r >> 32) < thr[lv[v]]) ++refreshes, recolor(v);
    PROF_END(2)
  }
  void delete_edge(int32_t u, int32_t v) {
    PROF_BEGIN(3)
    unlink(u, v);
    PROF_END(3)
  }
  void refresh(int32_t v) {
    if (refresh_scale > 0 && (uint32_t)rng.next() < thr[lv[v]]) ++refreshes, recolor(v);
  }

  int32_t sample(int32_t v) {
    for (int t = 0; t < 64; ++t) {
      ++trials;
      int32_t c = (int32_t)rng.below(Delta + 1);
      if (!leu.contains(pk(v, c))) return c;
    }
    ++fallbacks;
    int32_t f = 0;
    for (int32_t c = 0; c <= Delta; ++c) f += !leu.contains(pk(v, c));
    int32_t r = (int32_t)rng.below(f);
    for (int32_t c = 0; c <= Delta; ++c)
      if (!leu.contains(pk(v, c)) && r-- == 0) return c;
    fail("G1Fast: no free colour (cannot happen)");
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
    for (size_t i = 0; i < U.size(); ++i) {
      int32_t w = U[i];
      if (lv[w] > lv[v]) {
        if (col[w] == c) ++evictions, recolor(w);
        refresh(w);
      }
    }
  }

  // same checker as G1::check
  std::string check(const std::vector<Edge>& e) const {
    std::string s = check_proper(n, e, col, Delta + 1);
    if (!s.empty()) return "G1Fast: " + s;
    size_t up_total = 0;
    FlatMap want(e.size() + 16);
    std::vector<int32_t> d(n, 0);
    for (auto& x : e) {
      for (int k = 0; k < 2; ++k) {
        int32_t a = k ? x.v : x.u, b = k ? x.u : x.v;
        if (lv[a] <= lv[b]) {
          ++up_total;
          uint64_t key = pk(a, b);
          if (!pos.contains(key)) return "G1Fast: missing NB>= entry";
          int32_t i = pos.get(key);
          if (i < 0 || i >= (int32_t)up[a].size() || up[a][i] != b) return "G1Fast: bad position";
          want.add(pk(b, col[a]), 1);
          ++d[b];
        }
      }
    }
    size_t have = 0;
    for (int32_t v = 0; v < n; ++v) have += up[v].size();
    if (have != up_total || pos.size() != up_total) return "G1Fast: NB>= has extra entries";
    if (want.size() != leu.size()) return "G1Fast: LEU size mismatch";
    std::string err;
    want.for_each([&](uint64_t k, int32_t c) {
      if (err.empty() && leu.get(k) != c) err = "G1Fast: LEU count mismatch";
    });
    if (!err.empty()) return err;
    for (int32_t v = 0; v < n; ++v)
      if (d[v] != dle[v]) return "G1Fast: |LEU| mismatch";
    return "";
  }
};

}  // namespace dc
