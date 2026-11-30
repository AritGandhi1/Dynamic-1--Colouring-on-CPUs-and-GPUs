// tests.cpp - every algorithm is checked against an independent recomputation
// after EVERY update: proper colouring, colour range, and every internal
// structure (G1: NB>= sets, LEU counts; BCHN: slot layout, positions, mu
// counts, invariants 3.2 and 3.3).
#include <cstring>
#include <functional>
#include <set>
#include "baselines.hpp"
#include "bchn.hpp"
#include "g1.hpp"

using namespace dc;

static int failures = 0, passes = 0;
#define EXPECT(cond, msg)                                       \
  do {                                                          \
    if (!(cond)) {                                              \
      ++failures;                                               \
      std::printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, msg); \
    } else                                                      \
      ++passes;                                                 \
  } while (0)

struct Case {
  std::string name;
  Graph g;
};

// Generic driver: build from empty graph, then random update stream.
// check(edges) must return "" when everything is consistent.
template <class Algo>
static std::string run_case(Algo& A, const Graph& U, double holdout, int nupd, uint64_t seed,
                            const std::function<std::string(const Algo&, const std::vector<Edge>&)>& check,
                            int every = 1) {
  UpdateStream S(U, holdout, seed);
  std::vector<Edge> cur;
  std::set<std::pair<int32_t, int32_t>> present;
  auto edges = [&]() {
    std::vector<Edge> e;
    for (auto& p : present) e.push_back({p.first, p.second});
    return e;
  };
  int step = 0;
  for (auto& x : S.present_edges()) {
    A.insert_edge(x.u, x.v);
    present.insert({x.u, x.v});
    if (++step % every == 0) {
      std::string s = check(A, edges());
      if (!s.empty()) return "initial insert " + std::to_string(step) + ": " + s;
    }
  }
  int done = 0;
  while (done < nupd) {
    auto B = S.next(std::min(50, nupd - done), 0.5);
    if (B.empty()) break;
    for (auto& u : B) {
      if (u.ins) A.insert_edge(u.u, u.v), present.insert({u.u, u.v});
      else A.delete_edge(u.u, u.v), present.erase({u.u, u.v});
      ++done;
      if (done % every == 0) {
        std::string s = check(A, edges());
        if (!s.empty()) return "update " + std::to_string(done) + ": " + s;
      }
    }
  }
  return check(A, edges());
}

// delete everything, then insert everything again (drives levels down, then up)
template <class Algo>
static std::string churn(Algo& A, const Graph& U,
                         const std::function<std::string(const Algo&, const std::vector<Edge>&)>& check) {
  std::vector<Edge> e = U.edges;
  std::mt19937_64 r(7);
  std::shuffle(e.begin(), e.end(), r);
  for (auto& x : e) A.insert_edge(x.u, x.v);
  std::string s = check(A, U.edges);
  if (!s.empty()) return "after insert-all: " + s;
  std::vector<Edge> left = U.edges;
  std::shuffle(e.begin(), e.end(), r);
  std::set<std::pair<int32_t, int32_t>> present;
  for (auto& x : U.edges) present.insert({x.u, x.v});
  size_t i = 0;
  for (auto& x : e) {
    A.delete_edge(x.u, x.v);
    present.erase({std::min(x.u, x.v), std::max(x.u, x.v)});
    if (++i % 97 == 0 || present.empty()) {
      std::vector<Edge> cur;
      for (auto& p : present) cur.push_back({p.first, p.second});
      s = check(A, cur);
      if (!s.empty()) return "during delete-all: " + s;
    }
  }
  std::shuffle(e.begin(), e.end(), r);
  for (auto& x : e) A.insert_edge(x.u, x.v);
  return check(A, U.edges);
}

static std::vector<Case> small_cases(uint64_t seed) {
  std::vector<Case> c;
  c.push_back({"er(300,1500)", gen_er(300, 1500, seed)});
  c.push_back({"rmat(10,6000)", gen_rmat(10, 6000, seed)});
  c.push_back({"star(400)", gen_star(400)});
  c.push_back({"clique(35)", gen_clique(35)});
  c.push_back({"grid(18)", gen_grid(18)});
  return c;
}

