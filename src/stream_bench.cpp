// stream_bench.cpp - naive / G1 / BCHN on a REAL timestamped edge stream.
//
//   ./stream_bench --file data/temporal/sx-superuser.txt --algo g1|bchn|naive
//                  [--window-days 30] [--beta 25] [--seed 1] [--pin 2] [--header]
//
// Input: SNAP temporal file, lines "u v t" (t in seconds), in any order.
// Stream (built before timing, not timed):
//   - events are sorted by time; self-loops dropped; direction ignored.
//   - an edge is present while it was used in the last W days ("sliding window").
//   - time goes day by day. At the start of each day, every edge whose last use
//     is more than W days old is deleted. Then that day's events are applied:
//     an event on an absent edge inserts it, an event on a present edge only
//     refreshes its last-use time.
//   - Delta = the largest degree the window graph ever reaches (fixed upper bound,
//     as both papers assume).
// Timing: each day's deletions are one timed group, its insertions another.
// Output: one CSV line.
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif
#include <chrono>
#include <queue>
#include <unordered_map>
#include "baselines.hpp"
#include "bchn.hpp"
#include "g1.hpp"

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
  return 0;
#endif
}

struct Run {  // a group of same-type operations, timed together
  bool ins;
  size_t lo, hi;
};

struct Stream {
  int32_t n = 0, Delta = 0;
  size_t max_present = 0, n_ins = 0, n_del = 0, events = 0, days = 0;
  std::vector<Edge> ops;
  std::vector<Run> runs;
  std::vector<Edge> final_edges;
};

static Stream build_stream(const std::string& path, int64_t window_s) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) fail("cannot open " + path);
  struct Ev { int64_t t; int32_t u, v; };
  std::vector<Ev> ev;
  std::unordered_map<int64_t, int32_t> id;
  long long a, b, t;
  auto vid = [&](long long x) {
    auto it = id.find(x);
    if (it != id.end()) return it->second;
    int32_t k = (int32_t)id.size();
    id.emplace(x, k);
    return k;
  };
  while (std::fscanf(f, "%lld %lld %lld", &a, &b, &t) == 3) {
    if (a == b) continue;
    int32_t u = vid(a), v = vid(b);
    if (u > v) std::swap(u, v);
    ev.push_back({t, u, v});
  }
  std::fclose(f);
  std::stable_sort(ev.begin(), ev.end(), [](const Ev& x, const Ev& y) { return x.t < y.t; });

  Stream S;
  S.n = (int32_t)id.size();
  S.events = ev.size();
  const int64_t DAY = 86400;
  std::unordered_map<uint64_t, int64_t> last;  // present edge -> last use time
  last.reserve(ev.size());
  using HE = std::pair<int64_t, uint64_t>;  // (expiry time, edge)
  std::priority_queue<HE, std::vector<HE>, std::greater<HE>> heap;
  std::vector<int32_t> deg(S.n, 0);
  size_t i = 0;
  while (i < ev.size()) {
    int64_t day = ev[i].t >= 0 ? ev[i].t / DAY : -((-ev[i].t + DAY - 1) / DAY);
    int64_t T = day * DAY;  // start of this day
    ++S.days;
    // 1. deletions: edges unused for more than the window
    size_t lo = S.ops.size();
    while (!heap.empty() && heap.top().first < T) {
      auto [ex, key] = heap.top();
      heap.pop();
      auto it = last.find(key);
      if (it == last.end() || it->second + window_s != ex) continue;  // refreshed later
      int32_t u = (int32_t)(key >> 32), v = (int32_t)(key & 0xffffffffu);
      S.ops.push_back({u, v});
      --deg[u], --deg[v];
      last.erase(it);
      ++S.n_del;
    }
    if (S.ops.size() > lo) S.runs.push_back({false, lo, S.ops.size()});
    // 2. this day's events
    lo = S.ops.size();
    for (; i < ev.size() && ev[i].t < T + DAY; ++i) {
      uint64_t key = pk(ev[i].u, ev[i].v);
      auto it = last.find(key);
      if (it == last.end()) {
        last.emplace(key, ev[i].t);
        S.ops.push_back({ev[i].u, ev[i].v});
        ++S.n_ins;
        S.Delta = std::max({S.Delta, ++deg[ev[i].u], ++deg[ev[i].v]});
      } else {
        it->second = ev[i].t;
      }
      heap.push({ev[i].t + window_s, key});
    }
    if (S.ops.size() > lo) S.runs.push_back({true, lo, S.ops.size()});
    S.max_present = std::max(S.max_present, last.size());
  }
  for (auto& [key, tt] : last) S.final_edges.push_back({(int32_t)(key >> 32), (int32_t)(key & 0xffffffffu)});
  return S;
}

static const char* HEADER =
    "graph,window_days,algo,beta,seed,n,events,days,max_edges,final_edges,Delta,levels,n_ins,n_del,"
    "ins_us,del_us,total_s,setup_ms,recolours_per_ins,naive_scan_per_ins,naive_max_scan,colours,peak_mb,check";

