#pragma once
#include "hp/common.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace hp::tables {

template <class Key, class Value = Val, class Hash = HashOf<Key>, class KeyEqual = std::equal_to<Key>>
class CuckooTable {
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

  static constexpr size_type kMaxKickSteps = 64;

 public:
  explicit CuckooTable(size_type expected_elements = 16,
                       double max_load = 0.80,
                       const Hash& hash = Hash(),
                       const KeyEqual& eq = KeyEqual())
      : hash_(hash), eq_(eq), max_load_(max_load > 0.05 ? max_load : 0.80) {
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
    if (slots_.empty()) {
      slots_.resize(16);
    }

    size_type idx1 = 0;
    size_type idx2 = 0;
    if (find_slot(k, &idx1, &idx2)) {
      slots_[idx1].value = v;
      return false;
    }

    if (size_ + 1 > static_cast<size_type>(static_cast<double>(slots_.size()) * max_load_)) {
      rehash(slots_.size() * 2);
      if (find_slot(k, &idx1, &idx2)) {
        slots_[idx1].value = v;
        return false;
      }
    }

    Key cur_key = k;
    Value cur_val = v;
    size_type cur_idx = idx1;

    for (size_type step = 0; step < kMaxKickSteps; ++step) {
      HP_PROBE(1);
      Slot& target = slots_[cur_idx];
      if (!target.occupied) {
        target.key = std::move(cur_key);
        target.value = std::move(cur_val);
        target.occupied = true;
        ++size_;
        return true;
      }

      std::swap(target.key, cur_key);
      std::swap(target.value, cur_val);

      size_type h1 = hash1(cur_key);
      size_type h2 = hash2(cur_key, h1);
      cur_idx = (cur_idx == h1) ? h2 : h1;
    }

    rehash(slots_.size() * 2);
    return insert(cur_key, cur_val);
  }

  bool find(const Key& k, Value* out = nullptr) const {
    if (slots_.empty()) return false;
    size_type h1 = hash1(k);
    HP_PROBE(1);
    if (slots_[h1].occupied && eq_(slots_[h1].key, k)) {
      if (out) *out = slots_[h1].value;
      return true;
    }
    size_type h2 = hash2(k, h1);
    HP_PROBE(1);
    if (slots_[h2].occupied && eq_(slots_[h2].key, k)) {
      if (out) *out = slots_[h2].value;
      return true;
    }
    return false;
  }

  bool erase(const Key& k) {
    if (slots_.empty()) return false;
    size_type h1 = hash1(k);
    HP_PROBE(1);
    if (slots_[h1].occupied && eq_(slots_[h1].key, k)) {
      slots_[h1].occupied = false;
      slots_[h1].key = Key{};
      slots_[h1].value = Value{};
      --size_;
      return true;
    }
    size_type h2 = hash2(k, h1);
    HP_PROBE(1);
    if (slots_[h2].occupied && eq_(slots_[h2].key, k)) {
      slots_[h2].occupied = false;
      slots_[h2].key = Key{};
      slots_[h2].value = Value{};
      --size_;
      return true;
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

  size_type hash1(const Key& k) const noexcept {
    const size_type mask = slots_.size() - 1;
    return static_cast<size_type>(hash_(k)) & mask;
  }

  size_type hash2(const Key& k, size_type h1) const noexcept {
    const size_type mask = slots_.size() - 1;
    std::uint64_t h = static_cast<std::uint64_t>(hash_(k));
    std::uint64_t mixed = (h >> 32) ^ (h * 0x9E3779B97F4A7C15ULL);
    size_type idx2 = static_cast<size_type>(mixed) & mask;
    if (idx2 == h1) {
      idx2 = (h1 + 1) & mask;
    }
    return idx2;
  }

  bool find_slot(const Key& k, size_type* out_h1, size_type* out_h2) const {
    size_type h1 = hash1(k);
    size_type h2 = hash2(k, h1);
    if (out_h1) *out_h1 = h1;
    if (out_h2) *out_h2 = h2;
    if (slots_[h1].occupied && eq_(slots_[h1].key, k)) {
      if (out_h1) *out_h1 = h1;
      return true;
    }
    if (slots_[h2].occupied && eq_(slots_[h2].key, k)) {
      if (out_h1) *out_h1 = h2;
      return true;
    }
    return false;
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
