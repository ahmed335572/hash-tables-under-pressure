# Quick end-to-end check (numbers are NOT for the paper).
# Run from the project root: powershell -ExecutionPolicy Bypass -File scripts\run_pilot.ps1
param([string]$Msys = "C:\msys64")
$ErrorActionPreference = "Stop"
Set-Location (Split-Path $PSScriptRoot -Parent)
$env:PATH = "$Msys\ucrt64\bin;$env:PATH"
function Run { param([string]$Exe, [string[]]$A) & $Exe @A; if ($LASTEXITCODE -ne 0) { throw "$Exe failed ($LASTEXITCODE)" } }

Run cmake @("-S", ".", "-B", "build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release")
Run cmake @("--build", "build")
Run ".\build\hp_tests.exe" @("build/correctness.ok")
Run python @("scripts/get_datasets.py", "--sample")
$bench = ".\build\hp_bench.exe"
Run $bench @("--profile", "pilot", "--stamp", "build/correctness.ok", "--out", "results/raw/pilot/main.csv", "--overwrite")
Run $bench @("--profile", "pilot", "--stamp", "build/correctness.ok", "--out", "results/raw/pilot/main.csv",
             "--keytypes", "str_en,str_ar", "--log2-slots", "13", "--exp", "static,churn",
             "--en-titles", "datasets/sample/en_titles.txt", "--ar-titles", "datasets/sample/ar_titles.txt")
Run python @("scripts/analyze.py", "--in", "results/raw/pilot", "--out", "results/pilot", "--figs", "figures/pilot")
