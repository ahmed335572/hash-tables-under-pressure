// include/hp/traces.hpp -- key universes, Zipf sampling, lookup workloads.
// Everything here runs BEFORE any timed region. Fixed seeds; no std::shuffle / std::*_distribution
// (their output differs between standard libraries), so traces are identical on every platform.
#pragma once
#include "hp/common.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

namespace hp {

// A trace stores keys by value for integers and by pointer (into the key universe) for strings.
template <class K> struct RefT {
  using type = K;
  static const K& get(const type& r) { return r; }
  static type make(const K& k) { return k; }
};
template <> struct RefT<std::string> {
  using type = const std::string*;
  static const std::string& get(type r) { return *r; }
  static type make(const std::string& k) { return &k; }
};
template <class K> using Ref = typename RefT<K>::type;

inline double u01(std::mt19937_64& r) { return static_cast<double>(r() >> 11) * (1.0 / 9007199254740992.0); }

template <class T> void shuffle_vec(std::vector<T>& v, std::mt19937_64& rng) {
  for (std::size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[static_cast<std::size_t>(rng() % i)]);
}

inline std::uint64_t seed_of(const std::string& s, std::uint64_t a) {
  std::uint64_t h = a * 0x9e3779b97f4a7c15ULL + 0x1234567ULL;
  for (unsigned char c : s) h = h * 131 + c;
  return mix64(h);
}

// ---------------------------------------------------------------- key universes
// uniform: mix64 is a bijection, so distinct inputs give distinct keys. sequential: 0,1,2,...
inline std::vector<std::uint64_t> make_u64_universe(bool sequential, std::size_t count, std::uint64_t seed) {
  std::vector<std::uint64_t> u(count);
  const std::uint64_t base = seed * 0x9e3779b97f4a7c15ULL;
  for (std::size_t i = 0; i < count; ++i) u[i] = sequential ? static_cast<std::uint64_t>(i) : mix64(base + i);
  return u;
}

// One title per line (UTF-8). Empty lines and duplicates are dropped; file order is kept.
inline bool read_titles(const std::string& path, std::vector<std::string>& out, std::string& err) {
  std::ifstream f(path, std::ios::binary);
  if (!f) { err = "cannot open " + path; return false; }
  std::unordered_set<std::string> seen;
  std::string line;
  bool first = true;
  while (std::getline(f, line)) {
    if (first) {
      first = false;
      if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
          static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF)
        line.erase(0, 3);
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    if (seen.insert(line).second) out.push_back(line);
  }
  return true;
}

// Seeded random subset of `count` titles (partial Fisher-Yates); caller checks count <= all.size().
inline std::vector<std::string> pick_titles(const std::vector<std::string>& all, std::size_t count, std::uint64_t seed) {
  std::vector<std::string> v = all;
  std::mt19937_64 rng(seed * 0x9e3779b97f4a7c15ULL + 12345);
  for (std::size_t i = 0; i < count; ++i) {
    std::size_t j = i + static_cast<std::size_t>(rng() % (v.size() - i));
    std::swap(v[i], v[j]);
  }
  v.resize(count);
  return v;
}

// ---------------------------------------------------------------- Zipf
class Zipf {
  std::vector<double> cdf_;
  std::size_t n_;
 public:
  Zipf(std::size_t n, double s) : n_(n) {
    if (s > 0.0 && n > 0) {
      cdf_.resize(n);
      double acc = 0.0;
      for (std::size_t i = 0; i < n; ++i) { acc += std::pow(static_cast<double>(i + 1), -s); cdf_[i] = acc; }
      for (double& c : cdf_) c /= acc;
    }
  }
  std::size_t sample(std::mt19937_64& r) const {
    if (cdf_.empty()) return static_cast<std::size_t>(r() % n_);
    const double u = u01(r);
    std::size_t i = static_cast<std::size_t>(std::upper_bound(cdf_.begin(), cdf_.end(), u) - cdf_.begin());
    return i < n_ ? i : n_ - 1;
  }
};

inline bool parse_dist(const std::string& name, double& s) {
  if (name == "uniform") { s = 0.0; return true; }
  if (name.size() > 4 && name.compare(0, 4, "zipf") == 0) {
    char* end = nullptr;
    s = std::strtod(name.c_str() + 4, &end);
    return end && *end == '\0' && s > 0.0;
  }
  return false;
}

// ---------------------------------------------------------------- lookup workloads
template <class K> struct Workload {
  std::string dist;                // "uniform", "zipf0.99", ...
  int hit = 100;                   // percent of lookups for keys that ARE in the table
  std::vector<Ref<K>> ops;
  std::uint64_t expected_hits = 0; // verified after every timed pass
};

// live/absent are the keys currently in / not in the table. Popularity rank -> key is a fixed random
// permutation, so "hot" keys are random keys (not the first inserted, not the smallest integers).
template <class K>
std::vector<Workload<K>> make_workloads(const std::vector<Ref<K>>& live, const std::vector<Ref<K>>& absent,
                                        const std::vector<std::string>& dists, const std::vector<int>& hits,
                                        std::size_t ops, std::uint64_t seed) {
  std::mt19937_64 prng(seed);
  std::vector<Ref<K>> L = live, A = absent;
  shuffle_vec(L, prng);
  shuffle_vec(A, prng);
  std::vector<Workload<K>> out;
  for (const std::string& dn : dists) {
    double s = 0.0;
    if (!parse_dist(dn, s)) throw std::invalid_argument("bad distribution: " + dn);
    const Zipf zl(L.size(), s), za(A.size(), s);
    for (int h : hits) {
      Workload<K> w;
      w.dist = dn;
      w.hit = h;
      w.ops.resize(ops);
      std::mt19937_64 r(seed_of(dn, seed * 131 + static_cast<std::uint64_t>(h)));
      for (std::size_t i = 0; i < ops; ++i) {
        const bool is_hit = h >= 100 ? true : (h <= 0 ? false : (r() % 100) < static_cast<std::uint64_t>(h));
        if (is_hit) { w.ops[i] = L[zl.sample(r)]; ++w.expected_hits; }
        else        { w.ops[i] = A[za.sample(r)]; }
      }
      out.push_back(std::move(w));
    }
  }
  return out;
}

}  // namespace hp