int main(int argc, char** argv) {
  int nseeds = argc > 1 ? std::atoi(argv[1]) : 3;
  auto g1chk = std::function<std::string(const G1&, const std::vector<Edge>&)>(
      [](const G1& a, const std::vector<Edge>& e) { return a.check(e); });
  auto bchk = std::function<std::string(const BCHN&, const std::vector<Edge>&)>(
      [](const BCHN& a, const std::vector<Edge>& e) { return a.check(e, true); });
  auto nchk = std::function<std::string(const NaiveDyn&, const std::vector<Edge>&)>(
      [](const NaiveDyn& a, const std::vector<Edge>& e) {
        return check_proper(a.n, e, a.col, a.Delta + 1);
      });

  int64_t bchn_up = 0, bchn_down = 0, bchn_unique = 0, g1_evict = 0, g1_refresh = 0;

  std::printf("[1] G1, every update checked\n");
  for (int s = 1; s <= nseeds; ++s)
    for (auto& C : small_cases(s)) {
      int32_t D = max_degree(C.g.n, C.g.edges);
      G1 A(C.g.n, D, 100 + s);
      std::string r = run_case<G1>(A, C.g, 0.5, 1500, s, g1chk);
      EXPECT(r.empty(), (C.name + " seed " + std::to_string(s) + ": " + r).c_str());
      g1_evict += A.evictions;
    }

  std::printf("[2] G1 with Refresh forced 10^4x more often (exercises the refresh path)\n");
  for (int s = 1; s <= nseeds; ++s)
    for (auto& C : small_cases(s)) {
      int32_t D = max_degree(C.g.n, C.g.edges);
      G1 A(C.g.n, D, 200 + s);
      A.refresh_scale = 1e4;
      std::string r = run_case<G1>(A, C.g, 0.5, 800, s, g1chk);
      EXPECT(r.empty(), (C.name + " seed " + std::to_string(s) + ": " + r).c_str());
      g1_refresh += A.refreshes;
    }

  std::printf("[3] BCHN, beta in {2,3,4,25}, every update checked (invariants included)\n");
  for (int beta : {2, 3, 4, 25})
    for (int s = 1; s <= nseeds; ++s)
      for (auto& C : small_cases(s)) {
        int32_t D = max_degree(C.g.n, C.g.edges);
        BCHN A(C.g.n, D, beta, 300 + s);
        std::string r = run_case<BCHN>(A, C.g, 0.5, 1500, s, bchk);
        EXPECT(r.empty(),
               (C.name + " beta " + std::to_string(beta) + " seed " + std::to_string(s) + ": " + r).c_str());
        bchn_up += A.moves_up, bchn_down += A.moves_down;
        bchn_unique += A.recolor_steps - A.recolor_calls;
      }

  std::printf("[4] churn: insert all, delete all, insert all (forces moves down and up)\n");
  for (int s = 1; s <= nseeds; ++s)
    for (auto& C : small_cases(s)) {
      int32_t D = max_degree(C.g.n, C.g.edges);
      BCHN B(C.g.n, D, 2, 400 + s);
      std::string r = churn<BCHN>(B, C.g, bchk);
      EXPECT(r.empty(), ("BCHN " + C.name + ": " + r).c_str());
      bchn_up += B.moves_up, bchn_down += B.moves_down;
      G1 A(C.g.n, D, 500 + s);
      r = churn<G1>(A, C.g, g1chk);
      EXPECT(r.empty(), ("G1 " + C.name + ": " + r).c_str());
    }

  std::printf("[5] larger skewed graph, checked every 2000 updates\n");
  {
    Graph g = gen_rmat(14, 120000, 9);
    int32_t D = max_degree(g.n, g.edges);
    G1 A(g.n, D, 11, g.edges.size());
    std::string r = run_case<G1>(A, g, 0.2, 20000, 9, g1chk, 2000);
    EXPECT(r.empty(), ("G1 rmat14: " + r).c_str());
    for (int beta : {2, 4}) {
      BCHN B(g.n, D, beta, 12, g.edges.size());
      r = run_case<BCHN>(B, g, 0.2, 20000, 9, bchk, 2000);
      EXPECT(r.empty(), ("BCHN rmat14 beta " + std::to_string(beta) + ": " + r).c_str());
      std::printf("  rmat14 beta=%d: Delta=%d levels=%d moves up=%lld down=%lld\n", beta, D, B.H,
                  (long long)B.moves_up, (long long)B.moves_down);
    }
    NaiveDyn N(g.n, D, g.edges.size());
    r = run_case<NaiveDyn>(N, g, 0.2, 20000, 9, nchk, 2000);
    EXPECT(r.empty(), ("Naive rmat14: " + r).c_str());
  }

  std::printf("[5b] dense small graphs, long streams: many conflicts, evictions, unique chains\n");
  for (int s = 1; s <= nseeds; ++s) {
    Graph g = gen_er(60, 1000, 50 + s);
    int32_t D = max_degree(g.n, g.edges);
    G1 A(g.n, D, 600 + s);
    std::string r = run_case<G1>(A, g, 0.5, 20000, s, g1chk);
    EXPECT(r.empty(), ("G1 dense: " + r).c_str());
    g1_evict += A.evictions;
    for (int beta : {2, 3}) {
      BCHN B(g.n, D, beta, 700 + s);
      r = run_case<BCHN>(B, g, 0.5, 20000, s, bchk);
      EXPECT(r.empty(), ("BCHN dense beta " + std::to_string(beta) + ": " + r).c_str());
      bchn_up += B.moves_up, bchn_down += B.moves_down;
      bchn_unique += B.recolor_steps - B.recolor_calls;
    }
  }

  std::printf("[5c] forced recolours of random vertices (drives eviction cascades and unique chains)\n");
  for (int s = 1; s <= nseeds; ++s) {
    Graph g = gen_rmat(9, 5000, 80 + s);
    int32_t D = max_degree(g.n, g.edges);
    G1 A(g.n, D, 800 + s);
    BCHN B(g.n, D, 2, 900 + s);
    for (auto& x : g.edges) A.insert_edge(x.u, x.v), B.insert_edge(x.u, x.v);
    Rng r(s);
    std::string ra, rb;
    for (int i = 0; i < 3000 && ra.empty() && rb.empty(); ++i) {
      int32_t v = (int32_t)r.below(g.n);
      A.recolor(v);
      B.recolor(v);
      if (i % 10 == 0) ra = A.check(g.edges), rb = B.check(g.edges);
    }
    if (ra.empty()) ra = A.check(g.edges);
    if (rb.empty()) rb = B.check(g.edges);
    EXPECT(ra.empty(), ("G1 forced: " + ra).c_str());
    EXPECT(rb.empty(), ("BCHN forced: " + rb).c_str());
    g1_evict += A.evictions;
    bchn_unique += B.recolor_steps - B.recolor_calls;
  }

  std::printf("[6] static greedy is proper and within Delta+1\n");
  for (auto& C : small_cases(5)) {
    int32_t D = max_degree(C.g.n, C.g.edges);
    auto col = static_greedy(C.g.n, build_csr(C.g.n, C.g.edges));
    EXPECT(check_proper(C.g.n, C.g.edges, col, D + 1).empty(), C.name.c_str());
  }

  std::printf("[7] the checkers catch planted corruption\n");
  {
    Graph g = gen_er(200, 800, 3);
    int32_t D = max_degree(g.n, g.edges);
    G1 A(g.n, D, 1);
    BCHN B(g.n, D, 2, 1);
    for (auto& x : g.edges) A.insert_edge(x.u, x.v), B.insert_edge(x.u, x.v);
    EXPECT(A.check(g.edges).empty() && B.check(g.edges).empty(), "clean state passes");
    Edge x = g.edges[0];
    // (a) monochromatic edge
    { G1 A2 = A; A2.col[x.u] = A2.col[x.v]; EXPECT(!A2.check(g.edges).empty(), "G1: mono edge caught"); }
    { BCHN B2 = B; B2.col[x.u] = B2.col[x.v]; EXPECT(!B2.check(g.edges).empty(), "BCHN: mono edge caught"); }
    // (b) stale LEU / mu counter
    { G1 A2 = A; A2.leu.add(pk(x.v, (A2.col[x.v] + 1) % (D + 1)), 1); EXPECT(!A2.check(g.edges).empty(), "G1: stale LEU caught"); }
    { BCHN B2 = B; B2.mu.add(pk(x.v, 0), 1); EXPECT(!B2.check(g.edges).empty(), "BCHN: stale mu caught"); }
    // (c) BCHN: a vertex at a wrong level breaks the layout / invariants
    {
      BCHN B2 = B;
      int32_t v = 0;
      while (v < B2.n && B2.adj[v].empty()) ++v;
      B2.lv[v] = (int8_t)((B2.lv[v] + 1) % B2.H);
      EXPECT(B2.H == 1 || !B2.check(g.edges).empty(), "BCHN: wrong level caught");
    }
  }

  std::printf("\ncoverage: G1 evictions=%lld refreshes=%lld | BCHN moves up=%lld down=%lld unique-chains=%lld\n",
              (long long)g1_evict, (long long)g1_refresh, (long long)bchn_up, (long long)bchn_down,
              (long long)bchn_unique);
  EXPECT(g1_evict > 0 && g1_refresh > 0, "G1 eviction and refresh paths were exercised");
  EXPECT(bchn_up > 0 && bchn_down > 0 && bchn_unique > 0, "BCHN up, down and unique paths were exercised");
  std::printf("%d checks passed, %d failed\n", passes, failures);
  return failures ? 1 : 0;
}
