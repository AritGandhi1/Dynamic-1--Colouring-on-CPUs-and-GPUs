// fastmap.hpp - FastMap: the same flat hash map as FlatMap (common.hpp), but
// erase is O(1): the slot is marked as a "tombstone" instead of shifting later
// entries back. Tombstones are skipped by lookups, reused by inserts, and
// thrown away when the table is rebuilt (rebuild happens when live entries +
// tombstones pass 70% of the slots; the table only doubles when live entries
// alone pass 45%). It starts at most 45% full for the size hint, so a table
// that keeps about the same number of live entries is rebuilt in place now and
// then and never doubles in the middle of a run.
// Also: callers can keep the slot index from find() and update or erase that
// slot directly, so "look up, then change" is one probe instead of two.
// -DDC_FAST_LOAD=35 starts it 35% full (rebuild at 60%) instead; test only.
#pragma once
#include "common.hpp"
#ifndef DC_FAST_LOAD
#define DC_FAST_LOAD 45
#endif

namespace dc {

struct FastMap {
  static constexpr uint64_t EMPTY = ~0ULL, TOMB = ~1ULL;  // pk() keys never take these values
  static constexpr size_t NPOS = ~(size_t)0;
  std::vector<uint64_t> k;
  std::vector<int32_t> v;
  uint64_t mask = 0;
  size_t sz = 0, tomb = 0;
  int64_t rebuilds = 0;
  explicit FastMap(size_t cap = 16) { init(cap); }
  void init(size_t cap) {
    size_t c = 16;
    while (c * DC_FAST_LOAD < cap * 100) c <<= 1;  // load <= 0.45
    k.assign(c, EMPTY);
    v.assign(c, 0);
    mask = c - 1;
    sz = tomb = 0;
  }
  size_t size() const { return sz; }
  // slot of key, or NPOS
  size_t find(uint64_t key) const {
    HASH_OP
    size_t i = mix64(key) & mask;
    for (;;) {
      uint64_t x = k[i];
      if (x == key) return i;
      if (x == EMPTY) return NPOS;
      i = (i + 1) & mask;
    }
  }
  int32_t get(uint64_t key) const {
    size_t i = find(key);
    return i == NPOS ? 0 : v[i];
  }
  bool contains(uint64_t key) const { return find(key) != NPOS; }
  void rebuild() {
    ++rebuilds;
    size_t c = mask + 1;
    if ((sz + 1) * 100 > c * DC_FAST_LOAD) c <<= 1;
    std::vector<uint64_t> ok;
    std::vector<int32_t> ov;
    ok.swap(k);
    ov.swap(v);
    k.assign(c, EMPTY);
    v.assign(c, 0);
    mask = c - 1;
    tomb = 0;
    for (size_t i = 0; i < ok.size(); ++i)
      if (ok[i] < TOMB) {
        size_t j = mix64(ok[i]) & mask;
        while (k[j] != EMPTY) j = (j + 1) & mask;
        k[j] = ok[i];
        v[j] = ov[i];
      }
  }
  // slot of key; inserts it with value 0 if missing (may rebuild first)
  size_t find_or_insert(uint64_t key) {
    if ((sz + tomb + 1) * 100 > (mask + 1) * (DC_FAST_LOAD + 25)) rebuild();
    HASH_OP
    size_t i = mix64(key) & mask, t = NPOS;
    for (;;) {
      uint64_t x = k[i];
      if (x == key) return i;
      if (x == EMPTY) break;
      if (x == TOMB && t == NPOS) t = i;
      i = (i + 1) & mask;
    }
    if (t != NPOS) i = t, --tomb;
    k[i] = key;
    v[i] = 0;
    ++sz;
    return i;
  }
  void set(uint64_t key, int32_t val) { v[find_or_insert(key)] = val; }
  // key must be present; never rebuilds, so saved slot indices stay valid
  void set_existing(uint64_t key, int32_t val) { v[find(key)] = val; }
  void erase_at(size_t i) {
#ifndef FM_SHIFT
    k[i] = TOMB;
    --sz;
    ++tomb;
#else  // -DFM_SHIFT: FlatMap's backward shift instead (for comparison only)
    size_t j = i;
    for (;;) {
      j = (j + 1) & mask;
      if (k[j] == EMPTY) break;
      size_t h = mix64(k[j]) & mask;
      bool keep = (i <= j) ? (h > i && h <= j) : (h > i || h <= j);
      if (keep) continue;
      k[i] = k[j];
      v[i] = v[j];
      i = j;
    }
    k[i] = EMPTY;
    --sz;
#endif
  }
  void erase(uint64_t key) {
    size_t i = find(key);
    if (i != NPOS) erase_at(i);
  }
  // counter update; the entry disappears when it reaches 0 (one probe)
  void add(uint64_t key, int32_t d) {
    size_t i = find_or_insert(key);
    if ((v[i] += d) == 0) erase_at(i);
  }
  template <class F>
  void for_each(F f) const {
    for (size_t i = 0; i < k.size(); ++i)
      if (k[i] < TOMB) f(k[i], v[i]);
  }
};

}  // namespace dc
