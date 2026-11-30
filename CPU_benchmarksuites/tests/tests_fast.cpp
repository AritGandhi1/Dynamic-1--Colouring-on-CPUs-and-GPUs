// tests_fast.cpp - checks for the optimized versions (G1Fast, BCHNFast, FastMap).
//  [1] FastMap against std::map under random add / set / erase (many rebuilds)
//  [2] G1Fast: every structure re-checked after every update (as tests.cpp [1])
//  [3] G1Fast with Refresh forced 10^4x more often
//  [4] BCHNFast, beta 2,3,4,25: full check incl. invariants after every update
//  [5] equivalence: same seed -> BCHNFast picks exactly the same colours and
//      levels as BCHN after every update; G1Fast with Refresh off picks exactly
//      the same colours as G1 with Refresh off
//  [6] delete-all / insert-all churn and a bigger R-MAT graph
#include <functional>
#include <map>
#include <set>
#include "bchn.hpp"
#include "bchn_fast.hpp"
#include "g1.hpp"
#include "g1_fast.hpp"

using namespace dc;
static int failures = 0, passes = 0;
#define EXPECT(cond, msg)                                         \
  do {                                                            \
    if (!(cond)) {                                                \
      ++failures;                                                 \
      std::printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, msg);  \
    } else                                                        \
      ++passes;                                                   \
  } while (0)

struct Case {
  std::string name;
  Graph g;
};
static std::vector<Case> small_cases(uint64_t seed) {
  std::vector<Case> c;
  c.push_back({"er(300,1500)", gen_er(300, 1500, seed)});
  c.push_back({"rmat(10,6000)", gen_rmat(10, 6000, seed)});
  c.push_back({"star(400)", gen_star(400)});
  c.push_back({"clique(35)", gen_clique(35)});
  c.push_back({"grid(18)", gen_grid(18)});
  return c;
}

// build from empty, then a random stream; call step(update) after each update
template <class F>
static std::string drive(const Graph& U, double holdout, int nupd, uint64_t seed, F step) {
  UpdateStream S(U, holdout, seed);
  std::set<std::pair<int32_t, int32_t>> present;
  auto edges = [&]() {
    std::vector<Edge> e;
    for (auto& p : present) e.push_back({p.first, p.second});
    return e;
  };
  int k = 0;
  for (auto& x : S.present_edges()) {
    present.insert({x.u, x.v});
    std::string s = step(Update{true, x.u, x.v}, edges);
    if (!s.empty()) return "initial insert " + std::to_string(k) + ": " + s;
    ++k;
  }
  int done = 0;
  while (done < nupd) {
    auto B = S.next(std::min(50, nupd - done), 0.5);
    if (B.empty()) break;
    for (auto& u : B) {
      if (u.ins) present.insert({u.u, u.v});
      else present.erase({u.u, u.v});
      std::string s = step(u, edges);
      if (!s.empty()) return "update " + std::to_string(done) + ": " + s;
      ++done;
    }
  }
  return "";
}
template <class A>
static void apply(A& a, const Update& u) {
  if (u.ins) a.insert_edge(u.u, u.v);
  else a.delete_edge(u.u, u.v);
}

