// bench.cpp - one algorithm on one graph per process (keeps memory honest).
//
//   ./bench --graph data/soc-Slashdot0902_adj.tsv --algo g1|bchn|g1fast|bchnfast|naive|static
//           [--beta 2] [--holdout 0.1] [--updates 200000] [--seed 1] [--check 1]
//           [--init random|zero]   (initial colours on the empty graph; naive is always zero)
//
// Protocol: U = input graph, Delta = max_degree(U). A random 10% of U starts
// absent. Phase 1 ("load"): the other 90% is inserted one edge at a time into
// the empty graph. Phase 2 ("updates"): --updates random updates, 50%
// insertions of absent edges / 50% deletions of present ones, generated in
// chunks of 10,000 (deletions first in a chunk). Only the algorithm's calls
// are timed. --algo static colours the final graph from scratch instead.
// Output: one CSV line (header with --header).
// Per-op columns: setup_ms = constructor (empty structure), ins_us / del_us =
// mean time per insertion / deletion in the update phase (each chunk runs its
// deletions, then its insertions, so each group is timed with two clock reads).
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif
#include <chrono>
#include <cstring>
#include "baselines.hpp"
#include "bchn.hpp"
#include "g1.hpp"
#include "bchn_fast.hpp"
#include "g1_fast.hpp"

using namespace dc;
using Clock = std::chrono::steady_clock;
static double secs(Clock::time_point a, Clock::time_point b) {
  return std::chrono::duration<double>(b - a).count();
}
static double peak_mb() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS pmc;
  GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
  return pmc.PeakWorkingSetSize / (1024.0 * 1024.0);
#else
  rusage r;
  getrusage(RUSAGE_SELF, &r);
  return r.ru_maxrss / 1024.0;
#endif
}

struct Stats {  // counters an algorithm exposes
  int64_t recolours = 0, a = 0, b = 0, c = 0, fallbacks = 0;
};
static Stats stats(const G1& A) { return {A.recolors, A.evictions, A.refreshes, 0, A.fallbacks}; }
static Stats stats(const BCHN& A) {
  return {A.recolor_steps, A.moves_up, A.moves_down, A.move_work, A.fallbacks};
}
static Stats stats(const G1Fast& A) { return {A.recolors, A.evictions, A.refreshes, 0, A.fallbacks}; }
static Stats stats(const BCHNFast& A) {
  return {A.recolor_steps, A.moves_up, A.moves_down, A.move_work, A.fallbacks};
}
static Stats stats(const NaiveDyn& A) { return {A.recolors, 0, 0, 0, 0}; }

static const char* HEADER =
    "graph,algo,init,beta,n,m,m0,Delta,levels,load_s,load_us_per_edge,load_recolours_per_edge,updates,upd_us,"
    "recolours_per_upd,a_per_upd,b_per_upd,c_per_upd,fallbacks,colours_after_load,"
    "colours_after_updates,peak_mb,check,static_csr_s,static_greedy_s,static_colours,"
    "setup_ms,n_ins,ins_us,n_del,del_us";

int main(int argc, char** argv) {
  std::string graph, algo = "g1";
  int beta = 2, check = 1, pin = -1;
  double holdout = 0.1;
  int64_t updates = 200000;
  uint64_t seed = 1;
  bool header = false;
  std::string init_mode = "random";
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto nx = [&]() { return std::string(i + 1 < argc ? argv[++i] : ""); };
    if (a == "--graph") graph = nx();
    else if (a == "--algo") algo = nx();
    else if (a == "--beta") beta = std::stoi(nx());
    else if (a == "--holdout") holdout = std::stod(nx());
    else if (a == "--updates") updates = std::stoll(nx());
    else if (a == "--seed") seed = std::stoull(nx());
    else if (a == "--check") check = std::stoi(nx());
    else if (a == "--header") header = true;
    else if (a == "--init") init_mode = nx();
    else if (a == "--pin") pin = std::stoi(nx());  // Windows: run on this one logical CPU
    else fail("unknown flag " + a);
  }
  if (algo == "naive") init_mode = "zero";  // first fit from colour 0
#ifdef _WIN32
  if (pin >= 0) {
    SetProcessAffinityMask(GetCurrentProcess(), (DWORD_PTR)1 << pin);
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
  }
