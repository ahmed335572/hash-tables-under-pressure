# Project Proposal: Hash Tables Under Pressure

- **Course:** Introduction to Algorithms
- **Instructor:** Dr. Fatma M. Talaat
- **Institution:** Kafr El-Sheikh University — Faculty of Artificial Intelligence
- **Academic Year:** 2026–2027
- **Team Name:** Nexora

## 1. Research Question (One Sentence)
How do separate chaining, linear probing (tombstones and backward-shift), Robin Hood hashing, Swiss-style hashing, and cuckoo hashing compare in throughput, latency, and memory footprint at high load factors and under skewed lookups, and how does sustained insert/delete churn alter this comparison?

## 2. Scope and Design Choices
- **Algorithms (6 Custom Implementations):** Separate Chaining, Linear Probing with Tombstones, Linear Probing with Backward-Shift Deletion, Robin Hood Hashing, Swiss-style Hashing, and Cuckoo Hashing.
- **Optional Library Baselines:** `std::unordered_map`, Abseil `flat_hash_map`, `tsl::robin_map`, and `libcuckoo` (when built with `-DHP_WITH_LIBS=ON` and available dependencies; `libcuckoo` single-threaded measurement documented as a concurrent table run on one thread).
- **Key Families:** Uniform 64-bit integers, sequential integers, English Wikipedia titles, and Arabic Wikipedia titles (with a small sample set in `datasets/sample/` for immediate local verification).
- **Experimental Factors:**
  - Load factors: `0.50`, `0.70`, `0.80`, `0.85` (higher loads only where supported).
  - Lookup distributions: Uniform, Zipf `0.8`, Zipf `0.99`, Zipf `1.2`.
  - Hit ratios: `100%`, `50%`, `0%`.
  - Churn cycles: Fresh (`0`), `1`, `2`, `5`, `10`, `20` cycles (each cycle performs `n` delete/insert pairs keeping live count constant).
- **Methodology & Statistics:** Warm-up runs, at least 5 repetitions per configuration, median with IQR/min–max, memory tracking (`alloc_counter.cpp` for requested bytes, plus OS working set where applicable), probe counts (`-DHP_INSTRUMENT=ON`), sanitizer checks (`ASan`/`UBSan`), and paired Wilcoxon signed-rank tests with Holm correction (`[PENDING REAL MEASUREMENT]` until full benchmark runs complete).

## 3. Team Members & Responsibilities (Nexora)
| # | Member Name | Planned Responsibility | Status |
| :---: | :--- | :--- | :--- |
| 1 | أحمد الشحات حماد عبدالرحمن | Core harness, custom hash tables, test/benchmark execution, and repository integration | Active |
| 2 | محمود كرم عبد الفتاح محمد فايد | Algorithm implementation review, load-factor experiments, and documentation support | Assigned |
| 3 | محمد كامل عبدالله لبيب | Dataset preparation (synthetic & Wikipedia titles) and lookup distribution/churn traces | Assigned |
| 4 | فارس محمد العزازي السيد | Statistical analysis pipeline (Wilcoxon & Holm), plots, and result verification | Assigned |
| 5 | يوسف محمد محمد مسلم أيوب | LIPIcs paper drafting, presentation structure, and submission review | Assigned |

## 4. Compliance Checklist
- [x] One-sentence research question defined
- [x] Project structure, `CMakeLists.txt`, `common.hpp`, and `alloc_counter.cpp` initialized
- [ ] Full correctness test suite (differential, randomized, invariants, collision/deletion-heavy) verified with sanitizers
- [ ] Full benchmark matrix executed across all key types, load factors, Zipf distributions, hit ratios, and churn cycles
- [ ] Statistical significance (Wilcoxon + Holm), scaling plots, and ablations generated from real runs
- [ ] Complete 8–12 page LIPIcs paper (excluding references and appendix) and 10-minute presentation finalized and uploaded to Google Drive
