// adversary_bench.cpp - update streams built to make naive's clash fixes expensive.
//
//   ./adversary_bench --algo naive|g1|bchn [--beta 25] --graph hubs|<file_adj.tsv>
//                     [--hubs 50] [--leaves 40000] [--bg-n 1000000] [--bg-m 1500000]
//                     [--toggles 100000] [--seed 1] [--pin 2] [--header]
//
// Graph:
//   hubs   : a sparse random background graph (bg-n vertices, bg-m edges) plus --hubs
//            hub vertices, each joined to --leaves random background vertices.
//            Hubs get the largest ids.
//   <file> : a real graph; the hubs are its --hubs highest-degree vertices.
// Stream: all graph edges are inserted in random order ("build"), then --toggles times:
//   insert an edge (H, x) and delete it again, where H is a hub and x is a vertex with
//   a smaller id than H, not adjacent to H, that has the SAME colour as H in naive's
//   colouring at that moment. Naive then has to recolour H, which means looking at all
//   of H's neighbours. The stream is worked out in advance by running naive on it
//   (naive is not random, so this is exact); it does not depend on the random choices
//   of G1 or BCHN, i.e. it is an "oblivious" stream, the setting their guarantees cover.
// Delta = max degree of the graph + 1 (a toggle adds one edge at a time).
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif
#include <chrono>
#include "baselines.hpp"
#include "bchn.hpp"
#include "g1.hpp"

using namespace dc;
using Clock = std::chrono::steady_clock;
static double secs(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double>(b - a).count(); }
static double peak_mb() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS pmc;
  GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
  return pmc.PeakWorkingSetSize / (1024.0 * 1024.0);
#else
  return 0;
#endif
}

struct Op {
  bool ins;
  int32_t u, v;
};

int main(int argc, char** argv) {
  std::string graph = "hubs", algo = "naive";
  int beta = 25, hubs = 50, leaves = 40000, pin = -1;
  int32_t bg_n = 1000000;
  int64_t bg_m = 1500000, toggles = 100000;
  uint64_t seed = 1;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto nx = [&]() { return std::string(i + 1 < argc ? argv[++i] : ""); };
    if (a == "--graph") graph = nx();
    else if (a == "--algo") algo = nx();
    else if (a == "--beta") beta = std::stoi(nx());
    else if (a == "--hubs") hubs = std::stoi(nx());
    else if (a == "--leaves") leaves = std::stoi(nx());
    else if (a == "--bg-n") bg_n = std::stoi(nx());
    else if (a == "--bg-m") bg_m = std::stoll(nx());
    else if (a == "--toggles") toggles = std::stoll(nx());
    else if (a == "--seed") seed = std::stoull(nx());
    else if (a == "--pin") pin = std::stoi(nx());
    else if (a == "--header") {
      std::printf(
          "graph,algo,beta,seed,n,m,Delta,hubs,toggles,targeted,build_s,upd_s,total_s,us_per_update,"
          "upd_recolours,naive_scan_total,naive_max_scan,colours,peak_mb,check\n");
      return 0;
    } else fail("unknown flag " + a);
  }
#ifdef _WIN32
  if (pin >= 0) {
    SetProcessAffinityMask(GetCurrentProcess(), (DWORD_PTR)1 << pin);
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
  }
