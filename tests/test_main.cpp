// tests/test_main.cpp -- correctness suite. NOTHING is benchmarked unless this passes.
// Reference: std::unordered_map. Usage: hp_tests [--quick] [stamp_file]
//   --quick     skip the 2^19-slot scale tests (use for sanitizer builds)
//   stamp_file  written only when ALL tests pass (the benchmark runner requires it)
#include "hp/adapters.hpp"
#include "hp/build_info.hpp"
#include "hp/tables.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

using namespace hp;

struct TestFailure { std::string msg; };
#define CHECK(c) do { if (!(c)) throw TestFailure{std::string(#c) + " (line " + std::to_string(__LINE__) + ")"}; } while (0)

static int g_pass = 0, g_fail = 0;
static bool g_quick = false;

static void run_test(const std::string& label, const std::function<void()>& fn) {
  try { fn(); ++g_pass; std::printf("[ ok ] %s\n", label.c_str()); }
  catch (const TestFailure& e) { ++g_fail; std::printf("[FAIL] %s: %s\n", label.c_str(), e.msg.c_str()); }
  catch (const std::exception& e) { ++g_fail; std::printf("[FAIL] %s: exception: %s\n", label.c_str(), e.what()); }
  std::fflush(stdout);
}

// ---------- key generators (injective: gen(i) != gen(j) for i != j)
template <class K> using Gen = std::function<K(std::size_t)>;
template <class K> struct KeySet { std::string name; Gen<K> gen; };

static std::vector<KeySet<std::uint64_t>> keysets_u64() {
  return {{"uniform", [](std::size_t i) { return mix64(2 * i + 1); }},
          {"sequential", [](std::size_t i) { return static_cast<std::uint64_t>(i); }}};
}
static std::vector<KeySet<std::string>> keysets_str() {
  return {{"strings", [](std::size_t i) -> std::string {
    switch (i % 4) {
      case 0: return "Title_" + std::to_string(i);                                      // short (SSO)
      case 1: return "Some_longer_article_title_about_hashing_" + std::to_string(i);   // heap string
      case 2: return "\xD9\x85\xD8\xB5\xD8\xB1_" + std::to_string(i);                  // Arabic UTF-8 bytes
      default: return i == 3 ? std::string() : std::string(1, static_cast<char>('a' + i % 26)) + std::to_string(i);
    }
  }}};
}

template <std::size_t M> struct ModHash {  // only M distinct hash values: collision-heavy
  std::size_t operator()(std::uint64_t k) const noexcept { return static_cast<std::size_t>(mix64(k % M)); }
};

template <class T> static void inv(const T& t) {
  if (const char* m = t.check_invariants()) throw TestFailure{std::string("invariant violated: ") + m};
}

// ---------- 1. randomized differential test against std::unordered_map
template <class T, class K>
static void differential(std::size_t slots, double load, const Gen<K>& gen, std::size_t ops, std::uint64_t seed) {
  T t(slots);
  const std::size_t target = static_cast<std::size_t>(load * static_cast<double>(t.slots()));
  std::vector<K> uni;
  for (std::size_t i = 0; i < 2 * target + 16; ++i) uni.push_back(gen(i));
  std::unordered_map<K, Val> ref;
  std::mt19937_64 rng(seed);
  for (std::size_t op = 0; op < ops + target; ++op) {
    const K& k = uni[rng() % uni.size()];
    unsigned c = static_cast<unsigned>(rng() % 100);
    Val v = rng();
    bool filling = ref.size() < target;
    if (filling ? c < 60 : c < 10) {
      if (!filling && !ref.count(k)) continue;  // at target load: overwrite only
      bool a = t.insert(k, v);
      bool b = ref.insert_or_assign(k, v).second;
      CHECK(a == b);
    } else if (c < (filling ? 70u : 55u)) {
      CHECK(t.erase(k) == (ref.erase(k) > 0));
    } else {
      const Val* p = t.find(k);
      auto it = ref.find(k);
      CHECK((p != nullptr) == (it != ref.end()));
      if (p) CHECK(*p == it->second);
    }
    if (op % 4096 == 0) inv(t);
  }
  CHECK(t.size() == ref.size());
  inv(t);
  std::size_t cnt = 0;
  t.for_each([&](const K& k, Val v) {
    ++cnt;
    auto it = ref.find(k);
    CHECK(it != ref.end() && it->second == v);
  });
  CHECK(cnt == ref.size());
  for (const K& k : uni) {
    const Val* p = t.find(k);
    auto it = ref.find(k);
    CHECK((p != nullptr) == (it != ref.end()));
    if (p) CHECK(*p == it->second);
  }
}

