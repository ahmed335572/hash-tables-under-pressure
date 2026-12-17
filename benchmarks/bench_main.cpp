// benchmarks/bench_main.cpp -- experiment driver.
// Refuses to run unless the correctness stamp from THIS build exists (see hp_tests).
#include "hp/adapters.hpp"
#include "hp/build_info.hpp"
#include "hp/harness.hpp"
#include "hp/tables.hpp"
#include "hp/traces.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <thread>

using namespace hp;

// ---------------------------------------------------------------- registry
template <class K> struct Entry {
  std::string name, group, hash;
  std::function<bool(Job<K>&, int, Csv&, const Ctx&)> run_static;
  std::function<bool(Job<K>&, int, bool, Csv&, const Ctx&)> run_churn;
};

template <class K, class T> Entry<K> make_entry(const char* name, const char* group, const char* hash) {
  Entry<K> e;
  e.name = name; e.group = group; e.hash = hash;
  e.run_static = [](Job<K>& j, int rep, Csv& c, const Ctx& cx) { return run_static_rep<T, K>(j, rep, c, cx); };
  e.run_churn = [](Job<K>& j, int rep, bool lat, Csv& c, const Ctx& cx) { return run_churn_rep<T, K>(j, rep, lat, c, cx); };
  return e;
}

template <class K> std::vector<Entry<K>> registry(const Config& cfg) {
  std::vector<Entry<K>> r;
  r.push_back(make_entry<K, ChainingTable<K>>("chaining", "custom", "common"));
  r.push_back(make_entry<K, LPTombstoneTable<K>>("lp_tombstone", "custom", "common"));
  r.push_back(make_entry<K, LPBackshiftTable<K>>("lp_backshift", "custom", "common"));
  r.push_back(make_entry<K, RobinHoodTable<K>>("robin_hood", "custom", "common"));
  r.push_back(make_entry<K, SwissTable<K>>("swiss", "custom", "common"));
  if (cfg.cuckoo_b == 2) r.push_back(make_entry<K, CuckooTable<K, 2>>("cuckoo", "custom", "common"));
  else if (cfg.cuckoo_b == 8) r.push_back(make_entry<K, CuckooTable<K, 8>>("cuckoo", "custom", "common"));
  else r.push_back(make_entry<K, CuckooTable<K, 4>>("cuckoo", "custom", "common"));
  r.push_back(make_entry<K, CuckooTable<K, 2>>("cuckoo_b2", "cuckoo_variants", "common"));
  r.push_back(make_entry<K, CuckooTable<K, 4>>("cuckoo_b4", "cuckoo_variants", "common"));
  r.push_back(make_entry<K, CuckooTable<K, 8>>("cuckoo_b8", "cuckoo_variants", "common"));
  r.push_back(make_entry<K, StdUnorderedAdapter<K>>("std_unordered_map", "libs", "common"));
  r.push_back(make_entry<K, StdUnorderedAdapter<K, std::hash<K>>>("std_unordered_map+defaulthash", "defaulthash", "default"));
#ifdef HP_HAVE_LIBS
  r.push_back(make_entry<K, AbslFlatAdapter<K>>("absl_flat_hash_map", "libs", "common"));
  r.push_back(make_entry<K, TslRobinAdapter<K>>("tsl_robin_map", "libs", "common"));
  r.push_back(make_entry<K, LibcuckooAdapter<K>>("libcuckoo", "libs", "common"));
  r.push_back(make_entry<K, AbslFlatAdapter<K, absl::Hash<K>>>("absl_flat_hash_map+defaulthash", "defaulthash", "default"));
  r.push_back(make_entry<K, TslRobinAdapter<K, std::hash<K>>>("tsl_robin_map+defaulthash", "defaulthash", "default"));
  r.push_back(make_entry<K, LibcuckooAdapter<K, std::hash<K>>>("libcuckoo+defaulthash", "defaulthash", "default"));
#endif
  return r;
}

// "all" = custom+libs, "everything" = every registered entry; otherwise group or table names.
template <class K> std::vector<Entry<K>> select_entries(const std::vector<Entry<K>>& all, const std::vector<std::string>& want) {
  std::vector<Entry<K>> out;
  for (const auto& e : all) {
    bool take = false;
    for (const auto& w : want)
      if (w == e.name || w == e.group || w == "everything" || (w == "all" && (e.group == "custom" || e.group == "libs"))) take = true;
    if (take) out.push_back(e);
  }
  for (const auto& w : want) {
    bool known = (w == "all" || w == "everything");
    for (const auto& e : all) if (w == e.name || w == e.group) known = true;
    if (!known) std::fprintf(stderr, "WARNING: unknown table/group '%s' (ignored)\n", w.c_str());
  }
  return out;
}

