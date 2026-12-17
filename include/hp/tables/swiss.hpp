#pragma once
#include "hp/common.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace hp::tables {

template <class Key, class Value = Val, class Hash = HashOf<Key>, class KeyEqual = std::equal_to<Key>>
class SwissStyleTable {
 public:
  using key_type = Key;
  using mapped_type = Value;
  using size_type = std::size_t;

 private:
  static constexpr std::uint8_t kEmpty = 0x80;
  static constexpr std::uint8_t kDeleted = 0xFE;

  struct Slot {
    Key key{};
    Value value{};
  };

  static constexpr std::uint8_t h2(std::uint64_t h) noexcept {
    return static_cast<std::uint8_t>(h & 0x7F);
  }

 public:
  explicit SwissStyleTable(size_type expected_elements = 16,
                           double max_load = 0.85,
                           const Hash& hash = Hash(),
                           const KeyEqual& eq = KeyEqual())
      : hash_(hash), eq_(eq), max_load_(max_load > 0.05 ? max_load : 0.85) {
    size_type cap = next_pow2(static_cast<size_type>(static_cast<double>(expected_elements) / max_load_) + 2);
    if (cap < 16) cap = 16;
    init_storage(cap);
  }

  void reserve(size_type n) {
    size_type needed = static_cast<size_type>(static_cast<double>(n) / max_load_) + 2;
    if (needed > capacity_) {
      rehash(next_pow2(needed));
    }
  }

  bool insert(const Key& k, const Value& v) {
    if (size_ + deleted_ + 1 > static_cast<size_type>(static_cast<double>(capacity_) * max_load_)) {
      size_type next_cap = (size_ * 2 > capacity_) ? capacity_ * 2 : capacity_;
      rehash(next_cap);
    }
    const std::uint64_t h = static_cast<std::uint64_t>(hash_(k));
    const std::uint8_t tag = h2(h);
    const size_type mask = capacity_ - 1;
    size_type pos = static_cast<size_type>(h >> 7) & mask;
    size_type first_deleted = npos();
    bool found_deleted = false;

    for (size_type step = 0; step < capacity_; ++step) {
      size_type idx = (pos + step) & mask;
      HP_PROBE(1);
      std::uint8_t c = ctrl_[idx];
      if (c == tag && eq_(slots_[idx].key, k)) {
        slots_[idx].value = v;
        return false;
      }
      if (c == kDeleted) {
        if (!found_deleted) {
          first_deleted = idx;
          found_deleted = true;
        }
      } else if (c == kEmpty) {
        size_type target = found_deleted ? first_deleted : idx;
        if (found_deleted) {
          --deleted_;
        }
        ctrl_[target] = tag;
        slots_[target].key = k;
        slots_[target].value = v;
        ++size_;
        return true;
      }
    }

    if (found_deleted) {
      --deleted_;
      ctrl_[first_deleted] = tag;
      slots_[first_deleted].key = k;
      slots_[first_deleted].value = v;
      ++size_;
      return true;
    }

    rehash(capacity_ * 2);
    return insert(k, v);
  }

  bool find(const Key& k, Value* out = nullptr) const {
    if (capacity_ == 0) return false;
    const std::uint64_t h = static_cast<std::uint64_t>(hash_(k));
    const std::uint8_t tag = h2(h);
    const size_type mask = capacity_ - 1;
    size_type pos = static_cast<size_type>(h >> 7) & mask;

    for (size_type step = 0; step < capacity_; ++step) {
      size_type idx = (pos + step) & mask;
      HP_PROBE(1);
      std::uint8_t c = ctrl_[idx];
      if (c == kEmpty) {
        return false;
      }
      if (c == tag && eq_(slots_[idx].key, k)) {
        if (out) *out = slots_[idx].value;
        return true;
      }
    }
    return false;
  }

  bool erase(const Key& k) {
    if (capacity_ == 0) return false;
    const std::uint64_t h = static_cast<std::uint64_t>(hash_(k));
    const std::uint8_t tag = h2(h);
    const size_type mask = capacity_ - 1;
    size_type pos = static_cast<size_type>(h >> 7) & mask;

    for (size_type step = 0; step < capacity_; ++step) {
      size_type idx = (pos + step) & mask;
      HP_PROBE(1);
      std::uint8_t c = ctrl_[idx];
      if (c == kEmpty) {
        return false;
      }
      if (c == tag && eq_(slots_[idx].key, k)) {
        ctrl_[idx] = kDeleted;
        slots_[idx].key = Key{};
        slots_[idx].value = Value{};
        --size_;
        ++deleted_;
        return true;
      }
    }
    return false;
  }

  size_type size() const noexcept { return size_; }
  size_type capacity() const noexcept { return capacity_; }
  double load_factor() const noexcept {
    return capacity_ == 0 ? 0.0 : static_cast<double>(size_) / static_cast<double>(capacity_);
  }

 private:
  static constexpr size_type npos() noexcept { return static_cast<size_type>(-1); }

  static size_type next_pow2(size_type x) noexcept {
    size_type p = 1;
    while (p < x) p <<= 1;
    return p;
  }

  void init_storage(size_type cap) {
    capacity_ = cap;
    ctrl_.assign(cap, kEmpty);
    slots_.resize(cap);
    size_ = 0;
    deleted_ = 0;
  }

  void rehash(size_type new_cap) {
    if (new_cap < 16) new_cap = 16;
    std::vector<std::uint8_t> old_ctrl = std::move(ctrl_);
    std::vector<Slot> old_slots = std::move(slots_);
    size_type old_cap = capacity_;
    init_storage(new_cap);

    const size_type mask = capacity_ - 1;
    for (size_type i = 0; i < old_cap; ++i) {
      if (old_ctrl[i] < 0x80) {
        const std::uint64_t h = static_cast<std::uint64_t>(hash_(old_slots[i].key));
        const std::uint8_t tag = h2(h);
        size_type pos = static_cast<size_type>(h >> 7) & mask;
        while (ctrl_[pos] != kEmpty) {
          pos = (pos + 1) & mask;
        }
        ctrl_[pos] = tag;
        slots_[pos] = std::move(old_slots[i]);
        ++size_;
      }
    }
  }

  Hash hash_;
  KeyEqual eq_;
  double max_load_;
  size_type capacity_ = 0;
  size_type size_ = 0;
  size_type deleted_ = 0;
  std::vector<std::uint8_t> ctrl_;
  std::vector<Slot> slots_;
};

}  // namespace hp::tables
