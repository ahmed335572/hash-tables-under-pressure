#!/usr/bin/env python3
"""Build paper/generated.tex from YOUR result files. Run from the project root:
   python paper/make_tables.py"""
import argparse, json, pathlib
import pandas as pd

ap = argparse.ArgumentParser()
ap.add_argument("--res", default="results")
ap.add_argument("--raw", default="results/raw/full")
ap.add_argument("--out", default="paper/generated.tex")
a = ap.parse_args()
res, raw = pathlib.Path(a.res), pathlib.Path(a.raw)

def esc(s):
    for x in "\\&%$#_{}":
        s = s.replace(x, r"\textbackslash{}" if x == "\\" else "\\" + x)
    return s

def macro(name, body):
    return "\\newcommand{\\%s}{%%\n%s}\n" % (name, body)

def table(caption, label, spec, head, rows):
    return ("\\begin{table}[htbp]\\centering\\footnotesize\n\\caption{%s}\\label{%s}\n\\begin{tabular}{%s}\\hline\n"
            "%s \\\\ \\hline\n%s\n\\hline\\end{tabular}\\end{table}\n") % (
            caption, label, spec, head, "\n".join(r + r" \\" for r in rows))

# 1) geometric means, best in bold
s = pd.read_csv(res / "summary.csv")
fams = ["static/lookup", "static/insert", "static/erase", "churn/lookup", "churn/churn", "churn/lat_erase"]
w = s.pivot_table(index="table", columns="family", values="geomean_ns")
fams = [f for f in fams if f in w]
rows = []
for t, r in w.iterrows():
    cells = ["--" if pd.isna(r[f]) else (r"\textbf{%.1f}" % r[f] if r[f] == w[f].min() else "%.1f" % r[f]) for f in fams]
    rows.append(esc(t) + " & " + " & ".join(cells))
out = macro("MainTable", table("Geometric mean over instances (ns; p99 for latency). Lower is better.",
            "tab:main", "l" + "r" * len(fams), "Table & " + " & ".join(esc(f) for f in fams), rows))

# 2) significance for the key pairs
sig = pd.read_csv(res / "significance.csv")
pairs = [("absl_flat_hash_map", "swiss"), ("lp_backshift", "lp_tombstone"), ("robin_hood", "tsl_robin_map"),
         ("cuckoo", "libcuckoo"), ("chaining", "std_unordered_map")]
rows = []
for x, y in pairs:
    q = sig[sig.family.isin(fams) & (((sig.A == x) & (sig.B == y)) | ((sig.A == y) & (sig.B == x)))]
    for _, r in q.iterrows():
        rows.append("%s & %s / %s & %d & %.3f & %.3g & %s" % (esc(r.family), esc(r.A), esc(r.B), r.n,
                    r.ratio_A_over_B, r.p_holm, "yes" if r.significant else "no"))
out += macro("SigTable", table("Paired Wilcoxon tests, Holm-corrected. Ratio below 1: the first table is faster.",
             "tab:sig", "llrrrl", "Family & Pair & $n$ & Ratio & $p_{Holm}$ & Sig.", rows))

# 3) effect of churn on the SAME instances: last cycle / fresh table
m = pd.read_csv(res / "medians.csv")
m = m[(m.experiment == "churn") & (m.phase == "lookup")]
key = ["table", "keytype", "load_req", "dist", "hit"]
last = m.cycle.max()
j = m[m.cycle == 0].set_index(key).value.to_frame("a").join(m[m.cycle == last].set_index(key).value.rename("b")).dropna()
g = (j.b / j.a).groupby(level=["table", "load_req"]).apply(lambda v: v.prod() ** (1 / len(v))).unstack()
rows = [esc(t) + " & " + " & ".join("--" if pd.isna(v) else "%.2f" % v for v in r) for t, r in g.iterrows()]
out += macro("ChurnTable", table("Lookup time after %d churn cycles divided by the fresh-table time (same instances)." % last,
             "tab:churn", "l" + "r" * len(g.columns), "Table & " + " & ".join("load %.2f" % c for c in g.columns), rows))

# 4) ablation
ab = pd.read_csv(res / "ablation.csv")
ab = ab[ab.family.isin(["static/lookup", "static/insert", "static/erase"])]
rows = ["%s & %s / %s & %d & %.3f & %.3g" % (esc(r.family), esc(r.A), esc(r.B), r.n, r.ratio_A_over_B, r.p_holm)
        for _, r in ab.iterrows()]
out += macro("AblationTable", table("Ablations. Ratio is time of the first variant over the second.", "tab:abl",
             "llrrr", "Family & Variants & $n$ & Ratio & $p_{Holm}$", rows))

# 5) real load factor after churn (library tables may resize themselves)
d = pd.read_csv(raw / "main.csv")
d = d[(d.experiment == "churn") & (d.metric == "load_actual") & (d.cycle == d.cycle.max())]
g = d.groupby(["table", "load_req"]).value.median().unstack()
rows = [esc(t) + " & " + " & ".join("--" if pd.isna(v) else "%.3f" % v for v in r) for t, r in g.iterrows()]
out += macro("LoadTable", table("Actual load factor at the last churn checkpoint.", "tab:load",
             "l" + "r" * len(g.columns), "Table & " + " & ".join("requested %.2f" % c for c in g.columns), rows))

# 6) hardware/compiler (from the first run block) and tuned parameters
meta = (raw / "main.csv.meta.txt").read_text(encoding="utf-8", errors="replace")
keep = [l for l in meta.splitlines() if l.startswith(("compiler:", "flags:", "cpu:", "tsc:", "profile="))][:5]
out += macro("MachineInfo", "\\begin{itemize}\n" + "".join("\\item " + esc(l) + "\n" for l in keep) + "\\end{itemize}\n")
t = json.loads((res / "tuning.json").read_text())
out += macro("TunedParams", "bucket size %d and at most %d evictions" % (t["cuckoo_b"], t["kicks"]))
# 7) log-log scaling slopes
sl = pd.read_csv("figures/scaling_slopes.csv" if a.res == "results" else pathlib.Path(a.res).parent / "fig" / "scaling_slopes.csv")
g = sl.pivot_table(index="table", columns="hit", values="loglog_slope")
rows = [esc(t) + " & " + " & ".join("%.3f" % v for v in r) for t, r in g.iterrows()]
out += macro("ScalingTable", table("Slope of log lookup time against log $n$.", "tab:scale", "l" + "r" * len(g.columns),
             "Table & " + " & ".join("hit %d" % c + r"\\%" for c in g.columns), rows))
pathlib.Path(a.out).write_text(out, encoding="utf-8")
print("wrote", a.out)
