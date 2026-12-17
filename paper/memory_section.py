#!/usr/bin/env python3
"""Write paper/memory.tex from a CSV holding bytes_per_elem rows. Refuses all-zero data.
   python paper/memory_section.py results/raw/full/memory.csv"""
import sys
import pandas as pd

d = pd.read_csv(sys.argv[1])
d = d[(d.metric == "bytes_per_elem") & (d.experiment == "static")]
if d.empty or (d.value <= 0).any():
    raise SystemExit("memory data is missing or zero: the allocation counter is still broken")
t = d.groupby(["table", "keytype", "load_req"]).value.median()
hi = t.xs(t.index.get_level_values("load_req").max(), level="load_req").unstack("keytype")
esc = lambda x: x.replace("_", r"\_")
rows = "\n".join(esc(n) + " & " + " & ".join("%.1f" % v for v in r) + r" \\" for n, r in hi.iterrows())
text = " ".join("For %s keys at load 0.85, %s used the fewest requested bytes per element (%.1f) and %s the most (%.1f)."
                % (esc(k), esc(hi[k].idxmin()), hi[k].min(), esc(hi[k].idxmax()), hi[k].max()) for k in hi.columns)
open("paper/memory.tex", "w", encoding="utf-8").write(
    text + " Allocator metadata is not counted, which favours designs with many small allocations.\n"
    "\\begin{table}[htbp]\\centering\\footnotesize\n\\caption{Requested bytes per element at load 0.85.}\\label{tab:mem}\n"
    "\\begin{tabular}{l" + "r" * len(hi.columns) + "}\\hline\nTable & " + " & ".join(map(esc, hi.columns))
    + " \\\\ \\hline\n" + rows + "\n\\hline\\end{tabular}\\end{table}\n")
print(text)