#endif
  // ---------------------------------------------------------- graph
  Graph G;
  std::vector<int32_t> hub;
  std::string gname;
  if (graph == "hubs") {
    G = gen_er(bg_n, bg_m, seed);
    G.n = bg_n + hubs;
    Rng r(seed * 7 + 3);
    for (int h = 0; h < hubs; ++h) {
      int32_t H = bg_n + h;
      hub.push_back(H);
      for (int k = 0; k < leaves; ++k) G.edges.push_back({(int32_t)r.below(bg_n), H});
    }
    normalize(G);  // removes repeated picks
    gname = "hubgraph";
  } else {
    G = load_tsv(graph);
    std::vector<int32_t> d(G.n, 0), id(G.n);
    for (auto& e : G.edges) ++d[e.u], ++d[e.v];
    std::iota(id.begin(), id.end(), 0);
    std::partial_sort(id.begin(), id.begin() + hubs, id.end(), [&](int32_t a, int32_t b) { return d[a] > d[b]; });
    hub.assign(id.begin(), id.begin() + hubs);
    gname = graph.substr(graph.find_last_of("/\\") + 1);
    if (gname.size() > 8 && gname.substr(gname.size() - 8) == "_adj.tsv") gname.resize(gname.size() - 8);
  }
  int32_t n = G.n, Delta = max_degree(n, G.edges) + 1;
  std::vector<Edge> order = G.edges;
  {
    std::mt19937_64 mt(seed);
    std::shuffle(order.begin(), order.end(), mt);
  }

  // ---------------------------------------------------------- stream (by running naive)
  std::vector<Op> ops;
  int64_t targeted = 0;
  {
    NaiveDyn sim(n, Delta, order.size());
    for (auto& e : order) sim.insert_edge(e.u, e.v);
    std::vector<std::vector<int32_t>> bucket(Delta + 2);  // vertices by colour
    std::vector<int32_t> where(n);
    for (int32_t v = 0; v < n; ++v) where[v] = (int32_t)bucket[sim.col[v]].size(), bucket[sim.col[v]].push_back(v);
    auto move = [&](int32_t v, int32_t from, int32_t to) {
      auto& b = bucket[from];
      int32_t last = b.back();
      b[where[v]] = last, where[last] = where[v], b.pop_back();
      where[v] = (int32_t)bucket[to].size(), bucket[to].push_back(v);
    };
    Rng r(seed * 13 + 5);
    for (int64_t t = 0; t < toggles; ++t) {
      int32_t H = -1, x = -1;
      for (int k = 0; k < hubs && x < 0; ++k) {
        int32_t h = hub[(t + k) % hubs];
        auto& b = bucket[sim.col[h]];
        int tries = (int)std::min<size_t>(b.size(), 64);
        for (int j = 0; j < tries; ++j) {
          int32_t y = b.size() <= 64 ? b[j] : b[r.below((uint32_t)b.size())];
          if (y < h && !sim.pos.contains(pk(h, y))) {
            H = h, x = y;
            break;
          }
        }
      }
      if (x >= 0) ++targeted;
      else {  // no same-colour partner found: a plain toggle at a hub
        H = hub[t % hubs];
        do x = (int32_t)r.below((uint32_t)H); while (sim.pos.contains(pk(H, x)));
      }
      ops.push_back({true, x, H});
      ops.push_back({false, x, H});
      int32_t old = sim.col[H];
      sim.insert_edge(x, H);
      if (sim.col[H] != old) move(H, old, sim.col[H]);
      sim.delete_edge(x, H);
    }
  }
  std::fprintf(stderr, "[%s %s] n=%d m=%zu Delta=%d toggles=%lld targeted=%lld\n", gname.c_str(), algo.c_str(), n,
               G.edges.size(), Delta, (long long)toggles, (long long)targeted);

  // ---------------------------------------------------------- timed run
  // build, then the toggles; returns {build_s, update_s}; rec = recolour counter of A
  // Reuse exactly the same precomputed stream for each original implementation.
  for (int method = 0; method < 4; ++method) {
  algo = method == 0 ? "naive" : method == 1 ? "g1" : "bchn";
  beta = method == 2 ? 2 : 25;
  double t[2] = {0, 0};
  int64_t upd_recol = 0, scan = -1, max_scan = -1;
  int32_t colours = 0;
  std::string ck = "ok";
  auto run = [&](auto& A, const int64_t& rec) {
    auto t0 = Clock::now();
    for (auto& e : order) A.insert_edge(e.u, e.v);
    auto t1 = Clock::now();
    clash_stats().ticks.clear();  // exclude stream preparation and initial graph construction
    int64_t r0 = rec;
    for (auto& o : ops)
      if (o.ins) A.insert_edge(o.u, o.v);
      else A.delete_edge(o.u, o.v);
    auto t2 = Clock::now();
    t[0] = secs(t0, t1), t[1] = secs(t1, t2);
    clash_print(gname + "," + algo + "," + std::to_string(algo == "bchn" ? beta : 0) + "," + std::to_string(seed) + ",updates");
    upd_recol = rec - r0;
    colours = count_colours(A.col);
    std::string s = check_proper(n, G.edges, A.col, Delta + 1);
    if (!s.empty()) ck = "FAIL:" + s;
  };
  if (algo == "naive") {
    NaiveDyn A(n, Delta, order.size());
    int64_t s0 = 0;
    run(A, A.recolors);
    (void)s0;
    scan = A.scanned, max_scan = A.max_scan;
  } else if (algo == "g1") {
    G1 A(n, Delta, seed, order.size());
    run(A, A.recolors);
    std::string s = A.check(G.edges);
    if (ck == "ok" && !s.empty()) ck = "FAIL:" + s;
  } else if (algo == "bchn") {
    BCHN A(n, Delta, beta, seed, order.size());
    run(A, A.recolor_calls);
    std::string s = A.check(G.edges);
    if (ck == "ok" && !s.empty()) ck = "FAIL:" + s;
  } else fail("unknown --algo " + algo);
  for (auto& ch : ck)
    if (ch == ',') ch = ';';
  std::printf("%s,%s,%d,%llu,%d,%zu,%d,%d,%lld,%lld,%.3f,%.3f,%.3f,%.4f,%lld,%lld,%lld,%d,%.0f,%s\n",
              gname.c_str(), algo.c_str(), algo == "bchn" ? beta : 0, (unsigned long long)seed, n, G.edges.size(),
              Delta, hubs, (long long)toggles, (long long)targeted, t[0], t[1], t[0] + t[1], 1e6 * t[1] / std::max<size_t>(1, ops.size()),
              (long long)upd_recol, (long long)scan, (long long)max_scan, colours, peak_mb(), ck.c_str());
  }
  return 0;
}
