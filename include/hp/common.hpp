// include/hp/common.hpp  -- shared hashing, probe counters, allocation stats
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

static_assert(sizeof(std::size_t) == 8, "64-bit build required");

#if defined(HP_INSTRUMENT)
namespace hp { inline std::uint64_t g_probes = 0; }
#define HP_PROBE(n) (::hp::g_probes += static_cast<std::uint64_t>(n))
#else
#define HP_PROBE(n) ((void)0)
#endif

namespace hp {

using Val = std::uint64_t;

// splitmix64 finalizer: full-avalanche 64-bit mixer.
constexpr std::uint64_t mix64(std::uint64_t x) noexcept {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

// 8 bytes per step multiply-xorshift, final mix64. Same function for every table.
inline std::uint64_t hash_bytes(const char* p, std::size_t n) noexcept {
  constexpr std::uint64_t K = 0x9fb21c651e98df25ULL;
  std::uint64_t h = 0x243f6a8885a308d3ULL ^ (static_cast<std::uint64_t>(n) * 0x9e3779b97f4a7c15ULL);
  while (n >= 8) {
    std::uint64_t w;
    std::memcpy(&w, p, 8);
    h = (h ^ w) * K;
    h ^= h >> 32;
    p += 8;
    n -= 8;
  }
  if (n) {
    std::uint64_t w = 0;
    std::memcpy(&w, p, n);
    h = (h ^ w) * K;
    h ^= h >> 32;
  }
  return mix64(h);
}

struct IntHash {
  std::size_t operator()(std::uint64_t k) const noexcept { return static_cast<std::size_t>(mix64(k)); }
};
struct StrHash {
  std::size_t operator()(const std::string& s) const noexcept {
    return static_cast<std::size_t>(hash_bytes(s.data(), s.size()));
  }
};
template <class K> struct DefaultHash;
template <> struct DefaultHash<std::uint64_t> { using type = IntHash; };
template <> struct DefaultHash<std::string> { using type = StrHash; };
template <class K> using HashOf = typename DefaultHash<K>::type;

// Prevents the optimizer from deleting lookup loops: accumulate a checksum, sink it once.
inline volatile std::uint64_t g_sink = 0;
inline void sink(std::uint64_t v) noexcept { g_sink = v; }

// Allocation statistics (requested bytes only; allocator metadata is NOT counted).
// Single-threaded harness: counters are plain integers by design.
namespace mem {
struct Stats { std::uint64_t live_bytes, peak_bytes, allocs, frees; };
Stats snapshot() noexcept;
void reset_peak() noexcept;  // peak := live
}  // namespace mem

}  // namespace hp
