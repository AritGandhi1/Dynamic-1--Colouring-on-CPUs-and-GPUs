// baselines.hpp - simple comparison points.
//  NaiveDyn : keep full adjacency; when an inserted edge is monochromatic,
//             the larger-id endpoint takes the smallest colour unused by its
//             neighbours (first fit). O(deg) per conflict, no guarantee on
//             work, uses at most Delta+1 colours.
//  static_greedy : colour the whole current graph from scratch, first fit
//             in vertex order, on a CSR. This is "recompute after each batch".
#pragma once
#include "common.hpp"

namespace dc {

struct NaiveDyn {
  int32_t n = 0, Delta = 0;
  std::vector<std::vector<int32_t>> adj;
  std::vector<int32_t> col, mark;
  int32_t stamp = 0;
  FlatMap pos;
  int64_t recolors = 0, scanned = 0, max_scan = 0;
  bool pick_smaller_id = false;  // test only: recolour the smaller-id endpoint instead
  NaiveDyn(int32_t n_, int32_t Delta_, size_t m_hint = 0)
      : n(n_), Delta(Delta_), adj(n_), col(n_, 0), mark(Delta_ + 2, 0) {
    pos.init(2 * m_hint + 16);
  }
  int32_t num_colours() const { return Delta + 1; }
  void add(int32_t y, int32_t x) {
    pos.set(pk(y, x), (int32_t)adj[y].size());
    adj[y].push_back(x);
  }
  void del(int32_t y, int32_t x) {
    uint64_t key = pk(y, x);
    int32_t i = pos.get(key), last = adj[y].back();
    adj[y][i] = last;
    pos.set(pk(y, last), i);
    adj[y].pop_back();
    pos.erase(key);
  }
  void insert_edge(int32_t u, int32_t v) {
    add(u, v);
    add(v, u);
    if (col[u] == col[v]) {
      CLASH_BEGIN
      int32_t w = pick_smaller_id ? std::min(u, v) : std::max(u, v);
      ++recolors;
      scanned += (int64_t)adj[w].size();  // neighbours looked at to fix the clash
      if ((int64_t)adj[w].size() > max_scan) max_scan = (int64_t)adj[w].size();
      if (++stamp == 0) std::fill(mark.begin(), mark.end(), 0), stamp = 1;
      for (int32_t x : adj[w]) mark[col[x]] = stamp;
      int32_t c = 0;
      while (mark[c] == stamp) ++c;
      col[w] = c;
      CLASH_END
    }
  }
  void delete_edge(int32_t u, int32_t v) {
    del(u, v);
    del(v, u);
  }
};

struct CSR {
  std::vector<int64_t> off;
  std::vector<int32_t> adj;
};
inline CSR build_csr(int32_t n, const std::vector<Edge>& e) {
  CSR g;
  g.off.assign(n + 1, 0);
  for (auto& x : e) ++g.off[x.u + 1], ++g.off[x.v + 1];
  for (int32_t i = 0; i < n; ++i) g.off[i + 1] += g.off[i];
  g.adj.resize(g.off[n]);
  std::vector<int64_t> p(g.off.begin(), g.off.end() - 1);
  for (auto& x : e) g.adj[p[x.u]++] = x.v, g.adj[p[x.v]++] = x.u;
  return g;
}
// first-fit in vertex order; returns colours in [0, Delta]
inline std::vector<int32_t> static_greedy(int32_t n, const CSR& g) {
  std::vector<int32_t> col(n, -1);
  std::vector<int32_t> mark;
  for (int32_t v = 0; v < n; ++v) {
    int64_t d = g.off[v + 1] - g.off[v];
    if ((int64_t)mark.size() < d + 2) mark.resize(d + 2, -1);
    for (int64_t i = g.off[v]; i < g.off[v + 1]; ++i) {
      int32_t c = col[g.adj[i]];
      if (c >= 0 && c <= d) mark[c] = v;
    }
    int32_t c = 0;
    while (mark[c] == v) ++c;
    col[v] = c;
  }
  return col;
}

}  // namespace dc
