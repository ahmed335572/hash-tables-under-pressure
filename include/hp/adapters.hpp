// include/hp/adapters.hpp -- thin wrappers giving library tables the same interface as hp::tables.
// Library tables manage their own memory/resizing; we only (a) pre-size them, (b) loosen their
// resize triggers so that the requested load factor is reached without growth, and (c) report the
// ACTUAL slot count via slots() (it may differ from the request, or change under churn).
// Hash policy: the template parameter H. The study runs every library twice:
//   H = hp::HashOf<K> (common hash, fair comparison)  and  H = the library's own default hash.
#pragma once
#include "hp/common.hpp"
#include <unordered_map>
#ifdef HP_HAVE_LIBS
#include <absl/container/flat_hash_map.h>
#include <tsl/robin_map.h>
#include <libcuckoo/cuckoohash_map.hh>
#endif

namespace hp {

// ---- std::unordered_map (separate chaining, prime bucket counts in libstdc++, one node per element)
template <class K, class H = HashOf<K>>
class StdUnorderedAdapter {
  std::unordered_map<K, Val, H> m_;
 public:
  static constexpr const char* kName = "std_unordered_map";
  std::uint64_t rebuilds = 0;
  explicit StdUnorderedAdapter(std::size_t slots) {
    m_.rehash(slots);               // bucket_count >= slots (implementation picks a prime / power of 2)
    m_.max_load_factor(1.0e6f);     // never rehash while filling
  }
  std::size_t size() const { return m_.size(); }
  std::size_t slots() const { return m_.bucket_count(); }
  bool insert(const K& k, Val v) { return m_.insert_or_assign(k, v).second; }
  const Val* find(const K& k) const { auto it = m_.find(k); return it == m_.end() ? nullptr : &it->second; }
  bool erase(const K& k) { return m_.erase(k) > 0; }
  template <class F> void for_each(F&& f) const { for (const auto& kv : m_) f(kv.first, kv.second); }
  const char* check_invariants() const { return nullptr; }
};

#ifdef HP_HAVE_LIBS
// ---- absl::flat_hash_map (real Swiss table). Max load 7/8 is fixed by the library; it may DOUBLE
// its capacity under churn when tombstones accumulate above 25/32 load -> slots() is re-read by the harness.
template <class K, class H = HashOf<K>>
class AbslFlatAdapter {
  absl::flat_hash_map<K, Val, H> m_;
 public:
  static constexpr const char* kName = "absl_flat_hash_map";
  std::uint64_t rebuilds = 0;
  explicit AbslFlatAdapter(std::size_t slots) { m_.reserve(slots - slots / 8); }
  std::size_t size() const { return m_.size(); }
  std::size_t slots() const { return m_.capacity(); }
  bool insert(const K& k, Val v) { return m_.insert_or_assign(k, v).second; }
  const Val* find(const K& k) const { auto it = m_.find(k); return it == m_.end() ? nullptr : &it->second; }
  bool erase(const K& k) { return m_.erase(k) > 0; }
  template <class F> void for_each(F&& f) const { for (const auto& kv : m_) f(kv.first, kv.second); }
  const char* check_invariants() const { return nullptr; }
};

// ---- tsl::robin_map (Robin Hood, backward-shift deletion, power-of-two buckets).
// Default max_load_factor is 0.5; we raise it to 0.95 (library maximum) so it does not grow at 0.7-0.85.
// The library may still grow on its own when a probe sequence gets extremely long.
template <class K, class H = HashOf<K>>
class TslRobinAdapter {
  tsl::robin_map<K, Val, H> m_;
 public:
  static constexpr const char* kName = "tsl_robin_map";
  std::uint64_t rebuilds = 0;
  explicit TslRobinAdapter(std::size_t slots) : m_(slots) { m_.max_load_factor(0.95f); }
  std::size_t size() const { return m_.size(); }
  std::size_t slots() const { return m_.bucket_count(); }
  bool insert(const K& k, Val v) { return m_.insert_or_assign(k, v).second; }
  const Val* find(const K& k) const { auto it = m_.find(k); return it == m_.end() ? nullptr : &it->second; }
  bool erase(const K& k) { return m_.erase(k) > 0; }
  template <class F> void for_each(F&& f) const { for (const auto& kv : m_) f(kv.first, kv.second); }
  const char* check_invariants() const { return nullptr; }
};

// ---- libcuckoo::cuckoohash_map: a CONCURRENT table (fine-grained locks, 4-way buckets, BFS cuckoo path).
// We drive it from ONE thread, so its lock acquisitions are pure overhead relative to our single-threaded
// cuckoo. Report it as "libcuckoo (concurrent, 1 thread)". It doubles itself when an insert finds no path.
template <class K, class H = HashOf<K>>
class LibcuckooAdapter {
  mutable libcuckoo::cuckoohash_map<K, Val, H> m_;
  mutable Val tmp_ = 0;
 public:
  static constexpr const char* kName = "libcuckoo";
  std::uint64_t rebuilds = 0;
  explicit LibcuckooAdapter(std::size_t slots) : m_(slots) {}
  std::size_t size() const { return m_.size(); }
  std::size_t slots() const { return m_.capacity(); }
  bool insert(const K& k, Val v) { return m_.insert_or_assign(k, v); }
  const Val* find(const K& k) const { return m_.find(k, tmp_) ? &tmp_ : nullptr; }
  bool erase(const K& k) { return m_.erase(k); }
  template <class F> void for_each(F&& f) const {
    auto lt = m_.lock_table();
    for (const auto& kv : lt) f(kv.first, kv.second);
  }
  const char* check_invariants() const { return nullptr; }
};
#endif

}  // namespace hp
