// include/hp/harness.hpp -- timing, latency, memory, CSV output, and the per-table experiment runners.
// Output is LONG-format CSV: one row per (run, rep, cycle, workload, metric).
#pragma once
#include "hp/common.hpp"
#include "hp/traces.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#else
#include <cpuid.h>
#include <x86intrin.h>
#endif

namespace hp {

using Clock = std::chrono::steady_clock;
inline double secs(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double>(b - a).count(); }

#ifdef HP_INSTRUMENT
constexpr bool kInstrument = true;
inline std::uint64_t probes_now() { return g_probes; }
#else
constexpr bool kInstrument = false;
inline std::uint64_t probes_now() { return 0; }
#endif

// ---------------------------------------------------------------- configuration
struct Config {
  std::string profile = "core", out = "results/raw/bench.csv", tag;
  std::string stamp = "build/correctness.ok";
  std::string en_titles = "datasets/processed/enwiki_titles.txt";
  std::string ar_titles = "datasets/processed/arwiki_titles.txt";
  std::vector<std::string> exps, keytypes, tables, dists, churn_dists;
  std::vector<double> loads, churn_loads;
  std::vector<int> hits, churn_hits, cycles;
  std::size_t slots = 1 << 19, ops = 1 << 20, lat_ops = 1 << 18;
  int reps = 5, scale_min = 14, scale_max = 24, kicks = 500, cuckoo_b = 4;
  std::uint64_t seed = 1;
  double scale_load = 0.70;
  bool allow_unverified = false, latency = true, overwrite = false;
};

// ---------------------------------------------------------------- timers
inline std::uint64_t tsc_fenced() {
  _mm_lfence();
  const std::uint64_t t = __rdtsc();
  _mm_lfence();
  return t;
}
struct TscCal { double ticks_per_ns = 1.0; double overhead_ticks = 0.0; };
inline TscCal calibrate_tsc() {
  TscCal c;
  const auto t0 = Clock::now();
  const std::uint64_t a = tsc_fenced();
  while (secs(t0, Clock::now()) < 0.2) {}
  const std::uint64_t b = tsc_fenced();
  const auto t1 = Clock::now();
  c.ticks_per_ns = static_cast<double>(b - a) / (secs(t0, t1) * 1e9);
  std::vector<std::uint32_t> d(100000);
  for (auto& x : d) { const std::uint64_t s = tsc_fenced(); const std::uint64_t e = tsc_fenced(); x = static_cast<std::uint32_t>(e - s); }
  std::nth_element(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(d.size() / 2), d.end());
  c.overhead_ticks = d[d.size() / 2];
  return c;
}

struct LatStats { double p50 = 0, p99 = 0, p999 = 0, max = 0, mean = 0; };  // nanoseconds
inline LatStats lat_stats(std::vector<std::uint32_t>& v, std::size_t cnt, double tpn) {
  LatStats s;
  if (cnt == 0) return s;
  std::sort(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(cnt));
  auto q = [&](double p) {
    std::size_t i = static_cast<std::size_t>(p * static_cast<double>(cnt));
    if (i >= cnt) i = cnt - 1;
    return static_cast<double>(v[i]) / tpn;
  };
  s.p50 = q(0.50); s.p99 = q(0.99); s.p999 = q(0.999);
  s.max = static_cast<double>(v[cnt - 1]) / tpn;
  double sum = 0;
  for (std::size_t i = 0; i < cnt; ++i) sum += static_cast<double>(v[i]);
  s.mean = sum / static_cast<double>(cnt) / tpn;
  return s;
}

// ---------------------------------------------------------------- system info
inline std::uint64_t os_peak_kb() {  // PROCESS-wide peak working set (meaningful with one table per process)
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS pmc;
  if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return static_cast<std::uint64_t>(pmc.PeakWorkingSetSize / 1024);
  return 0;
#else
  std::FILE* f = std::fopen("/proc/self/status", "r");
  if (!f) return 0;
  char line[256];
  unsigned long long v = 0;
  while (std::fgets(line, sizeof line, f))
    if (std::strncmp(line, "VmHWM:", 6) == 0) { std::sscanf(line + 6, "%llu", &v); break; }
  std::fclose(f);
  return static_cast<std::uint64_t>(v);
#endif
}

inline std::string cpu_brand() {
  char b[49] = {0};
#if defined(_MSC_VER) && !defined(__clang__)
  int r[4];
  for (int i = 0; i < 3; ++i) { __cpuid(r, static_cast<int>(0x80000002u + i)); std::memcpy(b + 16 * i, r, 16); }
#else
  unsigned a, bb, c, d;
  for (unsigned i = 0; i < 3; ++i) {
    if (!__get_cpuid(0x80000002u + i, &a, &bb, &c, &d)) break;
    std::memcpy(b + 16 * i, &a, 4); std::memcpy(b + 16 * i + 4, &bb, 4);
    std::memcpy(b + 16 * i + 8, &c, 4); std::memcpy(b + 16 * i + 12, &d, 4);
  }
#endif
  return std::string(b);
}

// ---------------------------------------------------------------- CSV (fprintf only: no operator new)
struct Ctx {
  const char* experiment; const char* tag; const char* table; const char* hash; const char* keytype;
  std::size_t slots; double load; std::size_t n; std::uint64_t seed;
};

inline std::string csv_clean(const char* s) {
  std::string r(s ? s : "");
  for (char& c : r) if (c == '"' || c == '\n' || c == '\r' || c == ',') c = '\'';
  return r;
}

class Csv {
  std::FILE* f_ = nullptr;
 public:
  bool open(const std::string& path) {
    f_ = std::fopen(path.c_str(), "ab");
    if (!f_) return false;
    std::fseek(f_, 0, SEEK_END);
    if (std::ftell(f_) == 0)
      std::fputs("experiment,tag,table,hash,keytype,slots_req,load_req,n,seed,rep,cycle,dist,hit,phase,metric,value,note\n", f_);
    return true;
  }
  void row(const Ctx& c, int rep, int cycle, const char* dist, int hit, const char* phase, const char* metric,
           double value, const char* note = "") {
    std::fprintf(f_, "%s,%s,%s,%s,%s,%llu,%.2f,%llu,%llu,%d,%d,%s,%d,%s,%s,%.10g,\"%s\"\n", c.experiment, c.tag,
                 c.table, c.hash, c.keytype, static_cast<unsigned long long>(c.slots), c.load,
                 static_cast<unsigned long long>(c.n), static_cast<unsigned long long>(c.seed), rep, cycle, dist,
                 hit, phase, metric, value, note);
  }
  void flush() { if (f_) std::fflush(f_); }
  void close() { if (f_) { std::fclose(f_); f_ = nullptr; } }
};

inline void emit_rate(Csv& csv, const Ctx& cx, int rep, int cycle, const char* dist, int hit, const char* phase,
                      double ops, double sec) {
  csv.row(cx, rep, cycle, dist, hit, phase, "ns_per_op", sec * 1e9 / ops);
  csv.row(cx, rep, cycle, dist, hit, phase, "mops", ops / sec / 1e6);
}
inline void emit_lat(Csv& csv, const Ctx& cx, int rep, int cycle, const char* dist, int hit, const char* phase,
                     const LatStats& s) {
  csv.row(cx, rep, cycle, dist, hit, phase, "p50_ns", s.p50);
  csv.row(cx, rep, cycle, dist, hit, phase, "p99_ns", s.p99);
  csv.row(cx, rep, cycle, dist, hit, phase, "p999_ns", s.p999);
  csv.row(cx, rep, cycle, dist, hit, phase, "max_ns", s.max);
  csv.row(cx, rep, cycle, dist, hit, phase, "mean_ns", s.mean);
}

// ---------------------------------------------------------------- job: all traces for one (keytype, slots, load)
template <class K> struct Checkpoint { int cycle = 0; std::vector<Workload<K>> wl; };

template <class K> struct Job {
  std::string keytype;
  std::size_t slots = 0, n = 0;
  double load = 0;
  std::uint64_t seed = 1;
  int maxc = 0;
  bool do_latency = true;
  const Config* cfg = nullptr;
  const TscCal* cal = nullptr;
  std::vector<K> universe;                // 2n distinct keys; first n start live, last n start absent
  std::vector<Ref<K>> ins_order, erase_order;
  std::vector<Ref<K>> churn_er, churn_in; // cycle c uses [(c-1)n, c*n)
  std::vector<Checkpoint<K>> ck;          // ck[0] = fresh table; then one per requested churn cycle
  std::vector<std::uint32_t> lat_buf, lat_er, lat_ins;  // scratch, allocated BEFORE any table
  Job() = default;
  Job(const Job&) = delete;
  Job& operator=(const Job&) = delete;
};

template <class K>
std::unique_ptr<Job<K>> build_job(const Config& cfg, const TscCal& cal, const std::string& keytype,
                                  std::vector<K>&& universe, std::size_t slots, double load,
                                  const std::vector<std::string>& dists, const std::vector<int>& hits,
                                  const std::vector<int>& cycles_in, bool latency) {
  auto job = std::make_unique<Job<K>>();
  job->cfg = &cfg; job->cal = &cal; job->keytype = keytype;
  job->slots = slots; job->load = load; job->seed = cfg.seed; job->do_latency = latency;
  job->n = static_cast<std::size_t>(load * static_cast<double>(slots));
  const std::size_t n = job->n;
  job->universe = std::move(universe);
  if (job->universe.size() < 2 * n) throw std::runtime_error("universe smaller than 2n");

  std::vector<Ref<K>> live, absent;
  live.reserve(n); absent.reserve(n);
  for (std::size_t i = 0; i < n; ++i) live.push_back(RefT<K>::make(job->universe[i]));
  for (std::size_t i = 0; i < n; ++i) absent.push_back(RefT<K>::make(job->universe[n + i]));

  std::mt19937_64 rng(cfg.seed * 7919 + 1);
  job->ins_order = live;   shuffle_vec(job->ins_order, rng);
  job->erase_order = live; shuffle_vec(job->erase_order, rng);

  std::vector<int> cyc = cycles_in;
  cyc.push_back(0);
  std::sort(cyc.begin(), cyc.end());
  cyc.erase(std::unique(cyc.begin(), cyc.end()), cyc.end());
  job->maxc = cyc.back();

  {
    Checkpoint<K> c0;
    c0.cycle = 0;
    c0.wl = make_workloads<K>(live, absent, dists, hits, cfg.ops, cfg.seed * 31);
    job->ck.push_back(std::move(c0));
  }
  if (job->maxc > 0) {  // simulate the churn once: every op deletes a random live key, inserts the oldest deleted one
    std::vector<Ref<K>> lv = live;
    std::deque<Ref<K>> ab(absent.begin(), absent.end());
    std::mt19937_64 cr(cfg.seed * 104729 + 7);
    job->churn_er.reserve(static_cast<std::size_t>(job->maxc) * n);
    job->churn_in.reserve(static_cast<std::size_t>(job->maxc) * n);
    std::size_t ci = 1;
    for (int c = 1; c <= job->maxc; ++c) {
      for (std::size_t j = 0; j < n; ++j) {
        const std::size_t idx = static_cast<std::size_t>(cr() % lv.size());
        const Ref<K> k = lv[idx];
        lv[idx] = lv.back();
        lv.pop_back();
        ab.push_back(k);
        const Ref<K> nk = ab.front();
        ab.pop_front();
        lv.push_back(nk);
        job->churn_er.push_back(k);
        job->churn_in.push_back(nk);
      }
      if (ci < cyc.size() && cyc[ci] == c) {
        std::vector<Ref<K>> av(ab.begin(), ab.end());
        Checkpoint<K> ckp;
        ckp.cycle = c;
        ckp.wl = make_workloads<K>(lv, av, dists, hits, cfg.ops, cfg.seed * 31 + static_cast<std::uint64_t>(c));
        job->ck.push_back(std::move(ckp));
        ++ci;
      }
    }
    job->lat_er.assign(n, 0);
    job->lat_ins.assign(n, 0);
  }
  job->lat_buf.assign(std::min(cfg.lat_ops, cfg.ops), 0);
  return job;
}

// ---------------------------------------------------------------- per-table runners
template <class T, class = void> struct HasKicks : std::false_type {};
template <class T> struct HasKicks<T, std::void_t<decltype(std::declval<T&>().max_kicks)>> : std::true_type {};
template <class T> void configure_table(T& t, const Config& cfg) {
  if constexpr (HasKicks<T>::value) t.max_kicks = static_cast<std::uint32_t>(cfg.kicks);
  else { (void)t; (void)cfg; }
}

template <class T, class K>
inline void lookup_pass(const T& t, const std::vector<Ref<K>>& ops, std::uint64_t& hits, std::uint64_t& chk) {
  std::uint64_t h = 0, c = 0;
  for (const auto& r : ops) {
    const Val* p = t.find(RefT<K>::get(r));
    const std::uint64_t v = p ? *p : 0;  // branch-free: hit ratio must not change the loop's branch behaviour
    h += (p != nullptr);
    c += v;
  }
  hits = h; chk = c;
}

template <class K> bool is_lat_workload(const Workload<K>& w) {
  return (w.dist == "uniform" || w.dist == "zipf0.99") && (w.hit == 100 || w.hit == 0);
}

// One lookup at a time, fenced rdtsc around each; timer overhead subtracted. Not used for throughput.
template <class T, class K>
LatStats lookup_latency(const T& t, const Workload<K>& w, Job<K>& job) {
  const std::size_t L = std::min(job.lat_buf.size(), w.ops.size());
  const std::uint32_t ov = static_cast<std::uint32_t>(job.cal->overhead_ticks);
  std::uint64_t acc = 0;
  for (std::size_t i = 0; i < L; ++i) {
    const K& k = RefT<K>::get(w.ops[i]);
    const std::uint64_t a = tsc_fenced();
    const Val* p = t.find(k);
    acc += p ? *p : 0;
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const std::uint64_t b = tsc_fenced();
    const std::uint32_t d = static_cast<std::uint32_t>(b - a);
    job.lat_buf[i] = d > ov ? d - ov : 0;
  }
  sink(acc);
  return lat_stats(job.lat_buf, L, job.cal->ticks_per_ns);
}

// Memory/size/rebuild rows + every lookup workload of this checkpoint (throughput, probes, latency).
template <class T, class K>
void report_state(const T& t, Job<K>& job, int rep, int cycle, const Checkpoint<K>& ck, const mem::Stats& m0,
                  Csv& csv, const Ctx& cx) {
  const mem::Stats m1 = mem::snapshot();  // first thing: nothing of ours has allocated since the build
  const bool rec = rep >= 0;
  if (rec) {
    const double live = static_cast<double>(m1.live_bytes - m0.live_bytes);
    csv.row(cx, rep, cycle, "-", -1, "mem", "live_bytes", live);
    csv.row(cx, rep, cycle, "-", -1, "mem", "peak_bytes", static_cast<double>(m1.peak_bytes - m0.live_bytes));
    csv.row(cx, rep, cycle, "-", -1, "mem", "bytes_per_elem", live / static_cast<double>(t.size()));
    csv.row(cx, rep, cycle, "-", -1, "mem", "slots_actual", static_cast<double>(t.slots()));
    csv.row(cx, rep, cycle, "-", -1, "mem", "load_actual", static_cast<double>(t.size()) / static_cast<double>(t.slots()));
    csv.row(cx, rep, cycle, "-", -1, "mem", "rebuilds", static_cast<double>(t.rebuilds));
    csv.row(cx, rep, cycle, "-", -1, "mem", "os_peak_kb", static_cast<double>(os_peak_kb()));
  }
  const bool lat_on = job.do_latency && job.cfg->latency;
  for (const auto& w : ck.wl) {
    std::uint64_t hits = 0, chk = 0;
    const std::uint64_t p0 = probes_now();
    const auto a = Clock::now();
    lookup_pass<T, K>(t, w.ops, hits, chk);
    const auto b = Clock::now();
    const std::uint64_t pr = probes_now() - p0;
    sink(chk);
    if (hits != w.expected_hits) throw std::runtime_error("lookup returned a wrong number of hits");
    if (rec) {
      emit_rate(csv, cx, rep, cycle, w.dist.c_str(), w.hit, "lookup", static_cast<double>(w.ops.size()), secs(a, b));
      if (kInstrument)
        csv.row(cx, rep, cycle, w.dist.c_str(), w.hit, "lookup", "probes_per_op",
                static_cast<double>(pr) / static_cast<double>(w.ops.size()));
    }
    if (rec && lat_on && is_lat_workload(w))
      emit_lat(csv, cx, rep, cycle, w.dist.c_str(), w.hit, "lat_lookup", lookup_latency<T, K>(t, w, job));
  }
}

// rep < 0 = warm-up run: executed, nothing recorded (except failures).
template <class T, class K>
bool run_static_rep(Job<K>& job, int rep, Csv& csv, const Ctx& cx) {
  const bool rec = rep >= 0;
  const std::size_t n = job.n;
  try {
    mem::reset_peak();
    const mem::Stats m0 = mem::snapshot();
    T t(job.slots);
    configure_table(t, *job.cfg);
    const std::uint64_t p0 = probes_now();
    const auto a = Clock::now();
    std::uint64_t fresh = 0;
    for (std::size_t i = 0; i < n; ++i) fresh += t.insert(RefT<K>::get(job.ins_order[i]), static_cast<Val>(i)) ? 1 : 0;
    const auto b = Clock::now();
    const std::uint64_t pr = probes_now() - p0;
    if (fresh != n || t.size() != n) throw std::runtime_error("insert count mismatch");
    if (rec) {
      emit_rate(csv, cx, rep, 0, "-", -1, "insert", static_cast<double>(n), secs(a, b));
      if (kInstrument) csv.row(cx, rep, 0, "-", -1, "insert", "probes_per_op", static_cast<double>(pr) / static_cast<double>(n));
    }
    report_state<T, K>(t, job, rep, 0, job.ck[0], m0, csv, cx);

    const auto s = Clock::now();
    std::uint64_t ok = 0;
    for (std::size_t i = 0; i < n; ++i) ok += t.erase(RefT<K>::get(job.erase_order[i])) ? 1 : 0;
    const auto e = Clock::now();
    if (ok != n || t.size() != 0) throw std::runtime_error("erase count mismatch");
    if (rec) emit_rate(csv, cx, rep, 0, "-", -1, "erase", static_cast<double>(n), secs(s, e));
    return true;
  } catch (const std::exception& ex) {
    csv.row(cx, rep, 0, "-", -1, "status", "failed", 1.0, csv_clean(ex.what()).c_str());
    return false;
  }
}

// lat_mode=false: throughput run (whole-cycle timers, memory, lookups at checkpoints).
// lat_mode=true : separate run with per-operation timers for insert/erase latency at checkpoint cycles.
template <class T, class K>
bool run_churn_rep(Job<K>& job, int rep, bool lat_mode, Csv& csv, const Ctx& cx) {
  const bool rec = rep >= 0;
  const std::size_t n = job.n;
  int cur = 0;
  try {
    mem::reset_peak();
    const mem::Stats m0 = mem::snapshot();
    T t(job.slots);
    configure_table(t, *job.cfg);
    {
      const auto a = Clock::now();
      std::uint64_t fresh = 0;
      for (std::size_t i = 0; i < n; ++i) fresh += t.insert(RefT<K>::get(job.ins_order[i]), static_cast<Val>(i)) ? 1 : 0;
      const auto b = Clock::now();
      if (fresh != n || t.size() != n) throw std::runtime_error("insert count mismatch");
      if (rec && !lat_mode) emit_rate(csv, cx, rep, 0, "-", -1, "insert", static_cast<double>(n), secs(a, b));
    }
    if (!lat_mode) report_state<T, K>(t, job, rep, 0, job.ck[0], m0, csv, cx);

    Val ctr = static_cast<Val>(n);
    std::size_t ckpos = 1;
    const std::uint32_t ov = static_cast<std::uint32_t>(job.cal->overhead_ticks);
    for (int c = 1; c <= job.maxc; ++c) {
      cur = c;
      const std::size_t off = static_cast<std::size_t>(c - 1) * n;
      const bool is_ck = ckpos < job.ck.size() && job.ck[ckpos].cycle == c;
      std::uint64_t bad = 0;
      if (!lat_mode) {
        const auto a = Clock::now();
        for (std::size_t j = 0; j < n; ++j) {
          bad += t.erase(RefT<K>::get(job.churn_er[off + j])) ? 0 : 1;
          bad += t.insert(RefT<K>::get(job.churn_in[off + j]), ++ctr) ? 0 : 1;
        }
        const auto b = Clock::now();
        if (bad || t.size() != n) throw std::runtime_error("churn op failed or live count drifted");
        if (rec) emit_rate(csv, cx, rep, c, "-", -1, "churn", 2.0 * static_cast<double>(n), secs(a, b));
        if (is_ck) report_state<T, K>(t, job, rep, c, job.ck[ckpos], m0, csv, cx);
      } else if (is_ck && rec) {
        for (std::size_t j = 0; j < n; ++j) {
          const K& ek = RefT<K>::get(job.churn_er[off + j]);
          const K& ik = RefT<K>::get(job.churn_in[off + j]);
          const std::uint64_t x0 = tsc_fenced();
          const bool o1 = t.erase(ek);
          std::atomic_signal_fence(std::memory_order_seq_cst);
          const std::uint64_t x1 = tsc_fenced();
          const bool o2 = t.insert(ik, ++ctr);
          std::atomic_signal_fence(std::memory_order_seq_cst);
          const std::uint64_t x2 = tsc_fenced();
          bad += (o1 ? 0 : 1) + (o2 ? 0 : 1);
          const std::uint32_t d1 = static_cast<std::uint32_t>(x1 - x0), d2 = static_cast<std::uint32_t>(x2 - x1);
          job.lat_er[j] = d1 > ov ? d1 - ov : 0;
          job.lat_ins[j] = d2 > ov ? d2 - ov : 0;
        }
        if (bad || t.size() != n) throw std::runtime_error("churn op failed or live count drifted");
        emit_lat(csv, cx, rep, c, "-", -1, "lat_erase", lat_stats(job.lat_er, n, job.cal->ticks_per_ns));
        emit_lat(csv, cx, rep, c, "-", -1, "lat_insert", lat_stats(job.lat_ins, n, job.cal->ticks_per_ns));
      } else {
        for (std::size_t j = 0; j < n; ++j) {
          bad += t.erase(RefT<K>::get(job.churn_er[off + j])) ? 0 : 1;
          bad += t.insert(RefT<K>::get(job.churn_in[off + j]), ++ctr) ? 0 : 1;
        }
        if (bad || t.size() != n) throw std::runtime_error("churn op failed or live count drifted");
      }
      if (is_ck) ++ckpos;
    }
    return true;
  } catch (const std::exception& ex) {
    csv.row(cx, rep, cur, "-", -1, "status", "failed", 1.0, csv_clean(ex.what()).c_str());
    return false;
  }
}

}  // namespace hp
