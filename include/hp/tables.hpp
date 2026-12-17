// include/hp/tables.hpp -- the six hand-written tables compared in the study.
// Common interface: insert(k,v)->bool(new), find(k)->const Val*, erase(k)->bool, size(), slots(),
// for_each(f), check_invariants()->nullptr|message, public counter `rebuilds`.
// No growth: capacity is fixed at construction (load factor is controlled by the harness).
// Probe unit (HP_PROBE): chaining=node, LP/RobinHood=slot, Swiss=16-slot group, cuckoo=bucket.
#pragma once
#include "hp/common.hpp"
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>
#if (defined(__SSE2__) || defined(_M_X64)) && !defined(HP_SWISS_SCALAR)
#include <emmintrin.h>
#define HP_SWISS_SIMD 1
#endif
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

namespace hp {
namespace detail {
inline std::size_t pow2_at_least(std::size_t n, std::size_t lo) {
  std::size_t c = lo;
  while (c < n) c <<= 1;
  return c;
}
inline unsigned ctz32(std::uint32_t x) {
#if defined(_MSC_VER) && !defined(__clang__)
  unsigned long r;
  _BitScanForward(&r, x);
  return static_cast<unsigned>(r);
#else
  return static_cast<unsigned>(__builtin_ctz(x));
#endif
}
}  // namespace detail

// ---------------------------------------------------------------- 1. Separate chaining
// Buckets = slots; one heap node per element, inserted at the list head. No resize.
template <class K, class H = HashOf<K>>
class ChainingTable {
  struct Node { K key; Val val; Node* next; };
  std::unique_ptr<Node*[]> b_;
  std::size_t mask_, n_ = 0;
  H hash_{};
 public:
  static constexpr const char* kName = "chaining";
  std::uint64_t rebuilds = 0;
  explicit ChainingTable(std::size_t slots)
      : mask_(detail::pow2_at_least(slots, 16) - 1) { b_.reset(new Node*[mask_ + 1]()); }
  ChainingTable(const ChainingTable&) = delete;
  ChainingTable& operator=(const ChainingTable&) = delete;
  ~ChainingTable() {
    if (!b_) return;
    for (std::size_t i = 0; i <= mask_; ++i)
      for (Node* p = b_[i]; p;) { Node* nx = p->next; delete p; p = nx; }
  }
  std::size_t size() const { return n_; }
  std::size_t slots() const { return mask_ + 1; }
  bool insert(const K& k, Val v) {
    Node** head = &b_[hash_(k) & mask_];
    for (Node* p = *head; p; p = p->next) {
      HP_PROBE(1);
      if (p->key == k) { p->val = v; return false; }
    }
    *head = new Node{k, v, *head};
    ++n_;
    return true;
  }
  const Val* find(const K& k) const {
    for (Node* p = b_[hash_(k) & mask_]; p; p = p->next) {
      HP_PROBE(1);
      if (p->key == k) return &p->val;
    }
    return nullptr;
  }
  bool erase(const K& k) {
    Node** pp = &b_[hash_(k) & mask_];
    while (*pp) {
      HP_PROBE(1);
      if ((*pp)->key == k) { Node* d = *pp; *pp = d->next; delete d; --n_; return true; }
      pp = &(*pp)->next;
    }
    return false;
  }
  template <class F> void for_each(F&& f) const {
    for (std::size_t i = 0; i <= mask_; ++i)
      for (Node* p = b_[i]; p; p = p->next) f(p->key, p->val);
  }
  const char* check_invariants() const {
    std::size_t cnt = 0;
    for (std::size_t i = 0; i <= mask_; ++i)
      for (Node* p = b_[i]; p; p = p->next) {
        if ((hash_(p->key) & mask_) != i) return "node in wrong bucket";
        ++cnt;
      }
    return cnt == n_ ? nullptr : "size mismatch";
  }
};

// ---------------------------------------------------------------- 2+3. Linear probing
// Backshift=false: deletion leaves tombstones; when full+tombstones reach 15/16 of the slots the
//   table is rebuilt in place at the same capacity (counted in `rebuilds`).
// Backshift=true: deletion shifts the following cluster back (no tombstones). Ideal positions are
//   recomputed by hashing (nothing but key+value+1 control byte is stored per slot).
template <class K, bool Backshift, class H = HashOf<K>>
class LinearProbingTable {
  struct Slot { K key; Val val; };
  static constexpr std::uint8_t kE = 0, kF = 1, kT = 2;
  std::unique_ptr<std::uint8_t[]> c_;
  std::unique_ptr<Slot[]> s_;
  std::size_t cap_, mask_, limit_, n_ = 0, used_ = 0;  // used_ = full + tombstones
  H hash_{};
  void alloc() { c_.reset(new std::uint8_t[cap_]()); s_.reset(new Slot[cap_]()); }
  void rebuild() {
    ++rebuilds;
    auto oc = std::move(c_);
    auto os = std::move(s_);
    alloc();
    used_ = 0;
    for (std::size_t j = 0; j < cap_; ++j) {
      if (oc[j] != kF) continue;
      std::size_t i = hash_(os[j].key) & mask_;
      while (c_[i] != kE) i = (i + 1) & mask_;
      s_[i].key = std::move(os[j].key);
      s_[i].val = os[j].val;
      c_[i] = kF;
      ++used_;
    }
  }
  std::size_t locate(const K& k) const {  // slot index or cap_ if absent
    std::size_t i = hash_(k) & mask_;
    for (;;) {
      HP_PROBE(1);
      std::uint8_t c = c_[i];
      if (c == kE) return cap_;
      if (c == kF && s_[i].key == k) return i;
      i = (i + 1) & mask_;
    }
  }
 public:
  static constexpr const char* kName = Backshift ? "lp_backshift" : "lp_tombstone";
  std::uint64_t rebuilds = 0;
  explicit LinearProbingTable(std::size_t slots)
      : cap_(detail::pow2_at_least(slots, 16)), mask_(cap_ - 1),
        limit_(Backshift ? cap_ - 1 : cap_ - cap_ / 16) { alloc(); }
  LinearProbingTable(const LinearProbingTable&) = delete;
  LinearProbingTable& operator=(const LinearProbingTable&) = delete;
  std::size_t size() const { return n_; }
  std::size_t slots() const { return cap_; }
  bool insert(const K& k, Val v) {
    std::size_t i = hash_(k) & mask_, tomb = cap_;
    for (;;) {
      HP_PROBE(1);
      std::uint8_t c = c_[i];
      if (c == kF) { if (s_[i].key == k) { s_[i].val = v; return false; } }
      else if (c == kT) { if (tomb == cap_) tomb = i; }
      else break;
      i = (i + 1) & mask_;
    }
    if (tomb != cap_) {
      i = tomb;  // reuse tombstone: `used_` unchanged
    } else {
      if (used_ >= limit_) {
        if (n_ >= limit_) throw std::runtime_error("linear probing: table full");
        rebuild();
        return insert(k, v);
      }
      ++used_;
    }
    s_[i].key = k; s_[i].val = v; c_[i] = kF; ++n_;
    return true;
  }
  const Val* find(const K& k) const {
    std::size_t i = locate(k);
    return i == cap_ ? nullptr : &s_[i].val;
  }
  bool erase(const K& k) {
    std::size_t i = locate(k);
    if (i == cap_) return false;
    --n_;
    if constexpr (!Backshift) {
      c_[i] = kT;
      s_[i].key = K{};
    } else {
      std::size_t hole = i, j = i;
      for (;;) {
        j = (j + 1) & mask_;
        HP_PROBE(1);
        if (c_[j] != kF) break;
        std::size_t ideal = hash_(s_[j].key) & mask_;
        bool stays = hole <= j ? (hole < ideal && ideal <= j) : (hole < ideal || ideal <= j);
        if (stays) continue;
        s_[hole].key = std::move(s_[j].key);
        s_[hole].val = s_[j].val;
        hole = j;
      }
      c_[hole] = kE;
      s_[hole].key = K{};
      --used_;
    }
    return true;
  }
  template <class F> void for_each(F&& f) const {
    for (std::size_t i = 0; i < cap_; ++i) if (c_[i] == kF) f(s_[i].key, s_[i].val);
  }
  const char* check_invariants() const {
    std::size_t full = 0, tomb = 0;
    for (std::size_t i = 0; i < cap_; ++i) {
      if (c_[i] == kF) {
        ++full;
        for (std::size_t j = hash_(s_[i].key) & mask_; j != i; j = (j + 1) & mask_)
          if (c_[j] == kE) return "empty slot between ideal and actual position";
      } else if (c_[i] == kT) ++tomb;
    }
    if (full != n_) return "size mismatch";
    if (full + tomb != used_) return "used_ mismatch";
    if (Backshift && tomb) return "tombstone in backshift table";
    if (used_ >= cap_) return "no empty slot";
    return nullptr;
  }
};
template <class K, class H = HashOf<K>> using LPTombstoneTable = LinearProbingTable<K, false, H>;
template <class K, class H = HashOf<K>> using LPBackshiftTable = LinearProbingTable<K, true, H>;

// ---------------------------------------------------------------- 4. Robin Hood
// One byte per slot: 0 = empty, otherwise probe-sequence-length + 1 (max 254, else throws).
// Deletion by backward shift (no hashing needed: moved entries just decrement their distance).
template <class K, class H = HashOf<K>>
class RobinHoodTable {
  struct Slot { K key; Val val; };
  std::unique_ptr<std::uint8_t[]> d_;
  std::unique_ptr<Slot[]> s_;
  std::size_t cap_, mask_, n_ = 0;
  H hash_{};
  std::size_t locate(const K& k) const {
    std::size_t i = hash_(k) & mask_;
    unsigned d = 1;
    for (;;) {
      HP_PROBE(1);
      unsigned c = d_[i];
      if (c < d) return cap_;
      if (c == d && s_[i].key == k) return i;
      i = (i + 1) & mask_;
      ++d;
    }
  }
 public:
  static constexpr const char* kName = "robin_hood";
  std::uint64_t rebuilds = 0;
  explicit RobinHoodTable(std::size_t slots)
      : cap_(detail::pow2_at_least(slots, 16)), mask_(cap_ - 1) {
    d_.reset(new std::uint8_t[cap_]());
    s_.reset(new Slot[cap_]());
  }
  RobinHoodTable(const RobinHoodTable&) = delete;
  RobinHoodTable& operator=(const RobinHoodTable&) = delete;
  std::size_t size() const { return n_; }
  std::size_t slots() const { return cap_; }
  bool insert(const K& k, Val v) {
    std::size_t i = hash_(k) & mask_;
    unsigned d = 1;
    for (;;) {  // phase 1: key present?
      HP_PROBE(1);
      unsigned c = d_[i];
      if (c < d) break;
      if (c == d && s_[i].key == k) { s_[i].val = v; return false; }
      i = (i + 1) & mask_;
      ++d;
    }
    if (n_ + 1 >= cap_) throw std::runtime_error("robin hood: table full");
    if (d > 254) throw std::runtime_error("robin hood: probe length overflow");
    K ck = k;
    Val cv = v;
    for (;;) {  // phase 2: insert, displacing richer entries
      unsigned c = d_[i];
      if (c == 0) {
        s_[i].key = std::move(ck); s_[i].val = cv; d_[i] = static_cast<std::uint8_t>(d); ++n_;
        return true;
      }
      if (c < d) {
        std::swap(ck, s_[i].key);
        std::swap(cv, s_[i].val);
        d_[i] = static_cast<std::uint8_t>(d);
        d = c;
      }
      i = (i + 1) & mask_;
      ++d;
      HP_PROBE(1);
      if (d > 254) throw std::runtime_error("robin hood: probe length overflow (table corrupted)");
    }
  }
  const Val* find(const K& k) const {
    std::size_t i = locate(k);
    return i == cap_ ? nullptr : &s_[i].val;
  }
  bool erase(const K& k) {
    std::size_t hole = locate(k);
    if (hole == cap_) return false;
    for (;;) {
      std::size_t nx = (hole + 1) & mask_;
      HP_PROBE(1);
      unsigned c = d_[nx];
      if (c <= 1) break;
      s_[hole].key = std::move(s_[nx].key);
      s_[hole].val = s_[nx].val;
      d_[hole] = static_cast<std::uint8_t>(c - 1);
      hole = nx;
    }
    d_[hole] = 0;
    s_[hole].key = K{};
    --n_;
    return true;
  }
  template <class F> void for_each(F&& f) const {
    for (std::size_t i = 0; i < cap_; ++i) if (d_[i]) f(s_[i].key, s_[i].val);
  }
  const char* check_invariants() const {
    std::size_t cnt = 0;
    for (std::size_t i = 0; i < cap_; ++i) {
      if (!d_[i]) continue;
      ++cnt;
      std::size_t ideal = hash_(s_[i].key) & mask_;
      if (((i - ideal) & mask_) + 1 != d_[i]) return "stored distance wrong";
      std::size_t nx = (i + 1) & mask_;
      if (d_[nx] > d_[i] + 1) return "robin hood ordering violated";
    }
    return cnt == n_ ? nullptr : "size mismatch";
  }
};

// ---------------------------------------------------------------- 5. Swiss-table-style
// Swiss-STYLE, not Abseil's code or exact layout: 16-slot groups aligned in a separate control-byte
// array (0x80 empty, 0xFE deleted, 0..127 = 7-bit hash h2), triangular probing over groups,
// SSE2 group match (scalar fallback; force with -DHP_SWISS_SCALAR), max load 7/8 incl. tombstones.
// A deleted slot becomes EMPTY if its group still has an empty slot (no probe can have passed it).
template <class K, class H = HashOf<K>>
class SwissTable {
  struct Slot { K key; Val val; };
  static constexpr std::uint8_t kEmpty = 0x80, kDeleted = 0xFE;
  std::unique_ptr<std::uint8_t[]> c_;
  std::unique_ptr<Slot[]> s_;
  std::size_t cap_, gmask_, limit_, n_ = 0, growth_left_;
  H hash_{};
  static std::uint32_t match(const std::uint8_t* g, std::uint8_t b) {
#ifdef HP_SWISS_SIMD
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(g));
    return static_cast<std::uint32_t>(_mm_movemask_epi8(_mm_cmpeq_epi8(v, _mm_set1_epi8(static_cast<char>(b)))));
#else
    std::uint32_t m = 0;
    for (int i = 0; i < 16; ++i) m |= static_cast<std::uint32_t>(g[i] == b) << i;
    return m;
#endif
  }
  static std::uint32_t match_free(const std::uint8_t* g) {  // empty or deleted = high bit set
#ifdef HP_SWISS_SIMD
    return static_cast<std::uint32_t>(_mm_movemask_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(g))));
