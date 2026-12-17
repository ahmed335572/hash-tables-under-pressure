# Hash Tables Under Pressure

Team Nexora — Introduction to Algorithms, Faculty of Artificial Intelligence,
Kafr El-Sheikh University, 2026–2027.

**Research question.** How do chaining, linear probing, Robin Hood, Swiss tables and cuckoo
hashing compare in throughput, latency and probe counts at high load factors and under skewed
lookups, and how does sustained insert/delete churn change that comparison?

## What is compared
Our own implementations: separate chaining, linear probing (tombstones), linear probing
(backward-shift deletion), Robin Hood, a Swiss-style table (not Abseil's code), bucketized cuckoo.
Library baselines: `std::unordered_map`, Abseil `flat_hash_map` 20240116.2,
`tsl::robin_map` 1.3.0, libcuckoo 0.3.1 (concurrent table, driven by one thread).
Keys: uniform and sequential 64-bit integers, English and Arabic Wikipedia titles.

## Requirements
Windows 11, MSYS2 UCRT64 (g++, CMake, Ninja, Git), Python 3 with `pip install -r requirements.txt`.
Paper results: GNU 16.2.0, `-O3 -DNDEBUG`, AMD Ryzen 7 7435HS.

## Build and correctness tests (MSYS2 UCRT64 shell)
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ./build/hp_tests.exe build/correctness.ok
No benchmark runs without the `correctness.ok` stamp.

## Reproduce
Quick pipeline check on a tiny SYNTHETIC sample (numbers are NOT for the paper):

    powershell -ExecutionPolicy Bypass -File scripts\run_pilot.ps1

Full experiment (downloads Wikipedia titles, tunes cuckoo on training seed 1000, runs the main
benchmark on held-out seed 1, ablations, probe counts, statistics; takes hours):

    powershell -ExecutionPolicy Bypass -File scripts\run_all.ps1

Regenerate every table and figure of the paper from the stored raw results (no benchmarking):

    python scripts/analyze.py --in results/raw/full --out results --figs figures
    python paper/make_tables.py

## Layout
`include/hp/` tables, adapters, traces, harness · `src/` · `tests/` · `benchmarks/` ·
`scripts/` · `datasets/` (sample + sources + checksums) · `results/` · `figures/` ·
`paper/` (LIPIcs, `main.tex`) · `presentation/` · `docs/`

## Datasets
`datasets/sample/` is a small sample. Full titles: `python scripts/get_datasets.py --date 20261201`
(Wikimedia dumps, see `datasets/SOURCES.md` and `datasets/CHECKSUMS.sha256`).

## Limitations
Single laptop, single thread. Memory consumption is NOT reported (our allocation counter
recorded zero bytes under MinGW). No hardware cache-miss counters. libcuckoo pays locking
cost even with one thread. Details in the paper.

## Team
| Member | Contribution |
|---|---|
| أحمد الشحات حماد عبدالرحمن | Hash table and benchmark harness implementation, correctness tests, benchmark execution, statistical analysis, repository maintenance |
| محمود كرم عبد الفتاح محمد فايد | Dataset preparation and trace generation |
| محمد كامل عبدالله لبيب | Literature review and related work drafting |
| فارس محمد العزازي السيد | Result verification and figure formatting |
| يوسف محمد محمد مسلم أيوب | Paper editing and formatting |

## AI usage
Claude (Anthropic) and Gemini (Google) were used for code drafts, debugging and text editing.
All reported measurements were produced by the authors on their own hardware.

## License
MIT, see `LICENSE`.