// ---------------------------------------------------------------- key universes
struct TitleCache {
  std::map<std::string, std::vector<std::string>> m;
  const std::vector<std::string>* get(const std::string& path, std::string& err) {
    auto it = m.find(path);
    if (it != m.end()) return &it->second;
    std::vector<std::string> v;
    if (!read_titles(path, v, err)) return nullptr;
    std::fprintf(stderr, "  loaded %llu unique titles from %s\n", static_cast<unsigned long long>(v.size()), path.c_str());
    return &(m[path] = std::move(v));
  }
};

static bool make_universe(const Config& cfg, const std::string& kt, std::size_t count, std::vector<std::uint64_t>& out,
                          TitleCache&, std::string&) {
  out = make_u64_universe(kt == "u64_seq", count, cfg.seed);
  return true;
}
static bool make_universe(const Config& cfg, const std::string& kt, std::size_t count, std::vector<std::string>& out,
                          TitleCache& cache, std::string& err) {
  const std::string& path = kt == "str_en" ? cfg.en_titles : cfg.ar_titles;
  const std::vector<std::string>* all = cache.get(path, err);
  if (!all) return false;
  if (all->size() < count) {
    err = path + " has " + std::to_string(all->size()) + " unique titles, need " + std::to_string(count) +
          " (lower --slots or --loads)";
    return false;
  }
  out = pick_titles(*all, count, cfg.seed);
  return true;
}

// ---------------------------------------------------------------- job runner
template <class K>
void run_job(Job<K>& job, const std::vector<Entry<K>>& entries, const char* experiment, Csv& csv, const Config& cfg) {
  std::vector<char> alive(entries.size(), 1);
  const auto t0 = Clock::now();
  for (int rep = -1; rep < cfg.reps; ++rep) {  // rep -1 = warm-up, discarded
    std::vector<std::size_t> order(entries.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::mt19937_64 orng(cfg.seed * 977 + static_cast<std::uint64_t>(rep + 1));
    shuffle_vec(order, orng);  // table order differs per rep (fixed seed) to spread drift
    for (std::size_t e : order) {
      if (!alive[e]) continue;
      Ctx cx{experiment, cfg.tag.c_str(), entries[e].name.c_str(), entries[e].hash.c_str(), job.keytype.c_str(),
             job.slots, job.load, job.n, job.seed};
      bool ok;
      if (std::strcmp(experiment, "churn") == 0) {
        ok = entries[e].run_churn(job, rep, false, csv, cx);
        if (ok && cfg.latency && rep >= 0) ok = entries[e].run_churn(job, rep, true, csv, cx);
      } else {
        ok = entries[e].run_static(job, rep, csv, cx);
      }
      if (!ok) {
        alive[e] = 0;
        std::fprintf(stderr, "    ! %s FAILED (recorded in CSV as status/failed)\n", entries[e].name.c_str());
      }
    }
    csv.flush();
    std::fprintf(stderr, "    rep %d/%d done (%.0f s elapsed)\n", rep + 1, cfg.reps, secs(t0, Clock::now()));
  }
}

template <class K>
void run_config(const Config& cfg, const TscCal& cal, Csv& csv, const std::string& kt, TitleCache& cache,
                const std::vector<Entry<K>>& entries, const char* experiment, std::size_t slots, double load,
                const std::vector<std::string>& dists, const std::vector<int>& hits, const std::vector<int>& cycles,
                bool latency) {
  const std::size_t n = static_cast<std::size_t>(load * static_cast<double>(slots));
  std::fprintf(stderr, "[%s] %s  slots=%llu load=%.2f n=%llu\n", experiment, kt.c_str(),
               static_cast<unsigned long long>(slots), load, static_cast<unsigned long long>(n));
  std::vector<K> uni;
  std::string err;
  if (!make_universe(cfg, kt, 2 * n, uni, cache, err)) {
    std::fprintf(stderr, "  SKIPPED: %s\n", err.c_str());
    return;
  }
  std::fprintf(stderr, "  generating traces...\n");
  auto job = build_job<K>(cfg, cal, kt, std::move(uni), slots, load, dists, hits, cycles, latency);
  run_job<K>(*job, entries, experiment, csv, cfg);
}

template <class K>
void bench_keytype(const Config& cfg, const TscCal& cal, Csv& csv, const std::string& kt, TitleCache& cache) {
  const auto all = registry<K>(cfg);
  const auto entries = select_entries<K>(all, cfg.tables);
  if (entries.empty()) { std::fprintf(stderr, "no tables selected\n"); return; }
  for (const std::string& ex : cfg.exps) {
    if (ex == "static") {
      for (double load : cfg.loads)
        run_config<K>(cfg, cal, csv, kt, cache, entries, "static", cfg.slots, load, cfg.dists, cfg.hits, {0}, true);
    } else if (ex == "churn") {
      for (double load : cfg.churn_loads)
        run_config<K>(cfg, cal, csv, kt, cache, entries, "churn", cfg.slots, load, cfg.churn_dists, cfg.churn_hits,
                      cfg.cycles, true);
    } else if (ex == "scaling") {
      if (kt != "u64_uniform") continue;  // scaling experiment: integers only
      for (int lg = cfg.scale_min; lg <= cfg.scale_max; ++lg)
        run_config<K>(cfg, cal, csv, kt, cache, entries, "scaling", static_cast<std::size_t>(1) << lg, cfg.scale_load,
                      {"uniform"}, {100, 0}, {0}, false);
    } else {
      std::fprintf(stderr, "WARNING: unknown experiment '%s'\n", ex.c_str());
    }
  }
}

// ---------------------------------------------------------------- CLI
static std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> v;
  std::stringstream ss(s);
  std::string t;
  while (std::getline(ss, t, ',')) if (!t.empty()) v.push_back(t);
  return v;
}
static std::vector<double> split_d(const std::string& s) { std::vector<double> v; for (auto& x : split(s)) v.push_back(std::stod(x)); return v; }
static std::vector<int> split_i(const std::string& s) { std::vector<int> v; for (auto& x : split(s)) v.push_back(std::stoi(x)); return v; }

