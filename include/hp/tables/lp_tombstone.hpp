#pragma once
#include "hp/common.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace hp::tables {

template <class Key, class Value = Val, class Hash = HashOf<Key>, class KeyEqual = std::equal_to<Key>>
class LinearProbingTombstoneTable {
 public:
  using key_type = Key;
  using mapped_type = Value;
  using size_type = std::size_t;

 private:
  enum class State : std::uint8_t { Empty = 0, Occupied = 1, Tombstone = 2 };

  struct Slot {
    Key key{};
    Value value{};
    State state = State::Empty;
  };

 public:
  explicit LinearProbingTombstoneTable(size_type expected_elements = 16,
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
    if (size_ + tombstones_ + 1 > static_cast<size_type>(static_cast<double>(slots_.size()) * max_load_)) {
      size_type next_cap = (size_ * 2 > slots_.size()) ? slots_.size() * 2 : slots_.size();
      rehash(next_cap);
    }
    const size_type mask = slots_.size() - 1;
    size_type pos = static_cast<size_type>(hash_(k)) & mask;
    size_type first_tombstone = npos();
    bool found_tombstone = false;

    for (size_type step = 0; step < slots_.size(); ++step) {
      size_type idx = (pos + step) & mask;
      HP_PROBE(1);
      Slot& s = slots_[idx];
      if (s.state == State::Occupied) {
        if (eq_(s.key, k)) {
          s.value = v;
          return false;
        }
      } else if (s.state == State::Tombstone) {
        if (!found_tombstone) {
          first_tombstone = idx;
          found_tombstone = true;
        }
      } else {
        size_type target = found_tombstone ? first_tombstone : idx;
        if (found_tombstone) {
          --tombstones_;
        }
        slots_[target].key = k;
        slots_[target].value = v;
        slots_[target].state = State::Occupied;
        ++size_;
        return true;
      }
    }

    if (found_tombstone) {
      --tombstones_;
      slots_[first_tombstone].key = k;
      slots_[first_tombstone].value = v;
      slots_[first_tombstone].state = State::Occupied;
      ++size_;
      return true;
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
      if (s.state == State::Empty) {
        return false;
      }
      if (s.state == State::Occupied && eq_(s.key, k)) {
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
      Slot& s = slots_[idx];
      if (s.state == State::Empty) {
        return false;
      }
      if (s.state == State::Occupied && eq_(s.key, k)) {
        s.state = State::Tombstone;
        s.key = Key{};
        s.value = Value{};
        --size_;
        ++tombstones_;
        return true;
      }
    }
    return false;
  }

  size_type size() const noexcept { return size_; }
  size_type capacity() const noexcept { return slots_.size(); }
  size_type tombstones() const noexcept { return tombstones_; }
  double load_factor() const noexcept {
    return slots_.empty() ? 0.0 : static_cast<double>(size_) / static_cast<double>(slots_.size());
  }

 private:
  static constexpr size_type npos() noexcept { return static_cast<size_type>(-1); }

  static size_type next_pow2(size_type x) noexcept {
    size_type p = 1;
    while (p < x) p <<= 1;
    return p;
  }

  void rehash(size_type new_cap) {
    if (new_cap < 16) new_cap = 16;
    std::vector<Slot> old = std::move(slots_);
    slots_.assign(new_cap, Slot{});
    size_type old_size = size_;
    size_ = 0;
    tombstones_ = 0;
    for (auto& s : old) {
      if (s.state == State::Occupied) {
        insert_clean(std::move(s.key), std::move(s.value));
      }
    }
    (void)old_size;
  }

  void insert_clean(Key&& k, Value&& v) {
    const size_type mask = slots_.size() - 1;
    size_type idx = static_cast<size_type>(hash_(k)) & mask;
    while (slots_[idx].state == State::Occupied) {
      idx = (idx + 1) & mask;
    }
    slots_[idx].key = std::move(k);
    slots_[idx].value = std::move(v);
    slots_[idx].state = State::Occupied;
    ++size_;
  }

  Hash hash_;
  KeyEqual eq_;
  double max_load_;
  size_type size_ = 0;
  size_type tombstones_ = 0;
  std::vector<Slot> slots_;
};

}  // namespace hp::tables
