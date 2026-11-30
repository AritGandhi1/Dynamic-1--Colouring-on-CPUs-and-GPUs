// bchn.hpp - fully dynamic (Delta+1)-colouring of Bhattacharya, Chakrabarty,
// Henzinger & Nanongkai (SODA 2018, arXiv 1711.04355), Section 3:
// randomized, O(log Delta) expected amortized update time.
//
// Hierarchical partition (levels 4..L, L = log_beta Delta, at least 4).
// Internally we use relative levels k = level - 4 in [0, H), H = L - 3.
//   N_v(i, j)   = neighbours of v with level in [i, j]
//   Inv 3.2     : k(v) > 0  =>  |N_v(0, k-1)| >= beta^(k-1)       ("enough below")
//   Inv 3.3     : |N_v(0, k)| <= beta^(k+4)                        ("not too many")
//   MAINTAIN-HP : while some vertex is dirty: a 3.3 violator moves UP to the
//                 smallest k with |N(0,k)| <= beta^(k+4); otherwise a 3.2
//                 violator moves DOWN to the largest k with
//                 |N(0,k-1)| >= beta^(k-1) (or to 0). 3.3 is fixed first.
// Colours [0, Delta]. For v at level k:
//   C+_v   = colours of neighbours at level >= k (counted by mu_v)
//   blank  = colour not in C+_v used by no below-neighbour (level < k)
//   unique = colour not in C+_v used by exactly one below-neighbour
//   RECOLOR(v): pick c uniformly from blank U unique; if unique, the one
//               below-neighbour with c is recoloured next (strictly lower
//               level, so the chain has length <= H).
// Insert: update structures, MAINTAIN-HP, then if the edge is monochromatic
// RECOLOR the endpoint with the larger tau (last recolour time).
// Delete: update structures, MAINTAIN-HP. Level moves never recolour.
//
// Data layout (ours). adj[v] is one array split into slots s = 0..H:
//   slot k(v)        = all below-neighbours (level < k(v))
//   slot j+1, j>=k(v) = neighbours at level exactly j
//   slots < k(v) are empty.
// A neighbour w of v lives in slot  max(k(w), k(v)-1) + 1.
// st[v*(H+1)+s] = start of slot s; the last slot ends at adj[v].size().
// Moving one entry to a neighbouring slot = one swap + one boundary shift.
// Moving v up a..b only re-labels slots (below absorbs slots a..b);
// moving v down splits the old below slot by counting sort.
// pos: (v,w) -> index of w in adj[v].  mu: (v,colour) -> count in C+_v.
#pragma once
#include "common.hpp"

namespace dc {

struct BCHN {
  int32_t n = 0, Delta = 0, beta = 2, H = 1, Labs = 4;
  std::vector<int64_t> pw;  // beta^i, capped
  std::vector<int8_t> lv;
  std::vector<int32_t> col;
  std::vector<int64_t> tau;
  int64_t now = 1;
  std::vector<std::vector<int32_t>> adj;
  std::vector<int32_t> st;
  FlatMap pos, mu;
  Rng rng;
  // scratch
  std::vector<int32_t> mark, cnt, who;
  int32_t stamp = 0;
  std::vector<int32_t> cand, deferred;
  std::vector<char> incand, indef;
  std::vector<int32_t> tmp;
  std::vector<int64_t> hist;
  // statistics
  int64_t recolor_calls = 0, recolor_steps = 0, fallbacks = 0, moves_up = 0, moves_down = 0,
          move_work = 0;

  BCHN(int32_t n_, int32_t Delta_, int32_t beta_, uint64_t seed, size_t m_hint = 0)
      : n(n_), Delta(std::max(1, Delta_)), beta(std::max(2, beta_)), rng(seed) {
    // smallest L >= 4 with beta^L >= Delta, so Inv 3.3 holds trivially at the top
    pw.assign(1, 1);
    while ((int)pw.size() < 64) pw.push_back(pw.back() > (int64_t(1) << 56) / beta ? pw.back() : pw.back() * beta);
    Labs = 4;
    while (pw[Labs] < Delta) ++Labs;
    H = Labs - 3;
    lv.assign(n, 0);
    col.resize(n);
    tau.assign(n, 0);
    adj.resize(n);
    st.assign((size_t)n * (H + 1), 0);
    pos.init(2 * m_hint + 16);
    mu.init(m_hint + 16);
    for (int32_t v = 0; v < n; ++v) col[v] = (int32_t)rng.below(Delta + 1);
    mark.assign(Delta + 1, 0);
    cnt.assign(Delta + 1, 0);
    who.assign(Delta + 1, 0);
    incand.assign(n, 0);
    indef.assign(n, 0);
    hist.assign(H + 1, 0);
  }