// ---------- 2. churn: n delete/insert pairs per cycle, live count stays constant (the study's workload)
template <class T, class K>
static void churn(std::size_t slots, double load, const Gen<K>& gen, int cycles, std::uint64_t seed, T* out = nullptr) {
  (void)out;
  T t(slots);
  const std::size_t n = static_cast<std::size_t>(load * static_cast<double>(t.slots()));
  std::vector<K> uni;
  for (std::size_t i = 0; i < 2 * n; ++i) uni.push_back(gen(i));
  std::vector<K> live(uni.begin(), uni.begin() + static_cast<std::ptrdiff_t>(n));
  std::deque<K> absent(uni.begin() + static_cast<std::ptrdiff_t>(n), uni.end());
  std::unordered_map<K, Val> ref;
  Val ctr = 0;
  for (const K& k : live) { CHECK(t.insert(k, ++ctr)); ref[k] = ctr; }
  std::mt19937_64 rng(seed);
  for (int c = 1; c <= cycles; ++c) {
    for (std::size_t j = 0; j < n; ++j) {
      std::size_t idx = rng() % live.size();
      K k = live[idx];
      live[idx] = live.back();
      live.pop_back();
      CHECK(t.erase(k));
      ref.erase(k);
      absent.push_back(k);
      K nk = absent.front();
      absent.pop_front();
      CHECK(t.insert(nk, ++ctr));
      ref[nk] = ctr;
      live.push_back(nk);
    }
    CHECK(t.size() == n);
    for (const K& k : live) { const Val* p = t.find(k); CHECK(p && *p == ref[k]); }
    for (const K& k : absent) CHECK(!t.find(k));
    inv(t);
  }
}

// ---------- 3. deletion-heavy: fill, delete 95% in random order, delete rest, refill (3 rounds)
template <class T, class K>
static void deletion_heavy(std::size_t slots, double load, const Gen<K>& gen, std::uint64_t seed) {
  T t(slots);
  const std::size_t n = static_cast<std::size_t>(load * static_cast<double>(t.slots()));
  std::vector<K> uni;
  for (std::size_t i = 0; i < n; ++i) uni.push_back(gen(i));
  std::vector<std::size_t> order(n);
  for (std::size_t i = 0; i < n; ++i) order[i] = i;
  std::mt19937_64 rng(seed);
  for (Val round = 0; round < 3; ++round) {
    for (std::size_t i = 0; i < n; ++i) CHECK(t.insert(uni[i], round * 1000003 + i));
    CHECK(t.size() == n);
    inv(t);
    std::shuffle(order.begin(), order.end(), rng);
    const std::size_t cut = n * 95 / 100;
    for (std::size_t j = 0; j < cut; ++j) CHECK(t.erase(uni[order[j]]));
    inv(t);
    for (std::size_t j = 0; j < n; ++j) {
      const Val* p = t.find(uni[order[j]]);
      if (j < cut) CHECK(!p); else CHECK(p && *p == round * 1000003 + order[j]);
    }
    for (std::size_t j = cut; j < n; ++j) CHECK(t.erase(uni[order[j]]));
    CHECK(t.size() == 0);
    for (std::size_t i = 0; i < n; ++i) CHECK(!t.find(uni[i]));
    inv(t);
  }
}

// ---------- 4. edge cases
template <class T, class K>
static void edge_cases(const Gen<K>& gen) {
  T t(64);
  K a = gen(1), b = gen(2);
  CHECK(t.size() == 0);
  CHECK(!t.find(a));
  CHECK(!t.erase(a));
  CHECK(t.insert(a, 1));
  CHECK(!t.insert(a, 2));  // duplicate: overwrite, report "not new"
  CHECK(t.size() == 1);
  CHECK(t.find(a) && *t.find(a) == 2);
  CHECK(!t.find(b));
  CHECK(t.insert(b, 3));
  CHECK(t.erase(a));
  CHECK(!t.find(a) && t.find(b) && *t.find(b) == 3);
  CHECK(!t.erase(a));
  CHECK(t.insert(a, 9) && *t.find(a) == 9 && t.size() == 2);
  for (std::size_t i = 0; i < 40; ++i) t.insert(gen(i), 100 + i);  // includes the empty-string key for strings
  for (std::size_t i = 0; i < 40; ++i) { const Val* p = t.find(gen(i)); CHECK(p && *p == 100 + i); }
  for (std::size_t i = 0; i < 40; ++i) CHECK(t.erase(gen(i)));
  t.erase(a); t.erase(b);
  CHECK(t.size() == 0);
  inv(t);
}

// ---------- 5. fill straight to a high load and read everything back
template <class T, class K>
static void fill_to_load(std::size_t slots, double load, const Gen<K>& gen) {
  T t(slots);
  const std::size_t n = static_cast<std::size_t>(load * static_cast<double>(t.slots()));
  for (std::size_t i = 0; i < n; ++i) CHECK(t.insert(gen(i), i));
  CHECK(t.size() == n);
  for (std::size_t i = 0; i < n; ++i) { const Val* p = t.find(gen(i)); CHECK(p && *p == i); }
  for (std::size_t i = n; i < n + 2000; ++i) CHECK(!t.find(gen(i)));
  inv(t);
}

