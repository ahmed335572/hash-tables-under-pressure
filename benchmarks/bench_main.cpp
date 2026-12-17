#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <vector>
#include "hp/common.hpp"
#include "hp/tables/chaining.hpp"
#include "hp/tables/lp_tombstone.hpp"
#include "hp/tables/lp_backshift.hpp"
#include "hp/tables/robin_hood.hpp"
#include "hp/tables/swiss.hpp"
#include "hp/tables/cuckoo.hpp"

#if defined(HP_INSTRUMENT)
#define RESET_PROBES() (::hp::g_probes = 0)
#define READ_PROBES() (::hp::g_probes)
#else
#define RESET_PROBES() ((void)0)
#define READ_PROBES() (0ULL)
#endif

template <class Table>
void run_one(const char* name, std::size_t n, double load,
             const std::vector<std::uint64_t>& keys,
             const std::vector<std::uint64_t>& miss_keys) {
  hp::mem::reset_peak();
  auto before = hp::mem::snapshot();

  Table t(n, load);

  RESET_PROBES();
  auto t0 = std::chrono::steady_clock::now();
  for (std::size_t i = 0; i < n; ++i) {
    t.insert(keys[i], static_cast<hp::Val>(i + 1));
  }
  auto t1 = std::chrono::steady_clock::now();
  double ins_p = static_cast<double>(READ_PROBES()) / static_cast<double>(n);

  RESET_PROBES();
  for (std::size_t i = 0; i < n / 2; ++i) {
    t.erase(keys[i]);
  }
  for (std::size_t i = 0; i < n / 2; ++i) {
    t.insert(miss_keys[i], static_cast<hp::Val>(i + 10));
  }
  auto t2 = std::chrono::steady_clock::now();
  double chn_p = static_cast<double>(READ_PROBES()) / static_cast<double>(n);

  hp::Val acc = 0;
  hp::Val out = 0;
  RESET_PROBES();
  for (std::size_t i = n / 2; i < n; ++i) {
    if (t.find(keys[i], &out)) acc += out;
  }
  for (std::size_t i = 0; i < n / 2; ++i) {
    if (t.find(miss_keys[i], &out)) acc += out;
  }
  auto t3 = std::chrono::steady_clock::now();
  double hit_p = static_cast<double>(READ_PROBES()) / static_cast<double>(n);

  std::size_t misses = 0;
  RESET_PROBES();
  for (std::size_t i = n / 2; i < n; ++i) {
    if (!t.find(miss_keys[i], &out)) ++misses;
  }
  auto t4 = std::chrono::steady_clock::now();
  double mis_p = static_cast<double>(READ_PROBES()) / static_cast<double>(n / 2);

  auto after = hp::mem::snapshot();
  double peak_mb = static_cast<double>(after.peak_bytes - before.live_bytes) / (1024.0 * 1024.0);

  double ins_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  double chn_ms = std::chrono::duration<double, std::milli>(t2 - t1).count();
  double hit_ms = std::chrono::duration<double, std::milli>(t3 - t2).count();
  double mis_ms = std::chrono::duration<double, std::milli>(t4 - t3).count();

  hp::sink(acc ^ static_cast<hp::Val>(misses));

  std::cout << std::left << std::setw(28) << name
            << " ins=" << std::fixed << std::setprecision(2) << std::setw(6) << ins_ms << "ms(" << std::setprecision(1) << ins_p << "p)"
            << " chn=" << std::setprecision(2) << std::setw(6) << chn_ms << "ms(" << std::setprecision(1) << chn_p << "p)"
            << " hit=" << std::setprecision(2) << std::setw(6) << hit_ms << "ms(" << std::setprecision(1) << hit_p << "p)"
            << " mis=" << std::setprecision(2) << std::setw(6) << mis_ms << "ms(" << std::setprecision(1) << mis_p << "p)"
            << " peak=" << std::setprecision(2) << peak_mb << "MB\n";
}

int main() {
  using Key = std::uint64_t;
  const std::size_t N = 500000;
  const double LOAD = 0.90;

  std::vector<std::uint64_t> keys(N);
  std::vector<std::uint64_t> miss_keys(N);
  for (std::size_t i = 0; i < N; ++i) {
    keys[i] = (static_cast<std::uint64_t>(i) + 1ULL) * 11400714819323198485ULL;
    miss_keys[i] = (static_cast<std::uint64_t>(i + N) + 1ULL) * 11400714819323198485ULL;
  }

  std::cout << "=== Probes & Timing | N=" << N << ", load=" << LOAD << " ===\n";
  run_one<hp::tables::ChainingTable<Key>>("ChainingTable", N, LOAD, keys, miss_keys);
  run_one<hp::tables::LinearProbingTombstoneTable<Key>>("LinearProbingTombstoneTable", N, LOAD, keys, miss_keys);
  run_one<hp::tables::LinearProbingBackshiftTable<Key>>("LinearProbingBackshiftTable", N, LOAD, keys, miss_keys);
  run_one<hp::tables::RobinHoodTable<Key>>("RobinHoodTable", N, LOAD, keys, miss_keys);
  run_one<hp::tables::SwissStyleTable<Key>>("SwissStyleTable", N, LOAD, keys, miss_keys);
  run_one<hp::tables::CuckooTable<Key>>("CuckooTable", N, LOAD, keys, miss_keys);
  return 0;
}