#endif
  if (header) std::printf("%s\n", HEADER);
  if (graph.empty()) return 0;

  Graph U;
  std::string gname = graph;
  if (graph.rfind("rmat:", 0) == 0) {  // rmat:scale:m
    int sc = std::stoi(graph.substr(5));
    long long m = std::stoll(graph.substr(graph.find(':', 5) + 1));
    U = gen_rmat(sc, m, seed);
  } else {
    U = load_tsv(graph);
    size_t sl = gname.find_last_of('/');
    if (sl != std::string::npos) gname = gname.substr(sl + 1);
    if (gname.size() > 8 && gname.substr(gname.size() - 8) == "_adj.tsv") gname.resize(gname.size() - 8);
  }
  int32_t Delta = max_degree(U.n, U.edges);
  UpdateStream S(U, holdout, seed);
  std::vector<Edge> init = S.present_edges();
  std::fprintf(stderr, "[%s %s] n=%d m=%zu m0=%zu Delta=%d\n", gname.c_str(), algo.c_str(), U.n,
               U.edges.size(), init.size(), Delta);

  // run phases for a dynamic algorithm
  double setup_ms = 0;  // constructor time (allocating the empty structure)
  auto run = [&](auto& A, int levels) {
    // the graph is still empty, so any initial colouring is proper and no
    // structure depends on it: "zero" makes early insertions conflict
    if (init_mode == "zero") std::fill(A.col.begin(), A.col.end(), 0);
    auto t0 = Clock::now();
    for (auto& x : init) A.insert_edge(x.u, x.v);
    double load_s = secs(t0, Clock::now());
    int32_t col_load = count_colours(A.col);
    Stats s0 = stats(A);
#ifdef DC_CLASH_TIMER
    clash_print(gname + "," + algo + "," + std::to_string((algo == "bchn" || algo == "bchnfast") ? beta : 0) + "," + std::to_string(seed) + ",load");
    clash_stats().ticks.clear();
#endif
#ifdef DC_PROFILE
    prof() = Prof();
    int64_t h_ins = 0, h_del = 0;
#endif
    double upd_s = 0, ins_s = 0, del_s = 0;
    int64_t done = 0, n_ins = 0, n_del = 0;
    while (done < updates) {
      auto B = S.next(std::min<int64_t>(10000, updates - done), 0.5);
      if (B.empty()) break;
      // a chunk is all its deletions, then all its insertions
      size_t k = 0;
      while (k < B.size() && !B[k].ins) ++k;
      for (size_t j = k; j < B.size(); ++j)
        if (!B[j].ins) fail("chunk not ordered deletions-then-insertions");
      auto t1 = Clock::now();
#ifdef DC_PROFILE
      int64_t h0 = prof().hash_ops;
#endif
      for (size_t j = 0; j < k; ++j) A.delete_edge(B[j].u, B[j].v);
      auto t2 = Clock::now();
#ifdef DC_PROFILE
      int64_t h1 = prof().hash_ops;
#endif
      for (size_t j = k; j < B.size(); ++j) A.insert_edge(B[j].u, B[j].v);
      auto t3 = Clock::now();
#ifdef DC_PROFILE
      h_del += h1 - h0, h_ins += prof().hash_ops - h1;
#endif
      del_s += secs(t1, t2);
      ins_s += secs(t2, t3);
      upd_s += secs(t1, t3);
      n_del += (int64_t)k;
      n_ins += (int64_t)(B.size() - k);
      done += (int64_t)B.size();
    }
    Stats s1 = stats(A);
    std::string ck = "skipped";
    if (check >= 1) {
      std::vector<Edge> cur = S.present_edges();
      std::string r;
      if constexpr (std::is_same_v<std::decay_t<decltype(A)>, NaiveDyn>)
        r = check_proper(A.n, cur, A.col, A.Delta + 1);
      else if (check >= 2) r = A.check(cur);
      else r = check_proper(A.n, cur, A.col, A.Delta + 1);
      ck = r.empty() ? (check >= 2 ? "full_ok" : "proper_ok") : "FAIL:" + r;
      for (auto& ch : ck)
        if (ch == ',') ch = ';';
    }
    double d = done ? (double)done : 1.0;
    std::printf("%s,%s,%s,%d,%d,%zu,%zu,%d,%d,%.3f,%.3f,%.4f,%lld,%.3f,%.4f,%.4f,%.4f,%.3f,%lld,%d,%d,%.0f,%s,,,,%.3f,%lld,%.4f,%lld,%.4f\n",
                gname.c_str(), algo.c_str(), init_mode.c_str(), (algo == "bchn" || algo == "bchnfast") ? beta : 0, U.n, U.edges.size(), init.size(),
                Delta, levels, load_s, 1e6 * load_s / std::max<size_t>(1, init.size()),
                (double)s0.recolours / std::max<size_t>(1, init.size()),
                (long long)done, 1e6 * upd_s / d, (s1.recolours - s0.recolours) / d, (s1.a - s0.a) / d,
                (s1.b - s0.b) / d, (s1.c - s0.c) / d, (long long)s1.fallbacks, col_load,
                count_colours(A.col), peak_mb(), ck.c_str(), setup_ms, (long long)n_ins,
                1e6 * ins_s / std::max<int64_t>(1, n_ins), (long long)n_del,
                1e6 * del_s / std::max<int64_t>(1, n_del));
    std::fflush(stdout);
#ifdef DC_CLASH_TIMER
    clash_print(gname + "," + algo + "," + std::to_string((algo == "bchn" || algo == "bchnfast") ? beta : 0) + "," + std::to_string(seed) + ",updates");
#endif
#ifdef DC_PROFILE
    {  // PROF,graph,algo,beta,seed,ins_ns,del_ns, ns per insert for parts 0 1 2 5 6, ns per delete for 3 7 8,
       // clash sub-parts 11 12 14 (ns per insert), hash lookups per insert / delete, swaps per update, clashes
      double k = ticks_per_ns(), ni = std::max<int64_t>(1, n_ins), nd = std::max<int64_t>(1, n_del);
      auto& P = prof();
      std::fprintf(stderr, "PROF,%s,%s,%d,%llu,%.1f,%.1f", gname.c_str(), algo.c_str(), (algo == "bchn" || algo == "bchnfast") ? beta : 0,
                   (unsigned long long)seed, 1e9 * ins_s / ni, 1e9 * del_s / nd);
      for (int s : {0, 1, 2, 5, 6}) std::fprintf(stderr, ",%.2f", P.t[s] / k / ni);
      for (int s : {3, 7, 8}) std::fprintf(stderr, ",%.2f", P.t[s] / k / nd);
      for (int s : {11, 12, 14}) std::fprintf(stderr, ",%.3f", P.t[s] / k / ni);
      std::fprintf(stderr, ",%.2f,%.2f,%.3f,%lld\n", h_ins / ni, h_del / nd, P.c[13] / (ni + nd), (long long)P.c[1]);
    }
#endif
  };

  if (algo == "g1") {
    auto tc = Clock::now();
    G1 A(U.n, Delta, seed, init.size());
    setup_ms = 1e3 * secs(tc, Clock::now());
    run(A, A.L + 1);
  } else if (algo == "bchn") {
    auto tc = Clock::now();
    BCHN A(U.n, Delta, beta, seed, init.size());
    setup_ms = 1e3 * secs(tc, Clock::now());
    run(A, A.H);
    auto h = A.level_histogram();
    std::fprintf(stderr, "  level histogram:");
    for (auto x : h) std::fprintf(stderr, " %lld", (long long)x);
    std::fprintf(stderr, "\n");
  } else if (algo == "g1fast") {
    auto tc = Clock::now();
    G1Fast A(U.n, Delta, seed, init.size());
    setup_ms = 1e3 * secs(tc, Clock::now());
    run(A, A.L + 1);
  } else if (algo == "bchnfast") {
    auto tc = Clock::now();
    BCHNFast A(U.n, Delta, beta, seed, init.size());
    setup_ms = 1e3 * secs(tc, Clock::now());
    run(A, A.H);
    std::fprintf(stderr, "  one-level mode: %s\n", A.flat ? "yes" : "no");
  } else if (algo == "naive") {
    auto tc = Clock::now();
    NaiveDyn A(U.n, Delta, init.size());
    setup_ms = 1e3 * secs(tc, Clock::now());
    run(A, 1);
  } else if (algo == "static") {
    // colour the graph as it stands after the update stream, from scratch
    int64_t done = 0;
    while (done < updates) {
      auto B = S.next(std::min<int64_t>(10000, updates - done), 0.5);
      if (B.empty()) break;
      done += (int64_t)B.size();
    }
    std::vector<Edge> cur = S.present_edges();
    auto t0 = Clock::now();
    CSR g = build_csr(U.n, cur);
    auto t1 = Clock::now();
    auto col = static_greedy(U.n, g);
    auto t2 = Clock::now();
    std::string ck = check_proper(U.n, cur, col, Delta + 1).empty() ? "proper_ok" : "FAIL";
    std::printf("%s,static,-,0,%d,%zu,%zu,%d,1,,,,%lld,,,,,,,,%d,%.0f,%s,%.4f,%.4f,%d,,,,,\n", gname.c_str(), U.n,
                U.edges.size(), init.size(), Delta, (long long)done, count_colours(col), peak_mb(),
                ck.c_str(), secs(t0, t1), secs(t1, t2), count_colours(col));
  } else
    fail("unknown --algo " + algo);
  return 0;
}
