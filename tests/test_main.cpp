#include <cassert>
#include <cstdint>
#include <iostream>
#include "hp/common.hpp"
#include "hp/tables/chaining.hpp"
#include "hp/tables/lp_tombstone.hpp"
#include "hp/tables/lp_backshift.hpp"
#include "hp/tables/robin_hood.hpp"
#include "hp/tables/swiss.hpp"
#include "hp/tables/cuckoo.hpp"

template <class Table>
void run_checks(const char* name) {
  Table t;
  hp::Val out = 0;
  hp::Val checksum = 0;

  assert(t.insert(10, 100));
  assert(t.insert(20, 200));
  assert(!t.insert(10, 150));
  assert(t.find(10, &out) && out == 150);
  checksum ^= out;
  assert(t.find(20, &out) && out == 200);
  checksum ^= out;

  assert(t.erase(10));
  assert(!t.find(10, &out));
  assert(t.find(20, &out) && out == 200);
  checksum ^= out;
  assert(t.erase(20));
  assert(t.size() == 0);

  for (std::uint64_t i = 1; i <= 500; ++i) {
    assert(t.insert(i * 1315423911ULL, i * 3));
  }
  assert(t.size() == 500);

  for (std::uint64_t i = 1; i <= 250; ++i) {
    assert(t.erase(i * 1315423911ULL));
  }
  assert(t.size() == 250);

  for (std::uint64_t i = 1; i <= 250; ++i) {
    assert(t.insert(i * 1315423911ULL, i * 7));
  }
  assert(t.size() == 500);

  assert(t.find(250ULL * 1315423911ULL, &out) && out == 250ULL * 7ULL);
  checksum ^= out;

  std::cout << "[PASS] " << name << " (chk=" << checksum << ")\n";
}

int main() {
  using Key = std::uint64_t;
  run_checks<hp::tables::ChainingTable<Key>>("ChainingTable");
  run_checks<hp::tables::LinearProbingTombstoneTable<Key>>("LinearProbingTombstoneTable");
  run_checks<hp::tables::LinearProbingBackshiftTable<Key>>("LinearProbingBackshiftTable");
  run_checks<hp::tables::RobinHoodTable<Key>>("RobinHoodTable");
  run_checks<hp::tables::SwissStyleTable<Key>>("SwissStyleTable");
  run_checks<hp::tables::CuckooTable<Key>>("CuckooTable");
  return 0;
}