template <class T, class K>
static void suite(const std::string& name, const std::vector<KeySet<K>>& keysets) {
  for (const auto& ks : keysets) {
    const std::string p = name + "/" + ks.name + "/";
    run_test(p + "edge_cases", [&] { edge_cases<T, K>(ks.gen); });
    for (double load : {0.5, 0.85}) {
      run_test(p + "differential@" + std::to_string(load).substr(0, 4),
               [&] { differential<T, K>(1 << 12, load, ks.gen, 120000, 11); });
      run_test(p + "churn x4@" + std::to_string(load).substr(0, 4),
               [&] { churn<T, K>(1 << 12, load, ks.gen, 4, 12); });
    }
    run_test(p + "deletion_heavy@0.70", [&] { deletion_heavy<T, K>(1 << 12, 0.70, ks.gen, 13); });
    run_test(p + "fill_to_load@0.85 (2^16)", [&] { fill_to_load<T, K>(1 << 16, 0.85, ks.gen); });
    if (!g_quick && std::is_same<K, std::uint64_t>::value)
      run_test(p + "fill_to_load@0.85 (2^19)", [&] { fill_to_load<T, K>(1 << 19, 0.85, ks.gen); });
  }
}

template <class K>
static void all_tables(const std::vector<KeySet<K>>& ks) {
  suite<ChainingTable<K>, K>("chaining", ks);
  suite<LPTombstoneTable<K>, K>("lp_tombstone", ks);
  suite<LPBackshiftTable<K>, K>("lp_backshift", ks);
  suite<RobinHoodTable<K>, K>("robin_hood", ks);
  suite<SwissTable<K>, K>("swiss", ks);
  suite<CuckooTable<K, 4>, K>("cuckoo_b4", ks);
  suite<CuckooTable<K, 8>, K>("cuckoo_b8", ks);
  // library adapters (same tests: checks OUR adapters and the pre-sizing assumptions)
  suite<StdUnorderedAdapter<K>, K>("std_unordered_map", ks);
  suite<StdUnorderedAdapter<K, std::hash<K>>, K>("std_unordered_map+defaulthash", ks);
#ifdef HP_HAVE_LIBS
  suite<AbslFlatAdapter<K>, K>("absl_flat_hash_map", ks);
  suite<AbslFlatAdapter<K, absl::Hash<K>>, K>("absl_flat_hash_map+defaulthash", ks);
  suite<TslRobinAdapter<K>, K>("tsl_robin_map", ks);
  suite<TslRobinAdapter<K, std::hash<K>>, K>("tsl_robin_map+defaulthash", ks);
  suite<LibcuckooAdapter<K>, K>("libcuckoo", ks);
  for (const auto& s : ks) {
    run_test("cuckoo_b2/" + s.name + "/edge_cases", [&] { edge_cases<CuckooTable<K, 2>, K>(s.gen); });
    for (double load : {0.5, 0.80}) {
      const std::string at = "@" + std::to_string(load).substr(0, 4);
      run_test("cuckoo_b2/" + s.name + "/differential" + at, [&] { differential<CuckooTable<K, 2>, K>(1 << 12, load, s.gen, 120000, 11); });
      run_test("cuckoo_b2/" + s.name + "/churn x4" + at, [&] { churn<CuckooTable<K, 2>, K>(1 << 12, load, s.gen, 4, 12); });
    }
  }
#ifdef HP_HAVE_LIBS
  suite<LibcuckooAdapter<K, std::hash<K>>, K>("libcuckoo+defaulthash", ks);
#endif

#endif
}

