#pragma once
#include "hp/common.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace hp::tables {

template <class Key, class Value = Val, class Hash = HashOf<Key>, class KeyEqual = std::equal_to<Key>>
class LinearProbingBackshiftTable {
 public:
  using key_type = Key;
  using mapped_type = Value;
  using size_type = std::size_t;

 private:
  struct Slot {
    Key key{};
    Value value{};
    bool occupied = false;
  };

 public:
  explicit LinearProbingBackshiftTable(size_type expected_elements = 16,
                                     double max_load = 0.85,
                                     const Hash& hash = Hash(),
                                     const KeyEqual& eq = KeyEqual())
      : hash_(hash), eq_(eq), max_load_(max_load > 0.05 ? max_load : 0.85) {
    size_type cap = next_pow2(static_cast<size_type>(static_cast<double>(expected_elements) / max_load_) + 2);
    if (cap < 16) cap = 16;
    slots_.resize(cap);
  }

  void reserve(size_type n) {
    size_type needed = static_cast<size_type>(static_cast<double>(n) / max_load_) + 2;
    if (needed > slots_.size()) {
      rehash(next_pow2(needed));
    }
  }

  bool insert(const Key& k, const Value& v) {
    if (size_ + 1 > static_cast<size_type>(static_cast<double>(slots_.size()) * max_load_)) {
      rehash(slots_.size() * 2);
    }
    const size_type mask = slots_.size() - 1;
    size_type pos = static_cast<size_type>(hash_(k)) & mask;
    for (size_type step = 0; step < slots_.size(); ++step) {
      size_type idx = (pos + step) & mask;
      HP_PROBE(1);
      Slot& s = slots_[idx];
      if (!s.occupied) {
        s.key = k;
        s.value = v;
        s.occupied = true;
        ++size_;
        return true;
      }
      if (eq_(s.key, k)) {
        s.value = v;
        return false;
      }
    }
    rehash(slots_.size() * 2);
    return insert(k, v);
  }

  bool find(const Key& k, Value* out = nullptr) const {
    if (slots_.empty()) return false;
    const size_type mask = slots_.size() - 1;
    size_type pos = static_cast<size_type>(hash_(k)) & mask;
    for (size_type step = 0; step < slots_.size(); ++step) {
      size_type idx = (pos + step) & mask;
      HP_PROBE(1);
      const Slot& s = slots_[idx];
      if (!s.occupied) {
        return false;
      }
      if (eq_(s.key, k)) {
        if (out) *out = s.value;
        return true;
      }
    }
    return false;
  }

  bool erase(const Key& k) {
    if (slots_.empty()) return false;
    const size_type mask = slots_.size() - 1;
    size_type pos = static_cast<size_type>(hash_(k)) & mask;
    for (size_type step = 0; step < slots_.size(); ++step) {
      size_type idx = (pos + step) & mask;
      HP_PROBE(1);
      if (!slots_[idx].occupied) {
        return false;
      }
      if (eq_(slots_[idx].key, k)) {
        backshift_from(idx);
        --size_;
        return true;
      }
    }
    return false;
  }

  size_type size() const noexcept { return size_; }
  size_type capacity() const noexcept { return slots_.size(); }
  double load_factor() const noexcept {
    return slots_.empty() ? 0.0 : static_cast<double>(size_) / static_cast<double>(slots_.size());
  }

 private:
  static size_type next_pow2(size_type x) noexcept {
    size_type p = 1;
    while (p < x) p <<= 1;
    return p;
  }

  void backshift_from(size_type hole) {
    const size_type mask = slots_.size() - 1;
    size_type cur = (hole + 1) & mask;
    while (slots_[cur].occupied) {
      HP_PROBE(1);
      size_type home = static_cast<size_type>(hash_(slots_[cur].key)) & mask;
      size_type dist_cur = (cur - home) & mask;
      size_type dist_hole = (hole - home) & mask;
      if (dist_cur > dist_hole) {
        slots_[hole].key = std::move(slots_[cur].key);
        slots_[hole].value = std::move(slots_[cur].value);
        slots_[hole].occupied = true;
        slots_[cur].occupied = false;
        slots_[cur].key = Key{};
        slots_[cur].value = Value{};
        hole = cur;
      }
      cur = (cur + 1) & mask;
    }
    slots_[hole].occupied = false;
    slots_[hole].key = Key{};
    slots_[hole].value = Value{};
  }

  void rehash(size_type new_cap) {
    if (new_cap < 16) new_cap = 16;
    std::vector<Slot> old = std::move(slots_);
    slots_.assign(new_cap, Slot{});
    size_ = 0;
    for (auto& s : old) {
      if (s.occupied) {
        insert(s.key, s.value);
      }
    }
  }

  Hash hash_;
  KeyEqual eq_;
  double max_load_;
  size_type size_ = 0;
  std::vector<Slot> slots_;
};

}  // namespace hp::tables