#else
    std::uint32_t m = 0;
    for (int i = 0; i < 16; ++i) m |= static_cast<std::uint32_t>(g[i] >> 7) << i;
    return m;
#endif
  }
  void alloc() {
    c_.reset(new std::uint8_t[cap_]);
    std::fill(c_.get(), c_.get() + cap_, kEmpty);
    s_.reset(new Slot[cap_]());
  }
  std::size_t locate(const K& k, std::uint64_t h) const {
    std::uint8_t h2 = static_cast<std::uint8_t>(h & 0x7f);
    std::size_t g = (h >> 7) & gmask_, step = 0;
    for (;;) {
      HP_PROBE(1);
      const std::uint8_t* cg = &c_[g * 16];
      for (std::uint32_t m = match(cg, h2); m; m &= m - 1) {
        std::size_t i = g * 16 + detail::ctz32(m);
        if (s_[i].key == k) return i;
      }
      if (match(cg, kEmpty)) return cap_;
      ++step;
      g = (g + step) & gmask_;
    }
  }
  void rebuild() {
    ++rebuilds;
    auto oc = std::move(c_);
    auto os = std::move(s_);
    alloc();
    growth_left_ = limit_ - n_;
    for (std::size_t j = 0; j < cap_; ++j) {
      if (oc[j] & 0x80) continue;
      std::uint64_t h = hash_(os[j].key);
      std::size_t g = (h >> 7) & gmask_, step = 0;
      for (;;) {
        std::uint32_t m = match(&c_[g * 16], kEmpty);
        if (m) {
          std::size_t i = g * 16 + detail::ctz32(m);
          c_[i] = static_cast<std::uint8_t>(h & 0x7f);
          s_[i].key = std::move(os[j].key);
          s_[i].val = os[j].val;
          break;
        }
        ++step;
        g = (g + step) & gmask_;
      }
    }
  }
 public:
  static constexpr const char* kName = "swiss";
  std::uint64_t rebuilds = 0;
  explicit SwissTable(std::size_t slots)
      : cap_(detail::pow2_at_least(slots, 16)), gmask_(cap_ / 16 - 1),
        limit_(cap_ - cap_ / 8), growth_left_(limit_) { alloc(); }
  SwissTable(const SwissTable&) = delete;
  SwissTable& operator=(const SwissTable&) = delete;
  std::size_t size() const { return n_; }
  std::size_t slots() const { return cap_; }
  bool insert(const K& k, Val v) {
    std::uint64_t h = hash_(k);
    std::uint8_t h2 = static_cast<std::uint8_t>(h & 0x7f);
    std::size_t g = (h >> 7) & gmask_, step = 0, ins = cap_;
    for (;;) {
      HP_PROBE(1);
      const std::uint8_t* cg = &c_[g * 16];
      for (std::uint32_t m = match(cg, h2); m; m &= m - 1) {
        std::size_t i = g * 16 + detail::ctz32(m);
        if (s_[i].key == k) { s_[i].val = v; return false; }
      }
      if (ins == cap_) {
        std::uint32_t f = match_free(cg);
        if (f) ins = g * 16 + detail::ctz32(f);
      }
      if (match(cg, kEmpty)) break;
      ++step;
      g = (g + step) & gmask_;
    }
    if (c_[ins] == kEmpty) {
      if (growth_left_ == 0) {
        if (n_ >= limit_) throw std::runtime_error("swiss: table full (7/8 max load)");
        rebuild();
        return insert(k, v);
      }
      --growth_left_;
    }
    c_[ins] = h2; s_[ins].key = k; s_[ins].val = v; ++n_;
    return true;
  }
  const Val* find(const K& k) const {
    std::size_t i = locate(k, hash_(k));
    return i == cap_ ? nullptr : &s_[i].val;
  }
  bool erase(const K& k) {
    std::size_t i = locate(k, hash_(k));
    if (i == cap_) return false;
    if (match(&c_[(i / 16) * 16], kEmpty)) { c_[i] = kEmpty; ++growth_left_; }
    else c_[i] = kDeleted;
    s_[i].key = K{};
    --n_;
    return true;
  }
  template <class F> void for_each(F&& f) const {
    for (std::size_t i = 0; i < cap_; ++i) if (!(c_[i] & 0x80)) f(s_[i].key, s_[i].val);
  }
  const char* check_invariants() const {
    std::size_t full = 0, del = 0;
    for (std::size_t i = 0; i < cap_; ++i) {
      if (c_[i] == kDeleted) { ++del; continue; }
      if (c_[i] & 0x80) continue;
      ++full;
      std::uint64_t h = hash_(s_[i].key);
      if (c_[i] != (h & 0x7f)) return "h2 mismatch";
      if (locate(s_[i].key, h) != i) return "key not reachable";
    }
    if (full != n_) return "size mismatch";
    if (growth_left_ != limit_ - full - del) return "growth_left mismatch";
    return nullptr;
  }
};

