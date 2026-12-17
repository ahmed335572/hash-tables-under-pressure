Hash Tables Under Pressure

Team Nexora - Introduction to Algorithms, Faculty of Artificial Intelligence, Kafr El-Sheikh University, 2026-2027.

Research Question
How do chaining, linear probing, Robin Hood, Swiss tables and cuckoo hashing compare in throughput, latency and probe counts at high load factors and under skewed lookups, and how does sustained insert/delete churn change that comparison?

What Is Compared
Our Own Implementations:
- Separate chaining
- Linear probing with tombstones
- Linear probing with backward-shift deletion
- Robin Hood hashing
- Swiss-style table (not Abseil's implementation)
- Bucketized cuckoo hashing

Library Baselines:
- std::unordered_map
- Abseil flat_hash_map 20240116.2
- tsl::robin_map 1.3.0
- libcuckoo 0.3.1 (concurrent table, driven by one thread)

Keys:
- Uniform and sequential 64-bit integers
- English Wikipedia titles
- Arabic Wikipedia titles

Requirements
- Windows 11
- MSYS2 UCRT64
- g++
- CMake
- Ninja
- Git
- Python 3
- Python dependencies: pip install -r requirements.txt

Paper Results Configuration:
- GNU 16.2.0
- Compiler flags: -O3 -DNDEBUG
- AMD Ryzen 7 7435HS

Build and Correctness Tests
Run the following commands in the MSYS2 UCRT64 shell:
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/hp_tests.exe build/correctness.ok
No benchmark runs without the correctness.ok stamp.

Reproduce
Quick Pipeline Check
Runs on a tiny synthetic sample. These numbers are NOT used in the paper.
powershell -ExecutionPolicy Bypass -File scripts\run_pilot.ps1

Full Experiment
Downloads Wikipedia titles, tunes cuckoo hashing on training seed 1000, runs the main benchmark on held-out seed 1, performs ablations, collects probe counts and generates statistical results.
The full experiment takes several hours.
powershell -ExecutionPolicy Bypass -File scripts\run_all.ps1

Regenerate Paper Tables and Figures
Regenerates every table and figure from the stored raw results without running benchmarks again.
python scripts/analyze.py --in results/raw/full --out results --figs figures
python paper/make_tables.py

Project Layout
include/hp/ - Hash tables, adapters, traces and benchmark harness
src/ - Source files
tests/ - Correctness tests
benchmarks/ - Benchmark implementations
scripts/ - Automation and analysis scripts
datasets/ - Sample datasets, sources and checksums
results/ - Raw and processed results
figures/ - Generated figures
paper/ - LIPIcs research paper and main.tex
presentation/ - Presentation files
docs/ - Documentation

Datasets
datasets/sample/ contains a small sample dataset.
To download the full Wikipedia titles, run:
python scripts/get_datasets.py --date 20261201
The datasets are obtained from Wikimedia dumps. See datasets/SOURCES.md and datasets/CHECKSUMS.sha256 for sources and checksums.

Limitations
- Experiments were conducted on a single laptop using a single thread.
- Memory consumption is NOT reported because our allocation counter recorded zero bytes under MinGW.
- Hardware cache-miss counters were not available.
- libcuckoo incurs locking overhead even when operated with a single thread.
- Additional details are provided in the research paper.

Team
Ahmed Elshahat Hammad Abdelrahman
Contribution: Hash table and benchmark harness implementation, correctness tests, benchmark execution, statistical analysis and repository maintenance.

Mahmoud Karam Abdel Fattah Mohamed Fayed
Contribution: Dataset preparation and trace generation.

Mohamed Kamel Abdallah Labib
Contribution: Literature review and related work drafting.

Fares Mohamed El-Ezzazy El-Sayed
Contribution: Result verification and figure formatting.

Youssef Mohamed Mohamed Meslem Ayoub
Contribution: Paper editing and formatting.

AI Usage
Claude (Anthropic) and Gemini (Google) were used for code drafts, debugging and text editing.
All reported measurements were produced by the authors on their own hardware.

License
MIT License. See LICENSE for details.
