# Datasets Guide — Hash Tables Under Pressure (Team Nexora)

## Key Families Required by Study
1. **Uniform 64-bit integers:** Generated deterministically with a fixed seed (`[PENDING REAL TRACE GENERATION]`).
2. **Sequential integers:** Contiguous or strided integer keys (`[PENDING REAL TRACE GENERATION]`).
3. **English Wikipedia titles:** Real English Wikipedia title strings (`[PENDING REAL DOWNLOAD/PREPROCESSING]`).
4. **Arabic Wikipedia titles:** Real Arabic Wikipedia title strings (`[PENDING REAL DOWNLOAD/PREPROCESSING]`).

## Immediate Local Sample
A small sample file is provided at `datasets/sample/sample_keys.txt` so basic tests and scripts can be verified immediately without downloading large dumps.

## Attribution & Checksums
- Raw external dumps belong under `datasets/raw/` and processed splits under `datasets/processed/` (both ignored by `.gitignore`).
- Record exact download URLs, dates, SHA-256 checksums, and preprocessing steps here once real datasets are fetched.