// ---------------------------------------------------------------- 6. Cuckoo (bucketized, 2 choices)
// slots = buckets * B. Bucket 1 = hash & mask, bucket 2 = mix64(hash ^ seed) & mask.
// Insert: first free slot in bucket 1 then 2, else random-walk eviction (max_kicks). On failure the
// whole table is rebuilt at the same capacity with a new seed (`rebuilds`); throws after 64 seeds.
template <class K, std::size_t B = 4, class H = HashOf<K>>
class CuckooTable {
  static_assert(B >= 1 && B <= 8, "bucket size 1..8");
  struct Bucket { K key[B]; Val val[B]; };
  std::unique_ptr<Bucket[]> b_;
  std::unique_ptr<std::uint8_t[]> occ_;
  std::size_t nb_, mask_, n_ = 0;
  std::uint64_t seed_ = 0x5bd1e9955bd1e995ULL, rng_ = 0x2545f4914f6cdd1dULL;
  H hash_{};
  std::uint64_t next_rng() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 7; rng_ ^= rng_ << 17; return rng_; }
  void idx(const K& k, std::size_t& b1, std::size_t& b2) const {
    std::uint64_t h = hash_(k);
    b1 = h & mask_;
    b2 = mix64(h ^ seed_) & mask_;
  }
  int free_slot(std::size_t b) const {
    unsigned o = occ_[b];
    for (std::size_t s = 0; s < B; ++s) if (!((o >> s) & 1)) return static_cast<int>(s);
    return -1;
  }
  void put(std::size_t b, int s, K& k, Val v) {
    b_[b].key[s] = std::move(k); b_[b].val[s] = v; occ_[b] = static_cast<std::uint8_t>(occ_[b] | (1u << s));
  }
  Val* find_in(std::size_t b, const K& k) const {
    HP_PROBE(1);
    unsigned o = occ_[b];
    for (std::size_t s = 0; s < B; ++s)
      if (((o >> s) & 1) && b_[b].key[s] == k) return &b_[b].val[s];
    return nullptr;
  }
  Val* lookup(const K& k, std::size_t* bo = nullptr, int* so = nullptr) const {
    std::size_t b1, b2;
    idx(k, b1, b2);
    Val* p = find_in(b1, k);
    std::size_t b = b1;
    if (!p && b2 != b1) { p = find_in(b2, k); b = b2; }
    if (p && bo) {
      *bo = b;
      *so = static_cast<int>(p - b_[b].val);
    }
    return p;
  }
  bool try_place(K& k, Val& v) {  // on false, (k,v) is the homeless entry
    for (std::uint32_t kick = 0; kick <= max_kicks; ++kick) {
      std::size_t b1, b2;
      idx(k, b1, b2);
      HP_PROBE(1);
      int s = free_slot(b1);
      if (s >= 0) { put(b1, s, k, v); return true; }
      if (b2 != b1) {
        HP_PROBE(1);
        s = free_slot(b2);
        if (s >= 0) { put(b2, s, k, v); return true; }
      }
      std::size_t b = (b2 != b1 && (next_rng() & 1)) ? b2 : b1;
      std::size_t vs = static_cast<std::size_t>(next_rng() % B);
      std::swap(k, b_[b].key[vs]);
      std::swap(v, b_[b].val[vs]);
    }
    return false;
  }
  void clear_all() {
    std::fill(occ_.get(), occ_.get() + nb_, std::uint8_t{0});
    for (std::size_t b = 0; b < nb_; ++b)
      for (std::size_t s = 0; s < B; ++s) b_[b].key[s] = K{};
  }
  void reseed(K hk, Val hv) {
    ++rebuilds;
    std::vector<std::pair<K, Val>> items;
    items.reserve(n_ + 1);
    for_each([&](const K& k, Val v) { items.emplace_back(k, v); });
    items.emplace_back(std::move(hk), hv);
    for (std::uint64_t a = 0; a < 64; ++a) {
      seed_ = mix64(seed_ + 0x9e3779b97f4a7c15ULL + a);
      clear_all();
      bool ok = true;
      for (auto& it : items) {
        K k = it.first;
        Val v = it.second;
        if (!try_place(k, v)) { ok = false; break; }
      }
      if (ok) return;
    }
    throw std::runtime_error("cuckoo: could not place all keys (load too high for this bucket size)");
  }
 public:
  static constexpr const char* kName = "cuckoo";
  static constexpr std::size_t kBucket = B;
  std::uint32_t max_kicks = 500;
  std::uint64_t rebuilds = 0;
  explicit CuckooTable(std::size_t slots) : nb_(detail::pow2_at_least((slots + B - 1) / B, 4)), mask_(nb_ - 1) {
    b_.reset(new Bucket[nb_]());
    occ_.reset(new std::uint8_t[nb_]());
  }
  CuckooTable(const CuckooTable&) = delete;
  CuckooTable& operator=(const CuckooTable&) = delete;
  std::size_t size() const { return n_; }
  std::size_t slots() const { return nb_ * B; }
  bool insert(const K& k, Val v) {
    if (Val* p = lookup(k)) { *p = v; return false; }
    K ck = k;
    Val cv = v;
    if (!try_place(ck, cv)) reseed(std::move(ck), cv);
    ++n_;
    return true;
  }
  const Val* find(const K& k) const { return lookup(k); }
  bool erase(const K& k) {
    std::size_t b = 0;
    int s = 0;
    if (!lookup(k, &b, &s)) return false;
    occ_[b] = static_cast<std::uint8_t>(occ_[b] & ~(1u << s));
    b_[b].key[s] = K{};
    --n_;
    return true;
  }
  template <class F> void for_each(F&& f) const {
    for (std::size_t b = 0; b < nb_; ++b)
      for (std::size_t s = 0; s < B; ++s)
        if ((occ_[b] >> s) & 1) f(b_[b].key[s], b_[b].val[s]);
  }
  const char* check_invariants() const {
    std::size_t cnt = 0;
    for (std::size_t b = 0; b < nb_; ++b)
      for (std::size_t s = 0; s < B; ++s) {
        if (!((occ_[b] >> s) & 1)) continue;
        ++cnt;
        std::size_t b1, b2;
        idx(b_[b].key[s], b1, b2);
        if (b != b1 && b != b2) return "key outside its two buckets";
        std::size_t hits = 0;
        for (std::size_t t = 0; t < B; ++t)
          if (((occ_[b1] >> t) & 1) && b_[b1].key[t] == b_[b].key[s]) ++hits;
        if (b2 != b1)
          for (std::size_t t = 0; t < B; ++t)
            if (((occ_[b2] >> t) & 1) && b_[b2].key[t] == b_[b].key[s]) ++hits;
        if (hits != 1) return "duplicate key";
      }
    return cnt == n_ ? nullptr : "size mismatch";
  }
};

}  // namespace hp