  int32_t num_colours() const { return Delta + 1; }

  // ------------------------------------------------------------ layout
  int32_t* S(int32_t v) { return &st[(size_t)v * (H + 1)]; }
  const int32_t* S(int32_t v) const { return &st[(size_t)v * (H + 1)]; }
  int32_t send(int32_t v, int s) const {  // end of slot s
    return s < H ? S(v)[s + 1] : (int32_t)adj[v].size();
  }
  static int slot_for(int kv, int kw) { return std::max(kw, kv - 1) + 1; }
  int32_t below(int32_t v) const { return send(v, lv[v]); }            // |N(0,k-1)|
  int32_t upto(int32_t v, int k) const { return send(v, k + 1); }     // |N(0,k)|, k >= k(v)

  void swap_entries(int32_t v, int32_t i, int32_t j) {
    if (i == j) return;
#ifdef DC_PROFILE
    ++dc::prof().c[13];
#endif
    auto& A = adj[v];
    std::swap(A[i], A[j]);
    pos.set(pk(v, A[i]), i);
    pos.set(pk(v, A[j]), j);
  }
  // move the entry at index idx of adj[v] from slot s to slot t; returns new index
  int32_t move_entry(int32_t v, int32_t idx, int s, int t) {
    int32_t* b = S(v);
    while (s < t) {
      int32_t last = b[s + 1] - 1;
      swap_entries(v, idx, last);
      idx = last;
      --b[s + 1];
      ++s;
    }
    while (s > t) {
      int32_t first = b[s];
      swap_entries(v, idx, first);
      idx = first;
      ++b[s];
      --s;
    }
    return idx;
  }

  void add_entry(int32_t y, int32_t x) {
    int32_t idx = (int32_t)adj[y].size();
    adj[y].push_back(x);
    pos.set(pk(y, x), idx);
    move_entry(y, idx, H, slot_for(lv[y], lv[x]));
  }
  void remove_entry(int32_t y, int32_t x) {
    uint64_t key = pk(y, x);
    int32_t idx = move_entry(y, pos.get(key), slot_for(lv[y], lv[x]), H);
    int32_t last = (int32_t)adj[y].size() - 1;
    swap_entries(y, idx, last);
    adj[y].pop_back();
    pos.erase(key);
  }

  // ------------------------------------------------------------ updates
  void insert_edge(int32_t u, int32_t v) {
    PROF_BEGIN(0)
    add_entry(u, v);
    add_entry(v, u);
    PROF_END(0)
    PROF_BEGIN(5)
    if (lv[v] >= lv[u]) mu.add(pk(u, col[v]), 1);
    if (lv[u] >= lv[v]) mu.add(pk(v, col[u]), 1);
    PROF_END(5)
    PROF_BEGIN(6)
    push_cand(u);
    push_cand(v);
    maintain();
    PROF_END(6)
    if (col[u] == col[v]) {
      CLASH_BEGIN
      PROF_BEGIN(1)
      recolor(tau[u] > tau[v] ? u : v);
      PROF_END(1)
      CLASH_END
    }
  }
  void delete_edge(int32_t u, int32_t v) {
    PROF_BEGIN(7)
    if (lv[v] >= lv[u]) mu.add(pk(u, col[v]), -1);
    if (lv[u] >= lv[v]) mu.add(pk(v, col[u]), -1);
    PROF_END(7)
    PROF_BEGIN(3)
    remove_entry(u, v);
    remove_entry(v, u);
    PROF_END(3)
    PROF_BEGIN(8)
    push_cand(u);
    push_cand(v);
    maintain();
    PROF_END(8)
  }

