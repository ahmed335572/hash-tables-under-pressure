#pragma once
#include "hp/common.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace hp::tables {

template <class Key, class Value = Val, class Hash = HashOf<Key>, class KeyEqual = std::equal_to<Key>>
class ChainingTable {
 public:
  using key_type = Key;
  using mapped_type = Value;
  using size_type = std::size_t;

  struct Entry {
    Key key;
    Value value;
  };

  explicit ChainingTable(size_type expected_elements = 16,
                         double target_load = 0.70,
                         const Hash& hash = Hash(),
                         const KeyEqual& eq = KeyEqual())
      : hash_(hash), eq_(eq), target_load_(target_load > 0.05 ? target_load : 0.70) {
    size_type b = next_pow2(expected_elements / target_load_);
    if (b < 8) b = 8;
    buckets_.resize(b);
  }

  void reserve(size_type n) {
    size_type needed = static_cast<size_type>(static_cast<double>(n) / target_load_) + 1;
    if (needed > buckets_.size()) {
      rehash(next_pow2(needed));
    }
  }

  bool insert(const Key& k, const Value& v) {
    if (size_ + 1 > static_cast<size_type>(static_cast<double>(buckets_.size()) * target_load_)) {
      rehash(buckets_.size() * 2);
    }
    size_type idx = bucket_index(k);
    auto& chain = buckets_[idx];
    for (auto& item : chain) {
      HP_PROBE(1);
      if (eq_(item.key, k)) {
        item.value = v;
        return false;
      }
    }
    HP_PROBE(1);
    chain.push_back(Entry{k, v});
    ++size_;
    return true;
  }

  bool find(const Key& k, Value* out = nullptr) const {
    if (buckets_.empty()) return false;
    size_type idx = bucket_index(k);
    const auto& chain = buckets_[idx];
    for (const auto& item : chain) {
      HP_PROBE(1);
      if (eq_(item.key, k)) {
        if (out) *out = item.value;
        return true;
      }
    }
    return false;
  }

  bool erase(const Key& k) {
    if (buckets_.empty()) return false;
    size_type idx = bucket_index(k);
    auto& chain = buckets_[idx];
    for (size_type i = 0; i < chain.size(); ++i) {
      HP_PROBE(1);
      if (eq_(chain[i].key, k)) {
        if (i + 1 != chain.size()) {
          chain[i] = std::move(chain.back());
        }
        chain.pop_back();
        --size_;
        return true;
      }
    }
    return false;
  }

  size_type size() const noexcept { return size_; }
  size_type bucket_count() const noexcept { return buckets_.size(); }
  double load_factor() const noexcept {
    return buckets_.empty() ? 0.0 : static_cast<double>(size_) / static_cast<double>(buckets_.size());
  }

 private:
  static size_type next_pow2(size_type x) noexcept {
    size_type p = 1;
    while (p < x) p <<= 1;
    return p;
  }

  size_type bucket_index(const Key& k) const noexcept {
    return static_cast<size_type>(hash_(k)) & (buckets_.size() - 1);
  }

  void rehash(size_type new_buckets) {
    if (new_buckets < 8) new_buckets = 8;
    std::vector<std::vector<Entry>> next_buckets(new_buckets);
    size_type mask = new_buckets - 1;
    for (auto& chain : buckets_) {
      for (auto& item : chain) {
        size_type idx = static_cast<size_type>(hash_(item.key)) & mask;
        next_buckets[idx].push_back(std::move(item));
      }
    }
    buckets_.swap(next_buckets);
  }

  Hash hash_;
  KeyEqual eq_;
  double target_load_;
  size_type size_ = 0;
  std::vector<std::vector<Entry>> buckets_;
};

}  // namespace hp::tables