static bool apply_profile(Config& c, const std::string& p) {
  c.profile = p;
  c.tables = {"custom", "libs"};
  c.dists = {"uniform", "zipf0.8", "zipf0.99", "zipf1.2"};
  c.hits = {100, 50, 0};
  c.churn_dists = {"uniform", "zipf0.99"};
  c.churn_hits = {100, 0};
  if (p == "pilot") {
    c.slots = 1 << 16; c.ops = 1 << 18; c.lat_ops = 1 << 16; c.reps = 5;
    c.loads = {0.5, 0.85}; c.churn_loads = {0.85}; c.cycles = {0, 1, 2};
    c.dists = {"uniform", "zipf0.99"}; c.hits = {100, 0};
    c.keytypes = {"u64_uniform", "u64_seq"};
    c.exps = {"static", "churn"};
    c.scale_min = 14; c.scale_max = 18;
  } else if (p == "core" || p == "full") {
    c.slots = 1 << 19; c.ops = 1 << 20; c.lat_ops = 1 << 18; c.reps = 5;
    c.loads = {0.5, 0.7, 0.8, 0.85}; c.churn_loads = {0.7, 0.85}; c.cycles = {0, 1, 2, 5, 10, 20};
    c.keytypes = {"u64_uniform", "u64_seq", "str_en", "str_ar"};
    c.exps = {"static", "churn", "scaling"};
    if (p == "full") { c.churn_dists = c.dists; c.churn_hits = c.hits; }
  } else {
    return false;
  }
  return true;
}

static void usage() {
  std::puts(
      "hp_bench [--profile pilot|core|full] [--stamp FILE | --allow-unverified] [--out CSV] [--tag NAME]\n"
      "  --exp static,churn,scaling        --keytypes u64_uniform,u64_seq,str_en,str_ar\n"
      "  --tables custom,libs,defaulthash,cuckoo_variants,all,everything,<table names>\n"
      "  --loads 0.5,0.7  --churn-loads 0.7,0.85  --cycles 0,1,2,5,10,20\n"
      "  --dists uniform,zipf0.8,zipf0.99,zipf1.2  --hits 100,50,0  --churn-dists ...  --churn-hits ...\n"
      "  --slots N | --log2-slots K   --ops N   --lat-ops N   --reps N   --seed N\n"
      "  --scale-min K --scale-max K --scale-load X   --kicks N --cuckoo-b 2|4|8\n"
      "  --en-titles FILE --ar-titles FILE   --no-latency   --overwrite");
}

