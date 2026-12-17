#include "hp/common.hpp"
#include <cstdio>
#include <new>
int main() {
  const auto a = hp::mem::snapshot();
  void* volatile p = ::operator new(1000);
  const auto b = hp::mem::snapshot();
  std::printf("counted bytes = %llu (expected 1000)\n", static_cast<unsigned long long>(b.live_bytes - a.live_bytes));
  ::operator delete(p);
}
