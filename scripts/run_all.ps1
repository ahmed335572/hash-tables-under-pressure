# Full experiment with one command (hours; plug in the charger, Best Performance, close other apps).
# powershell -ExecutionPolicy Bypass -File scripts\run_all.ps1
param([string]$Msys = "C:\msys64", [string]$DumpDate = "20261201")
$ErrorActionPreference = "Stop"
Set-Location (Split-Path $PSScriptRoot -Parent)
$env:PATH = "$Msys\ucrt64\bin;$env:PATH"
function Run { param([string]$Exe, [string[]]$A) & $Exe @A; if ($LASTEXITCODE -ne 0) { throw "$Exe failed ($LASTEXITCODE)" } }
function Build { param([string]$Dir, [string[]]$Extra)
  Run cmake (@("-S", ".", "-B", $Dir, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release") + $Extra)
  Run cmake @("--build", $Dir)
  Run ".\$Dir\hp_tests.exe" @("$Dir/correctness.ok")
}
function Bench { param([string]$Dir, [string]$Out, [string[]]$A)
  Run ".\$Dir\hp_bench.exe" (@("--stamp", "$Dir/correctness.ok", "--out", "$raw/$Out", "--overwrite") + $A)
}
$raw = "results/raw/full"
New-Item -ItemType Directory -Force $raw, results, figures | Out-Null

# skipped pip install
if (-not (Test-Path datasets/processed/arwiki_titles.txt)) {
  Run python @("scripts/get_datasets.py", "--date", $DumpDate)
}
Build "build" @()

# 1) tuning on TRAINING seed 1000 only
foreach ($k in 100, 500, 2000) {
  Bench "build" "tune_k$k.csv" @("--tables", "cuckoo_variants", "--kicks", "$k", "--seed", "1000", "--tag", "tune_k$k",
    "--keytypes", "u64_uniform,u64_seq", "--exp", "static,churn", "--loads", "0.7,0.85",
    "--churn-loads", "0.85", "--cycles", "0,1,5", "--no-latency")
}
Run python @("scripts/analyze.py", "--in", $raw, "--tune")
$t = Get-Content results/tuning.json -Raw | ConvertFrom-Json
$tuned = @("--cuckoo-b", "$($t.cuckoo_b)", "--kicks", "$($t.kicks)")

# 2) main run (held-out seed 1)
Bench "build" "main.csv" (@("--profile", "core") + $tuned)

# 3) ablations: hash function, then SIMD vs scalar
Bench "build" "abl_hash.csv" (@("--tables", "libs,defaulthash", "--keytypes", "u64_uniform,u64_seq", "--exp", "static",
  "--loads", "0.7,0.85", "--no-latency") + $tuned)
Build "build_scalar" @("-DCMAKE_CXX_FLAGS=-DHP_SWISS_SCALAR")
$simd = @("--tables", "swiss", "--exp", "static", "--no-latency")
Bench "build" "abl_simd_on.csv" ($simd + @("--tag", "swiss_simd"))
Bench "build_scalar" "abl_simd_off.csv" ($simd + @("--tag", "swiss_scalar"))

# 4) probe counts (instrumented build, never used for timing; counts are deterministic, 1 rep is enough)
Build "build_instr" @("-DHP_INSTRUMENT=ON")
Bench "build_instr" "probes.csv" (@("--tables", "custom", "--exp", "static,churn", "--reps", "1", "--no-latency") + $tuned)

# 5) statistics + tables + figures
Run python @("scripts/analyze.py", "--in", $raw)