int main(int argc, char** argv) {
  std::string file, algo = "g1";
  int beta = 25, pin = -1;
  double window_days = 30;
  uint64_t seed = 1;
  bool header = false, smaller = false;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto nx = [&]() { return std::string(i + 1 < argc ? argv[++i] : ""); };
    if (a == "--file") file = nx();
    else if (a == "--algo") algo = nx();
    else if (a == "--beta") beta = std::stoi(nx());
    else if (a == "--window-days") window_days = std::stod(nx());
    else if (a == "--seed") seed = std::stoull(nx());
    else if (a == "--pin") pin = std::stoi(nx());
    else if (a == "--header") header = true;
    else if (a == "--naive-smaller-id") smaller = true;
    else fail("unknown flag " + a);
  }
#ifdef _WIN32
  if (pin >= 0) {
    SetProcessAffinityMask(GetCurrentProcess(), (DWORD_PTR)1 << pin);
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
  }
#endif
  if (header) std::printf("%s\n", HEADER);
  if (file.empty()) return 0;
  std::string gname = file.substr(file.find_last_of("/\\") + 1);
  if (gname.size() > 4 && gname.substr(gname.size() - 4) == ".txt") gname.resize(gname.size() - 4);

  Stream S = build_stream(file, (int64_t)(window_days * 86400));
  std::fprintf(stderr, "[%s w=%g %s] n=%d events=%zu days=%zu ins=%zu del=%zu max_edges=%zu Delta=%d\n",
               gname.c_str(), window_days, algo.c_str(), S.n, S.events, S.days, S.n_ins, S.n_del,
               S.max_present, S.Delta);

  auto run = [&](auto& A, double setup_ms, int levels, double extra_per_ins, long long max_scan_fn) {
    double ins_s = 0, del_s = 0;
    for (auto& r : S.runs) {
      auto t0 = Clock::now();
      if (r.ins)
        for (size_t j = r.lo; j < r.hi; ++j) A.insert_edge(S.ops[j].u, S.ops[j].v);
      else
        for (size_t j = r.lo; j < r.hi; ++j) A.delete_edge(S.ops[j].u, S.ops[j].v);
      double d = secs(t0, Clock::now());
      (r.ins ? ins_s : del_s) += d;
    }
    (void)extra_per_ins;
    (void)max_scan_fn;
    return std::make_pair(ins_s, del_s);
  };
  auto out = [&](const char* name, int levels, double setup_ms, std::pair<double, double> t, int64_t recol,
                 double scan, long long max_scan, const std::vector<int32_t>& col, const std::string& ck) {
    double ni = std::max<size_t>(1, S.n_ins), nd = std::max<size_t>(1, S.n_del);
    std::printf("%s,%g,%s,%d,%llu,%d,%zu,%zu,%zu,%zu,%d,%d,%zu,%zu,%.4f,%.4f,%.3f,%.2f,%.5f,%s,%s,%d,%.0f,%s\n",
                gname.c_str(), window_days, name, algo == "bchn" ? beta : 0, (unsigned long long)seed, S.n,
                S.events, S.days, S.max_present, S.final_edges.size(), S.Delta, levels, S.n_ins, S.n_del,
                1e6 * t.first / ni, 1e6 * t.second / nd, t.first + t.second, setup_ms, recol / ni,
                scan < 0 ? "" : std::to_string(scan).c_str(), max_scan < 0 ? "" : std::to_string(max_scan).c_str(),
                count_colours(col), peak_mb(), ck.c_str());
#ifdef DC_CLASH_TIMER
    char wb[32];
    std::snprintf(wb, sizeof wb, "%g", window_days);
    clash_print(gname + "-" + wb + "d," + name + "," + std::to_string(algo == "bchn" ? beta : 0) + "," +
                std::to_string(seed) + ",stream");
#endif
  };
  auto verdict = [](const std::string& r) {
    std::string ck = r.empty() ? "full_ok" : "FAIL:" + r;
    for (auto& ch : ck)
      if (ch == ',') ch = ';';
    return ck;
  };

  if (algo == "g1") {
    auto tc = Clock::now();
    G1 A(S.n, S.Delta, seed, S.max_present);
    double sm = 1e3 * secs(tc, Clock::now());
    auto t = run(A, sm, 0, 0, 0);
    out("g1", A.L + 1, sm, t, A.recolors, -1, -1, A.col, verdict(A.check(S.final_edges)));
  } else if (algo == "bchn") {
    auto tc = Clock::now();
    BCHN A(S.n, S.Delta, beta, seed, S.max_present);
    double sm = 1e3 * secs(tc, Clock::now());
    auto t = run(A, sm, 0, 0, 0);
    out("bchn", A.H, sm, t, A.recolor_steps, -1, -1, A.col, verdict(A.check(S.final_edges)));
  } else if (algo == "naive") {
    auto tc = Clock::now();
    NaiveDyn A(S.n, S.Delta, S.max_present);
    A.pick_smaller_id = smaller;
    double sm = 1e3 * secs(tc, Clock::now());
    auto t = run(A, sm, 0, 0, 0);
    out(smaller ? "naive_smallid" : "naive", 1, sm, t, A.recolors, (double)A.scanned / std::max<size_t>(1, S.n_ins), A.max_scan, A.col,
        verdict(check_proper(A.n, S.final_edges, A.col, A.Delta + 1)));
  } else
    fail("unknown --algo " + algo);
  return 0;
}