static bool parse_args(int argc, char** argv, Config& c) {
  std::string prof = "core";
  for (int i = 1; i + 1 < argc; ++i) if (!std::strcmp(argv[i], "--profile")) prof = argv[i + 1];
  if (!apply_profile(c, prof)) { std::fprintf(stderr, "unknown profile '%s'\n", prof.c_str()); return false; }
  try {
    for (int i = 1; i < argc; ++i) {
      const std::string a = argv[i];
      auto val = [&]() -> std::string {
        if (i + 1 >= argc) throw std::runtime_error("missing value for " + a);
        return argv[++i];
      };
      if (a == "--help" || a == "-h") { usage(); return false; }
      else if (a == "--profile") val();
      else if (a == "--out") c.out = val();
      else if (a == "--tag") c.tag = val();
      else if (a == "--stamp") c.stamp = val();
      else if (a == "--en-titles") c.en_titles = val();
      else if (a == "--ar-titles") c.ar_titles = val();
      else if (a == "--exp") c.exps = split(val());
      else if (a == "--keytypes") c.keytypes = split(val());
      else if (a == "--tables") c.tables = split(val());
      else if (a == "--dists") c.dists = split(val());
      else if (a == "--churn-dists") c.churn_dists = split(val());
      else if (a == "--loads") c.loads = split_d(val());
      else if (a == "--churn-loads") c.churn_loads = split_d(val());
      else if (a == "--hits") c.hits = split_i(val());
      else if (a == "--churn-hits") c.churn_hits = split_i(val());
      else if (a == "--cycles") c.cycles = split_i(val());
      else if (a == "--slots") c.slots = static_cast<std::size_t>(std::stoull(val()));
      else if (a == "--log2-slots") c.slots = static_cast<std::size_t>(1) << std::stoi(val());
      else if (a == "--ops") c.ops = static_cast<std::size_t>(std::stoull(val()));
      else if (a == "--lat-ops") c.lat_ops = static_cast<std::size_t>(std::stoull(val()));
      else if (a == "--reps") c.reps = std::stoi(val());
      else if (a == "--seed") c.seed = std::stoull(val());
      else if (a == "--scale-min") c.scale_min = std::stoi(val());
      else if (a == "--scale-max") c.scale_max = std::stoi(val());
      else if (a == "--scale-load") c.scale_load = std::stod(val());
      else if (a == "--kicks") c.kicks = std::stoi(val());
      else if (a == "--cuckoo-b") c.cuckoo_b = std::stoi(val());
      else if (a == "--no-latency") c.latency = false;
      else if (a == "--allow-unverified") c.allow_unverified = true;
      else if (a == "--overwrite") c.overwrite = true;
      else throw std::runtime_error("unknown option " + a);
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "argument error: %s\n", e.what());
    return false;
  }
  // validation
  if (c.reps < 5) std::fprintf(stderr, "WARNING: --reps %d < 5 violates the course requirement (use only for debugging)\n", c.reps);
  for (double l : c.loads) if (l <= 0 || l >= 0.99) { std::fprintf(stderr, "bad load %.2f\n", l); return false; }
  for (double l : c.churn_loads) if (l <= 0 || l >= 0.99) { std::fprintf(stderr, "bad load %.2f\n", l); return false; }
  for (int h : c.hits) if (h < 0 || h > 100) { std::fprintf(stderr, "bad hit %d\n", h); return false; }
  for (int h : c.churn_hits) if (h < 0 || h > 100) { std::fprintf(stderr, "bad hit %d\n", h); return false; }
  for (auto* v : {&c.dists, &c.churn_dists}) for (auto& d : *v) { double s; if (!parse_dist(d, s)) { std::fprintf(stderr, "bad distribution '%s'\n", d.c_str()); return false; } }
  if (c.cuckoo_b != 2 && c.cuckoo_b != 4 && c.cuckoo_b != 8) { std::fprintf(stderr, "--cuckoo-b must be 2, 4 or 8\n"); return false; }
  return true;
}

static bool verify_stamp(const Config& cfg, std::string& why) {
  std::ifstream f(cfg.stamp);
  if (!f) { why = "stamp file not found: " + cfg.stamp + " (run hp_tests <stamp> first)"; return false; }
  std::string line;
  std::getline(f, line);
  const std::string expect = std::string(" | ") + HP_COMPILER_ID + " " + HP_COMPILER_VERSION + " | " + HP_CXX_FLAGS;
  if (line.compare(0, 4, "PASS") != 0) { why = "stamp does not start with PASS"; return false; }
  if (line.find(expect) == std::string::npos) { why = "stamp was produced by a different build (compiler/flags differ): " + line; return false; }
  return true;
}