// ---------- collision-heavy and code-path coverage tests (custom tables)
static void collision_and_path_tests() {
  auto seq = keysets_u64()[1].gen;
  // heavy: only 61 distinct hash values, ~3 keys per value
  run_test("collision(61)/chaining", [&] { differential<ChainingTable<std::uint64_t, ModHash<61>>, std::uint64_t>(1 << 10, 0.2, seq, 60000, 21); });
  run_test("collision(61)/lp_tombstone", [&] { differential<LPTombstoneTable<std::uint64_t, ModHash<61>>, std::uint64_t>(1 << 10, 0.2, seq, 60000, 21); });
  run_test("collision(61)/lp_backshift", [&] { differential<LPBackshiftTable<std::uint64_t, ModHash<61>>, std::uint64_t>(1 << 10, 0.2, seq, 60000, 21); });
  run_test("collision(61)/robin_hood", [&] { differential<RobinHoodTable<std::uint64_t, ModHash<61>>, std::uint64_t>(1 << 10, 0.2, seq, 60000, 21); });
  run_test("collision(61)/swiss", [&] { differential<SwissTable<std::uint64_t, ModHash<61>>, std::uint64_t>(1 << 10, 0.2, seq, 60000, 21); });
  // moderate: 1024 distinct values, <=4 keys each, so even cuckoo (2 buckets of B slots per hash value) can hold them
  run_test("collision(1024)/cuckoo_b4", [&] { churn<CuckooTable<std::uint64_t, 4, ModHash<1024>>, std::uint64_t>(1 << 12, 0.4, seq, 4, 22); });
  run_test("collision(1024)/cuckoo_b8", [&] { churn<CuckooTable<std::uint64_t, 8, ModHash<1024>>, std::uint64_t>(1 << 12, 0.4, seq, 4, 22); });
  run_test("collision(1024)/robin_hood churn", [&] { churn<RobinHoodTable<std::uint64_t, ModHash<1024>>, std::uint64_t>(1 << 12, 0.7, seq, 4, 22); });
  run_test("collision(1024)/swiss churn", [&] { churn<SwissTable<std::uint64_t, ModHash<1024>>, std::uint64_t>(1 << 12, 0.7, seq, 4, 22); });
  // make sure the rarely-taken paths really execute (otherwise the tests above prove less than they claim)
  auto uni = keysets_u64()[0].gen;
  run_test("path: lp_tombstone in-place rebuild is exercised", [&] {
    LPTombstoneTable<std::uint64_t> t(1 << 12);
    churn<LPTombstoneTable<std::uint64_t>, std::uint64_t>(1 << 12, 0.85, uni, 4, 31);
    // churn() owns its table; replicate a short churn here to read the counter
    const std::size_t n = static_cast<std::size_t>(0.85 * t.slots());
    std::mt19937_64 rng(5);
    std::vector<std::uint64_t> live;
    for (std::size_t i = 0; i < n; ++i) { t.insert(uni(i), i); live.push_back(uni(i)); }
    std::size_t next = n;
    for (std::size_t j = 0; j < 3 * n; ++j) {
      std::size_t idx = rng() % live.size();
      CHECK(t.erase(live[idx]));
      live[idx] = uni(next++);
      CHECK(t.insert(live[idx], j));
    }
    CHECK(t.rebuilds > 0);
    CHECK(t.size() == n);
    inv(t);
  });
  run_test("path: cuckoo reseed/rebuild is exercised", [&] {
    CuckooTable<std::uint64_t, 4> t(1 << 12);
    t.max_kicks = 8;  // tiny kick budget forces failed placements -> reseed
    const std::size_t n = static_cast<std::size_t>(0.80 * t.slots());
    for (std::size_t i = 0; i < n; ++i) CHECK(t.insert(uni(i), i));
    CHECK(t.rebuilds > 0);
    for (std::size_t i = 0; i < n; ++i) { const Val* p = t.find(uni(i)); CHECK(p && *p == i); }
    CHECK(t.size() == n);
    inv(t);
  });
  run_test("path: swiss tombstone->rebuild is exercised", [&] {
    SwissTable<std::uint64_t> t(1 << 12);
    const std::size_t n = static_cast<std::size_t>(0.85 * t.slots());
    std::mt19937_64 rng(6);
    std::vector<std::uint64_t> live;
    for (std::size_t i = 0; i < n; ++i) { t.insert(uni(i), i); live.push_back(uni(i)); }
    std::size_t next = n;
    for (std::size_t j = 0; j < 3 * n; ++j) {
      std::size_t idx = rng() % live.size();
      CHECK(t.erase(live[idx]));
      live[idx] = uni(next++);
      CHECK(t.insert(live[idx], j));
    }
    CHECK(t.rebuilds > 0);
    CHECK(t.size() == n);
    inv(t);
  });
}

int main(int argc, char** argv) {
  const char* stamp = nullptr;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--quick")) g_quick = true;
    else stamp = argv[i];
  }
  std::printf("hp_tests | %s %s | %s | %s\n", HP_COMPILER_ID, HP_COMPILER_VERSION, HP_BUILD_TYPE, HP_CXX_FLAGS);
  auto t0 = std::chrono::steady_clock::now();
  all_tables<std::uint64_t>(keysets_u64());
  all_tables<std::string>(keysets_str());
  collision_and_path_tests();
  double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::printf("\n%d passed, %d failed (%.1f s)%s\n", g_pass, g_fail, sec, g_quick ? " [quick mode]" : "");
  if (g_fail) return 1;
  if (stamp && !g_quick) {
    std::ofstream f(stamp);
    f << "PASS " << g_pass << " tests | " << HP_COMPILER_ID << " " << HP_COMPILER_VERSION << " | " << HP_CXX_FLAGS << "\n";
  }
  return 0;
}
