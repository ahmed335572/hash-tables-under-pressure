// src/alloc_counter.cpp -- replaces global operator new/delete to count requested bytes.
// Linked into every executable. Covers std::allocator users (STL, Abseil, tsl, libcuckoo).
#include "hp/common.hpp"
#include <cstdint>
#include <cstdlib>
#include <new>

namespace hp::mem {
static Stats g{0, 0, 0, 0};
Stats snapshot() noexcept { return g; }
void reset_peak() noexcept { g.peak_bytes = g.live_bytes; }
}  // namespace hp::mem

namespace {
constexpr std::size_t kHdr = 16;

void* hp_alloc(std::size_t n, std::size_t align) {
  if (align < kHdr) align = kHdr;  // align is a power of two by contract
  void* raw = std::malloc(n + align + kHdr);
  if (!raw) throw std::bad_alloc();
  std::uintptr_t p = (reinterpret_cast<std::uintptr_t>(raw) + kHdr + align - 1) &
                     ~static_cast<std::uintptr_t>(align - 1);
  auto* h = reinterpret_cast<std::uintptr_t*>(p) - 2;
  h[0] = reinterpret_cast<std::uintptr_t>(raw);
  h[1] = n;
  auto& g = hp::mem::g;
  g.live_bytes += n;
  if (g.live_bytes > g.peak_bytes) g.peak_bytes = g.live_bytes;
  ++g.allocs;
  return reinterpret_cast<void*>(p);
}

void hp_free(void* p) noexcept {
  if (!p) return;
  auto* h = static_cast<std::uintptr_t*>(p) - 2;
  auto& g = hp::mem::g;
  g.live_bytes -= h[1];
  ++g.frees;
  std::free(reinterpret_cast<void*>(h[0]));
}
}  // namespace

// Every global allocation/deallocation form is replaced, otherwise sanitizer runtimes
// (or libstdc++/MSVC defaults) would pair our allocations with a foreign free().
void* operator new(std::size_t n) { return hp_alloc(n, 0); }
void* operator new[](std::size_t n) { return hp_alloc(n, 0); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { try { return hp_alloc(n, 0); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { try { return hp_alloc(n, 0); } catch (...) { return nullptr; } }
void* operator new(std::size_t n, std::align_val_t a) { return hp_alloc(n, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return hp_alloc(n, static_cast<std::size_t>(a)); }
void* operator new(std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept { try { return hp_alloc(n, static_cast<std::size_t>(a)); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept { try { return hp_alloc(n, static_cast<std::size_t>(a)); } catch (...) { return nullptr; } }

void operator delete(void* p) noexcept { hp_free(p); }
void operator delete[](void* p) noexcept { hp_free(p); }
void operator delete(void* p, std::size_t) noexcept { hp_free(p); }
void operator delete[](void* p, std::size_t) noexcept { hp_free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { hp_free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { hp_free(p); }
void operator delete(void* p, std::align_val_t) noexcept { hp_free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { hp_free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { hp_free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { hp_free(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { hp_free(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { hp_free(p); }