  // ------------------------------------------------------------ MAINTAIN-HP
  bool viol33(int32_t v) const { return lv[v] < H - 1 && upto(v, lv[v]) > pw[lv[v] + 4]; }
  bool viol32(int32_t v) const { return lv[v] > 0 && below(v) < pw[lv[v] - 1]; }
  void push_cand(int32_t v) {
    if (!incand[v]) incand[v] = 1, cand.push_back(v);
  }
  void maintain() {
    for (;;) {
      while (!cand.empty()) {
        int32_t y = cand.back();
        cand.pop_back();
        incand[y] = 0;
        if (viol33(y)) move_up(y);
        else if (viol32(y) && !indef[y]) indef[y] = 1, deferred.push_back(y);
      }
      if (deferred.empty()) break;
      int32_t y = deferred.back();
      deferred.pop_back();
      indef[y] = 0;
      if (viol33(y)) move_up(y);
      else if (viol32(y)) move_down(y);
    }
  }

  void move_up(int32_t x) {
    int a = lv[x], b = a + 1;
    while (b < H - 1 && upto(x, b) > pw[b + 4]) ++b;
    ++moves_up;
    int32_t* bx = S(x);
    // x's own mu loses neighbours at levels a..b-1 (slots a+1..b)
    for (int32_t i = bx[a + 1]; i < bx[b + 1]; ++i) mu.add(pk(x, col[adj[x][i]]), -1);
    // neighbours at level <= b: x's entry moves in their arrays
    int32_t lim = send(x, b + 1);
    move_work += lim;
    for (int32_t i = 0; i < lim; ++i) {
      int32_t y = adj[x][i];
      int ky = lv[y];
      int s = slot_for(ky, a), t = slot_for(ky, b);
      if (s != t) {
        move_entry(y, pos.get(pk(y, x)), s, t);
        push_cand(y);
      }
      if (ky > a && ky <= b) mu.add(pk(y, col[x]), 1);  // now k(x) >= k(y)
    }
    for (int s = 0; s <= b; ++s) bx[s] = 0;  // slots a..b merge into below
    lv[x] = (int8_t)b;
    push_cand(x);
  }

  void move_down(int32_t x) {
    int a = lv[x];
    int32_t* bx = S(x);
    int32_t B = bx[a + 1];  // size of old below slot
    // histogram of below-neighbours by level, choose target b
    std::fill(hist.begin(), hist.end(), 0);
    for (int32_t i = 0; i < B; ++i) ++hist[lv[adj[x][i]]];
    int b = 0;
    std::vector<int64_t> pre(a + 1, 0);  // pre[k] = |N(0, k-1)|
    for (int k = 1; k < a; ++k) pre[k] = pre[k - 1] + hist[k - 1];
    for (int k = a - 1; k >= 1; --k)
      if (pre[k] >= pw[k - 1]) {
        b = k;
        break;
      }
    ++moves_down;
    // neighbours at level <= a: x's entry moves in their arrays
    int32_t lim = send(x, a + 1);
    move_work += lim;
    for (int32_t i = 0; i < lim; ++i) {
      int32_t y = adj[x][i];
      int ky = lv[y];
      int s = slot_for(ky, a), t = slot_for(ky, b);
      if (s != t) {
        move_entry(y, pos.get(pk(y, x)), s, t);
        push_cand(y);
      }
      if (ky > b && ky <= a) mu.add(pk(y, col[x]), -1);  // now k(x) < k(y)
    }
    // split old below slot [0,B) into slots b..a by counting sort
    std::vector<int32_t> start(a + 2, 0);
    for (int32_t i = 0; i < B; ++i) ++start[slot_for(b, lv[adj[x][i]])];
    int32_t acc = 0;
    for (int s = 0; s <= a; ++s) {
      int32_t c = start[s];
      start[s] = acc;
      acc += c;
    }
    tmp.resize(B);
    std::vector<int32_t> fillp(start.begin(), start.end());
    for (int32_t i = 0; i < B; ++i) {
      int32_t w = adj[x][i];
      tmp[fillp[slot_for(b, lv[w])]++] = w;
    }
    for (int32_t i = 0; i < B; ++i) {
      int32_t w = tmp[i];
      if (adj[x][i] != w) adj[x][i] = w;
      pos.set(pk(x, w), i);
      if (lv[w] >= b) mu.add(pk(x, col[w]), 1);  // gains neighbours at levels b..a-1
    }
    for (int s = 0; s <= b; ++s) bx[s] = 0;
    for (int s = b + 1; s <= a; ++s) bx[s] = start[s];
    lv[x] = (int8_t)b;
    push_cand(x);
  }