int main(int argc, char** argv) {
  int nseeds = argc > 1 ? std::atoi(argv[1]) : 3;
  int64_t evict = 0, refr = 0, ups = 0, downs = 0, rebuilds = 0, flat_runs = 0;

  std::printf("[1] FastMap vs std::map\n");
  for (int s = 1; s <= nseeds; ++s) {
    FastMap F(16);
    std::map<uint64_t, int32_t> M;
    Rng r(s);
    bool ok = true;
    for (int it = 0; it < 300000 && ok; ++it) {
      uint64_t key = pk((int32_t)r.below(300), (int32_t)r.below(50));
      int op = (int)r.below(4);
      if (op == 0) {
        F.add(key, 1);
        if (++M[key] == 0) M.erase(key);
      } else if (op == 1) {
        F.add(key, -1);
        if (--M[key] == 0) M.erase(key);
      } else if (op == 2) {
        F.erase(key);
        M.erase(key);
      } else {
        int32_t val = (int32_t)r.below(5) + 1;
        F.set(key, val);
        M[key] = val;
      }
      if (it % 1000 == 0) {
        if (F.size() != M.size()) ok = false;
        for (auto& p : M)
          if (F.get(p.first) != p.second) ok = false;
        size_t cnt = 0;
        F.for_each([&](uint64_t, int32_t) { ++cnt; });
        if (cnt != M.size()) ok = false;
      }
    }
    rebuilds += F.rebuilds;
    EXPECT(ok, ("FastMap seed " + std::to_string(s)).c_str());
  }

  std::printf("[2] G1Fast, every update checked\n");
  for (int s = 1; s <= nseeds; ++s)
    for (auto& C : small_cases(s)) {
      int32_t D = max_degree(C.g.n, C.g.edges);
      G1Fast A(C.g.n, D, 100 + s);
      std::string r = drive(C.g, 0.5, 1500, s, [&](const Update& u, auto& edges) {
        apply(A, u);
        return A.check(edges());
      });
      EXPECT(r.empty(), (C.name + " seed " + std::to_string(s) + ": " + r).c_str());
      evict += A.evictions;
    }

  std::printf("[3] G1Fast with Refresh forced 10^4x more often\n");
  for (int s = 1; s <= nseeds; ++s)
    for (auto& C : small_cases(s)) {
      int32_t D = max_degree(C.g.n, C.g.edges);
      G1Fast A(C.g.n, D, 200 + s);
      A.set_refresh_scale(1e4);
      std::string r = drive(C.g, 0.5, 800, s, [&](const Update& u, auto& edges) {
        apply(A, u);
        return A.check(edges());
      });
      EXPECT(r.empty(), (C.name + " seed " + std::to_string(s) + ": " + r).c_str());
      refr += A.refreshes;
    }

  std::printf("[4] BCHNFast, beta in {2,3,4,25}, every update checked (invariants included)\n");
  for (int beta : {2, 3, 4, 25})
    for (int s = 1; s <= nseeds; ++s)
      for (auto& C : small_cases(s)) {
        int32_t D = max_degree(C.g.n, C.g.edges);
        BCHNFast A(C.g.n, D, beta, 300 + s);
        flat_runs += A.flat;
        std::string r = drive(C.g, 0.5, 1500, s, [&](const Update& u, auto& edges) {
          apply(A, u);
          return A.check(edges(), true);
        });
        EXPECT(r.empty(), (C.name + " beta " + std::to_string(beta) + " seed " + std::to_string(s) + ": " + r).c_str());
        ups += A.moves_up, downs += A.moves_down;
      }

  std::printf("[5] equivalence with the original code (same seed, same choices)\n");
  for (int beta : {2, 3, 25})
    for (int s = 1; s <= nseeds; ++s)
      for (auto& C : small_cases(s)) {
        int32_t D = max_degree(C.g.n, C.g.edges);
        BCHN A(C.g.n, D, beta, 900 + s);
        BCHNFast B(C.g.n, D, beta, 900 + s);
        std::string r = drive(C.g, 0.3, 3000, s, [&](const Update& u, auto&) {
          apply(A, u), apply(B, u);
          if (A.col != B.col) return std::string("colours differ");
          if (A.lv != B.lv) return std::string("levels differ");
          if (A.adj != B.adj) return std::string("lists differ");
          return std::string();
        });
        EXPECT(r.empty(), ("BCHN==BCHNFast " + C.name + " beta " + std::to_string(beta) + ": " + r).c_str());
      }
  for (int s = 1; s <= nseeds; ++s)
    for (auto& C : small_cases(s)) {
      int32_t D = max_degree(C.g.n, C.g.edges);
      G1 A(C.g.n, D, 950 + s);
      G1Fast B(C.g.n, D, 950 + s);
      A.refresh_scale = 0;
      B.set_refresh_scale(0);
      std::string r = drive(C.g, 0.3, 3000, s, [&](const Update& u, auto&) {
        apply(A, u), apply(B, u);
        if (A.col != B.col) return std::string("colours differ");
        if (A.up != B.up) return std::string("lists differ");
        return std::string();
      });
      EXPECT(r.empty(), ("G1==G1Fast (no refresh) " + C.name + ": " + r).c_str());
    }

  std::printf("[6] churn (delete all, insert all) and rmat(14, 120000)\n");
  for (int s = 1; s <= nseeds; ++s)
    for (auto& C : small_cases(s)) {
      int32_t D = max_degree(C.g.n, C.g.edges);
      for (int beta : {2, 25}) {
        BCHNFast B(C.g.n, D, beta, 400 + s);
        std::vector<Edge> e = C.g.edges;
        std::mt19937_64 r(7);
        std::shuffle(e.begin(), e.end(), r);
        for (auto& x : e) B.insert_edge(x.u, x.v);
        std::string m = B.check(C.g.edges, true);
        std::shuffle(e.begin(), e.end(), r);
        for (auto& x : e) B.delete_edge(x.u, x.v);
        if (m.empty()) m = B.check({}, true);
        for (auto& x : e) B.insert_edge(x.u, x.v);
        if (m.empty()) m = B.check(C.g.edges, true);
        EXPECT(m.empty(), ("BCHNFast churn " + C.name + ": " + m).c_str());
        ups += B.moves_up, downs += B.moves_down;
      }
      G1Fast A(C.g.n, D, 500 + s);
      std::vector<Edge> e = C.g.edges;
      std::mt19937_64 r(7);
      std::shuffle(e.begin(), e.end(), r);
      for (auto& x : e) A.insert_edge(x.u, x.v);
      std::string m = A.check(C.g.edges);
      for (auto& x : e) A.delete_edge(x.u, x.v);
      if (m.empty()) m = A.check({});
      for (auto& x : e) A.insert_edge(x.u, x.v);
      if (m.empty()) m = A.check(C.g.edges);
      EXPECT(m.empty(), ("G1Fast churn " + C.name + ": " + m).c_str());
    }
  {
    Graph g = gen_rmat(14, 120000, 5);
    int32_t D = max_degree(g.n, g.edges);
    G1Fast A(g.n, D, 11, g.edges.size());
    int k = 0;
    std::string r = drive(g, 0.2, 20000, 9, [&](const Update& u, auto& edges) {
      apply(A, u);
      return (++k % 2000 == 0) ? A.check(edges()) : std::string();
    });
    EXPECT(r.empty(), ("G1Fast rmat14: " + r).c_str());
    for (int beta : {2, 25}) {
      BCHNFast B(g.n, D, beta, 12, g.edges.size());
      k = 0;
      r = drive(g, 0.2, 20000, 9, [&](const Update& u, auto& edges) {
        apply(B, u);
        return (++k % 2000 == 0) ? B.check(edges(), true) : std::string();
      });
      EXPECT(r.empty(), ("BCHNFast rmat14 beta " + std::to_string(beta) + ": " + r).c_str());
    }
  }
  std::printf("\ncoverage: FastMap rebuilds=%lld | G1Fast evictions=%lld refreshes=%lld | BCHNFast up=%lld down=%lld one-level runs=%lld\n",
              (long long)rebuilds, (long long)evict, (long long)refr, (long long)ups, (long long)downs, (long long)flat_runs);
  EXPECT(rebuilds > 0 && evict > 0 && refr > 0 && ups > 0 && downs > 0 && flat_runs > 0, "all paths exercised");
  std::printf("%d passed, %d failed\n", passes, failures);
  return failures ? 1 : 0;
}
