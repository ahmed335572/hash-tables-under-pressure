# Presentation Outline — Hash Tables Under Pressure (Team Nexora)
- **Duration:** 10 minutes presentation + 5 minutes Q&A
- **Structure:** 5 equal parts (~2 minutes each)

## Part 1 (0:00–2:00): Problem & One-Sentence Research Question
- Why hash table performance diverges from textbook $O(1)$ expectations under high load, skew, and churn.
- One-sentence research question and key scope (6 custom designs + optional library baselines, 4 key families).

## Part 2 (2:00–4:00): Algorithms & Engineering Choices
- Separate chaining, LP with tombstones, LP with backward-shift, Robin Hood, Swiss-style, and cuckoo hashing.
- Shared hashing (`mix64` / `hash_bytes`), fixed/controlled capacity behavior, and allocation tracking (`alloc_counter.cpp`).

## Part 3 (4:00–6:00): Experimental Design & Correctness Rigor
- Load factors (`0.50` to `0.85`), Zipf distributions (`0.8`, `0.99`, `1.2`), hit ratios (`100%`, `50%`, `0%`), and churn (`0` to `20` cycles).
- Correctness first (differential, randomized, invariants, collision/deletion stress, sanitizers) + warm-up, 5+ reps, median + IQR/min--max, Wilcoxon + Holm.

## Part 4 (6:00–8:00): Results & Main Findings [PENDING REAL MEASUREMENT]
- `[PENDING REAL MEASUREMENT]`: Throughput, p50/p99 latency, bytes/element, probe counts, scaling curves, and ablations from completed benchmark runs.
- `[PENDING REAL MEASUREMENT]`: Highlight statistically significant differences (`p < 0.05` after Holm correction) and avoid claiming unverified numbers.

## Part 5 (8:00–10:00): Concrete Case Analysis, Limitations & Conclusion
- `[PENDING REAL MEASUREMENT]`: At least three concrete instance cases showing where specific designs win or degrade.
- Honest limitations (hardware/environment scope, allocator metadata vs. requested bytes, single-thread constraints) and direct answer to the research question.

## Anticipated Instructor Questions & Technical Answers
1. **Why test churn cycles in addition to load factor and Zipf skew?**
   - Sustained delete/insert churn exposes tombstone buildup, shift overhead, and relocation chains that do not appear in static fill-and-query benchmarks.
2. **Why measure both probe counts (`HP_INSTRUMENT`) and wall-clock time/latency?**
   - Probe count reflects algorithmic steps, while wall-clock time and tail latency capture cache locality, branch behavior, and memory allocation overhead.
3. **Why separate training tuning from held-out evaluation?**
   - Tuning cutoffs or parameters on training instances and evaluating on held-out seeds/instances prevents overfitting and keeps performance claims credible.
4. **What does a non-significant Wilcoxon test after Holm correction mean?**
   - It means the observed difference across instances is not statistically distinguishable from noise under the multiple-comparison threshold, so we do not claim a win.