  // ------------------------------------------------------------ RECOLOR
  void recolor(int32_t v) {
    ++recolor_calls;
    int32_t x = v;
    for (;;) {
      ++recolor_steps;
      int k = lv[x];
      PROF_BEGIN(12)
      int32_t B = below(x);
      if (++stamp == 0) std::fill(mark.begin(), mark.end(), 0), stamp = 1;
      for (int32_t i = 0; i < B; ++i) {
        int32_t w = adj[x][i], c = col[w];
        if (mark[c] != stamp) mark[c] = stamp, cnt[c] = 0;
        ++cnt[c];
        who[c] = w;
      }
      auto ok = [&](int32_t c) {
        return (mark[c] != stamp || cnt[c] <= 1) && !mu.contains(pk(x, c));
      };
      int32_t c = -1;
      for (int t = 0; t < 64 && c < 0; ++t) {
        int32_t z = (int32_t)rng.below(Delta + 1);
        if (ok(z)) c = z;
      }
      if (c < 0) {  // exact: uniform over blank U unique
        ++fallbacks;
        int32_t f = 0;
        for (int32_t z = 0; z <= Delta; ++z) f += ok(z);
        if (f == 0) fail("BCHN: empty blank/unique set (cannot happen)");
        int32_t r = (int32_t)rng.below(f);
        for (int32_t z = 0; z <= Delta; ++z)
          if (ok(z) && r-- == 0) {
            c = z;
            break;
          }
      }
      PROF_END(12)
      int32_t old = col[x];
      col[x] = c;
      tau[x] = now++;
      PROF_BEGIN(11)
      if (c != old) {  // x counts in mu_w for every w at level <= k
        int32_t lim = upto(x, k);
        for (int32_t i = 0; i < lim; ++i) {
          int32_t w = adj[x][i];
          mu.add(pk(w, old), -1);
          mu.add(pk(w, c), 1);
        }
      }
      PROF_END(11)
      bool unique = mark[c] == stamp && cnt[c] == 1;
      if (!unique) break;
      x = who[c];  // its level is < k
    }
  }

  // ------------------------------------------------------------ checker
  std::string check(const std::vector<Edge>& e, bool invariants = true) const {
    std::string s = check_proper(n, e, col, Delta + 1);
    if (!s.empty()) return "BCHN: " + s;
    std::vector<int32_t> deg(n, 0);
    for (auto& x : e) ++deg[x.u], ++deg[x.v];
    for (int32_t v = 0; v < n; ++v)
      if ((int32_t)adj[v].size() != deg[v]) return "BCHN: degree mismatch at " + std::to_string(v);
    for (auto& x : e)
      if (!pos.contains(pk(x.u, x.v)) || !pos.contains(pk(x.v, x.u))) return "BCHN: missing edge";
    if (pos.size() != 2 * e.size()) return "BCHN: pos size mismatch";
    FlatMap want(e.size() + 16);
    for (int32_t v = 0; v < n; ++v) {
      const int32_t* b = S(v);
      int k = lv[v];
      if (k < 0 || k >= H) return "BCHN: level out of range";
      for (int s = 0; s <= k; ++s)
        if (b[s] != 0) return "BCHN: nonzero start of empty slot";
      for (int s = 0; s <= H; ++s)
        if (send(v, s) < b[s]) return "BCHN: slot boundaries not monotone";
      for (int s = 0; s <= H; ++s)
        for (int32_t i = b[s]; i < send(v, s); ++i) {
          int32_t w = adj[v][i];
          if (slot_for(k, lv[w]) != s) return "BCHN: entry in wrong slot";
          if (pos.get(pk(v, w)) != i) return "BCHN: bad position";
          if (lv[w] >= k) want.add(pk(v, col[w]), 1);
        }
      if (invariants) {
        if (viol32(v)) return "BCHN: invariant 3.2 violated at " + std::to_string(v);
        if (viol33(v)) return "BCHN: invariant 3.3 violated at " + std::to_string(v);
      }
    }
    if (want.size() != mu.size()) return "BCHN: mu size mismatch";
    std::string err;
    want.for_each([&](uint64_t key, int32_t c) {
      if (err.empty() && mu.get(key) != c) err = "BCHN: mu count mismatch";
    });
    return err;
  }

  std::vector<int64_t> level_histogram() const {
    std::vector<int64_t> h(H, 0);
    for (int32_t v = 0; v < n; ++v) ++h[lv[v]];
    return h;
  }
};

}  // namespace dc