static void write_meta(const Config& cfg, const TscCal& cal, bool verified, int argc, char** argv) {
  std::FILE* f = std::fopen((cfg.out + ".meta.txt").c_str(), "ab");
  if (!f) return;
  std::fprintf(f, "==== run ====\ncommand:");
  for (int i = 0; i < argc; ++i) std::fprintf(f, " %s", argv[i]);
  std::fprintf(f, "\nbuilt: %s %s\n", __DATE__, __TIME__);
  std::fprintf(f, "compiler: %s %s | build type: %s\nflags: %s\n", HP_COMPILER_ID, HP_COMPILER_VERSION, HP_BUILD_TYPE, HP_CXX_FLAGS);
  std::fprintf(f, "cpu: %s | logical cores: %u\n", cpu_brand().c_str(), std::thread::hardware_concurrency());
  std::fprintf(f, "tsc: %.4f ticks/ns | timer overhead: %.1f ticks = %.1f ns (subtracted from latencies)\n",
               cal.ticks_per_ns, cal.overhead_ticks, cal.overhead_ticks / cal.ticks_per_ns);
#ifdef HP_SWISS_SIMD
  std::fprintf(f, "swiss: SSE2 group match\n");
#else
  std::fprintf(f, "swiss: scalar group match\n");
#endif
  std::fprintf(f, "instrumented: %d | correctness stamp verified: %d\n", kInstrument ? 1 : 0, verified ? 1 : 0);
  std::fprintf(f, "profile=%s slots=%llu ops=%llu lat_ops=%llu reps=%d seed=%llu kicks=%d cuckoo_b=%d latency=%d\n\n",
               cfg.profile.c_str(), static_cast<unsigned long long>(cfg.slots), static_cast<unsigned long long>(cfg.ops),
               static_cast<unsigned long long>(cfg.lat_ops), cfg.reps, static_cast<unsigned long long>(cfg.seed),
               cfg.kicks, cfg.cuckoo_b, cfg.latency ? 1 : 0);
  std::fclose(f);
}

int main(int argc, char** argv) {
  Config cfg;
  if (!parse_args(argc, argv, cfg)) return 2;
  if (kInstrument && cfg.tag.find("instr") == std::string::npos) cfg.tag = cfg.tag.empty() ? "instr" : "instr_" + cfg.tag;

  const std::string bt = HP_BUILD_TYPE;
  if (bt != "Release" && bt != "RelWithDebInfo")
    std::fprintf(stderr, "WARNING: build type is '%s' -- timings from this build are NOT valid. Use Release.\n", bt.c_str());
  if (kInstrument) std::fprintf(stderr, "NOTE: instrumented build -- use it for probe counts only, never for timing.\n");

  bool verified = false;
  if (cfg.allow_unverified) {
    std::fprintf(stderr, "WARNING: --allow-unverified: correctness stamp NOT checked (pilot/debug only)\n");
  } else {
    std::string why;
    if (!verify_stamp(cfg, why)) { std::fprintf(stderr, "REFUSING TO BENCHMARK: %s\n", why.c_str()); return 3; }
    verified = true;
  }

  std::error_code ec;
  const std::filesystem::path outp(cfg.out);
  if (outp.has_parent_path()) std::filesystem::create_directories(outp.parent_path(), ec);
  if (cfg.overwrite) { std::filesystem::remove(outp, ec); std::filesystem::remove(cfg.out + ".meta.txt", ec); }
  else if (std::filesystem::exists(outp, ec)) std::fprintf(stderr, "NOTE: %s exists; rows will be APPENDED (use --overwrite to start fresh)\n", cfg.out.c_str());

  Csv csv;
  if (!csv.open(cfg.out)) { std::fprintf(stderr, "cannot open %s\n", cfg.out.c_str()); return 4; }
  std::fprintf(stderr, "calibrating timer...\n");
  const TscCal cal = calibrate_tsc();
  std::fprintf(stderr, "  %.3f ticks/ns, timer overhead %.1f ns\n", cal.ticks_per_ns, cal.overhead_ticks / cal.ticks_per_ns);
  write_meta(cfg, cal, verified, argc, argv);

  TitleCache cache;
  for (const std::string& kt : cfg.keytypes) {
    if (kt == "u64_uniform" || kt == "u64_seq") bench_keytype<std::uint64_t>(cfg, cal, csv, kt, cache);
    else if (kt == "str_en" || kt == "str_ar") bench_keytype<std::string>(cfg, cal, csv, kt, cache);
    else std::fprintf(stderr, "WARNING: unknown keytype '%s'\n", kt.c_str());
  }
  csv.close();
  std::fprintf(stderr, "done -> %s\n", cfg.out.c_str());
  return 0;
}
