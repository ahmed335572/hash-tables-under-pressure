#!/usr/bin/env python3
"""Statistics (Wilcoxon + Holm), summary tables and figures from hp_bench CSV files.

  python scripts/analyze.py --in results/raw/full --out results --figs figures
  python scripts/analyze.py --in results/raw/full --out results --tune
Unit of analysis = one INSTANCE (keytype/load/dist/hit/cycle), value = median over repetitions.
"""
import argparse, itertools, json, pathlib, re
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from scipy.stats import wilcoxon

CONFIG = ["experiment", "tag", "table", "keytype", "slots_req", "load_req"]
INST = ["keytype", "slots_req", "load_req", "cycle", "dist", "hit"]
TIMED = {"lookup": "ns_per_op", "insert": "ns_per_op", "erase": "ns_per_op", "churn": "ns_per_op",
         "lat_lookup": "p99_ns", "lat_erase": "p99_ns", "lat_insert": "p99_ns"}
failures = []


def load(path):
    """Read one CSV, drop every configuration that has a failure row."""
    d = pd.read_csv(path)
    d["tag"] = d["tag"].fillna("")
    bad = d[d.phase == "status"]
    if len(bad):
        failures.append(bad[CONFIG + ["note"]].assign(file=path.name))
        keys = set(map(tuple, bad[CONFIG].values))
        d = d[[tuple(r) not in keys for r in d[CONFIG].values]]
    return d


def medians(d):
    """One row per (experiment, phase, instance, table)."""
    d = d[d.phase.isin(TIMED) & (d.metric == d.phase.map(TIMED))]
    g = d.groupby(["experiment", "phase"] + INST + ["table"]).value
    m = g.median().reset_index()
    m["reps"] = g.size().values
    if (m.reps < 5).any():
        print(f"WARNING: {(m.reps < 5).sum()} cells have fewer than 5 repetitions")
    return m


def holm(p):
    p = np.asarray(p, float)
    order = np.argsort(p)
    adj, running = np.empty(len(p)), 0.0
    for rank, i in enumerate(order):
        running = max(running, (len(p) - rank) * p[i])
        adj[i] = min(running, 1.0)
    return adj


def compare(a, b):
    """Paired two-sided Wilcoxon on log times. ratio < 1 means A is faster."""
    d = np.log(a) - np.log(b)
    p = 1.0 if len(d) < 6 or np.allclose(d, 0) else float(wilcoxon(d).pvalue)
    return dict(n=len(d), ratio_A_over_B=float(np.exp(d.mean())), A_faster_on=int((d < 0).sum()), p=p)


def pairwise(m):
    out = []
    for (exp, ph), f in m[m.experiment != "scaling"].groupby(["experiment", "phase"]):
        w = f.pivot_table(index=INST, columns="table", values="value").clip(lower=0.1)
        rows = []
        for x, y in itertools.combinations(w.columns, 2):
            c = w[[x, y]].dropna()
            if len(c):
                rows.append(dict(family=f"{exp}/{ph}", A=x, B=y, **compare(c[x], c[y])))
        if rows:
            r = pd.DataFrame(rows)
            r["p_holm"] = holm(r.p)
            r["significant"] = (r.p_holm < 0.05)
            out.append(r)
    return pd.concat(out, ignore_index=True) if out else pd.DataFrame()


def ablation(src):
    rows = []
    f = src / "abl_hash.csv"
    if f.exists():
        m = medians(load(f))
        for (exp, ph), g in m.groupby(["experiment", "phase"]):
            w = g.pivot_table(index=INST, columns="table", values="value").clip(lower=0.1)
            for v in [c for c in w.columns if c.endswith("+defaulthash")]:
                base = v.split("+")[0]
                if base in w.columns and len(c := w[[base, v]].dropna()):
                    rows.append(dict(study="hash", family=f"{exp}/{ph}", A=base, B=v, **compare(c[base], c[v])))
    on, off = src / "abl_simd_on.csv", src / "abl_simd_off.csv"
    if on.exists() and off.exists():
        a, b = medians(load(on)), medians(load(off))
        j = a.merge(b, on=["experiment", "phase", "table"] + INST, suffixes=("_on", "_off"))
        for (exp, ph), g in j.groupby(["experiment", "phase"]):
            rows.append(dict(study="simd", family=f"{exp}/{ph}", A="swiss SSE2", B="swiss scalar",
                             **compare(g.value_on.clip(lower=0.1), g.value_off.clip(lower=0.1))))
    r = pd.DataFrame(rows)
    if len(r):
        r["p_holm"] = holm(r.p)
        r["significant"] = r.p_holm < 0.05
    return r


def summary(m, out):
    """Geometric mean per table relative to the best; only instances every listed table completed."""
    tex, rows, winners = [], [], []
    for (exp, ph), f in m[m.experiment != "scaling"].groupby(["experiment", "phase"]):
        full = f.pivot_table(index=INST, columns="table", values="value").clip(lower=0.1)
        w = full.dropna()
        if w.empty:
            print(f"NOTE: no instance completed by all tables in {exp}/{ph}; see failures.csv")
            continue
        gm = np.exp(np.log(w).mean()).sort_values()
        for t, v in gm.items():
            rows.append(dict(family=f"{exp}/{ph}", table=t, geomean_ns=v, vs_best=v / gm.iloc[0], instances=len(w)))
        name = [t.replace("_", r"\_") for t in gm.index]
        body = [f"{n} & " + (rf"\textbf{{{v:.1f}}}" if i == 0 else f"{v:.1f}") + r" \\"
                for i, (n, v) in enumerate(zip(name, gm.values))]
        tex += [f"% {exp}/{ph}, {len(w)} instances", r"\begin{tabular}{lr}", r"\hline",
                r"Table & ns \\", r"\hline", *body, r"\hline", r"\end{tabular}", ""]
        best = full.idxmin(axis=1).rename("winner").reset_index()
        best["margin"] = (full.apply(lambda r: r.nsmallest(2).iloc[-1] / r.min(), axis=1)).values
        winners.append(best.assign(family=f"{exp}/{ph}"))
    pd.DataFrame(rows).to_csv(out / "summary.csv", index=False)
    (out / "tables.tex").write_text("\n".join(tex), encoding="utf-8")
    if winners:
        pd.concat(winners).to_csv(out / "instance_winners.csv", index=False)


def save(fig, figs, name):
    fig.tight_layout()
    fig.savefig(figs / f"{name}.pdf")
    fig.savefig(figs / f"{name}.png", dpi=150)
    plt.close(fig)


def lines(figs, name, panels, x, xlabel, ylabel="median ns per lookup", log=False):
    panels = [(t, d) for t, d in panels if len(d)]
    if not panels:
        return
    fig, axes = plt.subplots(1, len(panels), figsize=(5.5 * len(panels), 4), squeeze=False)
    tables = sorted(set().union(*[set(d.table) for _, d in panels]))
    style = {t: (f"C{i % 10}", "os^Dv"[i // 5 % 5]) for i, t in enumerate(tables)}
    for ax, (title, d) in zip(axes[0], panels):
        for t, g in d.groupby("table"):
            g = g.sort_values(x)
            ax.plot(g[x], g.value, color=style[t][0], marker=style[t][1], label=t)
        ax.set(title=title, xlabel=xlabel, ylabel=ylabel)
        if log:
            ax.set_xscale("log", base=2)
            ax.set_yscale("log")
    axes[0][-1].legend(fontsize=7)
    save(fig, figs, name)


def figures(raw, m, figs):
    st = m[(m.experiment == "static") & (m.phase == "lookup")]
    for kt, f in st.groupby("keytype"):
        lines(figs, f"load_{kt}", [(f"{kt}, uniform, hit {h}%", f[(f.dist == "uniform") & (f.hit == h)])
                                   for h in (100, 0)], "load_req", "load factor")
        top = f[(f.load_req == f.load_req.max()) & (f.hit == 100)].copy()
        top["skew"] = top.dist.map(lambda s: 0.0 if s == "uniform" else float(s[4:]))
        lines(figs, f"skew_{kt}", [(f"{kt}, load {f.load_req.max()}, hit 100%", top)], "skew",
              "Zipf exponent (0 = uniform)")
    ch = m[m.experiment == "churn"]
    for (kt, ld), f in ch.groupby(["keytype", "load_req"]):
        lk = f[(f.phase == "lookup") & (f.dist == "uniform")]
        lines(figs, f"churn_{kt}_{int(ld * 100)}",
              [(f"{kt}, load {ld}, hit {h}%", lk[lk.hit == h]) for h in (100, 0)], "cycle", "churn cycles")
        lines(figs, f"churn_p99_{kt}_{int(ld * 100)}",
              [(f"{kt}, load {ld}, {p[4:]}", f[f.phase == p]) for p in ("lat_erase", "lat_insert")],
              "cycle", "churn cycles", "p99 latency (ns)")
    sc = m[(m.experiment == "scaling") & (m.phase == "lookup")].copy()
    if len(sc):
        sc["n"] = sc.slots_req * sc.load_req
        lines(figs, "scaling", [(f"hit {h}%", sc[sc.hit == h]) for h in (100, 0)], "n", "elements (n)", log=True)
        slopes = [dict(table=t, hit=h, loglog_slope=np.polyfit(np.log(g.n), np.log(g.value), 1)[0])
                  for (t, h), g in sc.groupby(["table", "hit"]) if len(g) > 2]
        pd.DataFrame(slopes).to_csv(figs / "scaling_slopes.csv", index=False)
    mem = raw[(raw.metric == "bytes_per_elem") & (raw.experiment == "static")]
    if len(mem):
        t = mem.groupby(["keytype", "table", "load_req"]).value.median().reset_index()
        lines(figs, "memory", [(k, g) for k, g in t.groupby("keytype")], "load_req", "load factor",
              "requested bytes per element")
    # performance profile: share of static lookup instances within a factor tau of the best
    w = st.pivot_table(index=INST, columns="table", values="value").clip(lower=0.1)
    if len(w):
        ratio = w.div(w.min(axis=1), axis=0).fillna(np.inf)  # failed = never solved
        tau = np.linspace(1, 4, 200)
        fig, ax = plt.subplots(figsize=(7, 4.5))
        for i, t in enumerate(ratio.columns):
            ax.plot(tau, [(ratio[t] <= x).mean() for x in tau], color=f"C{i % 10}",
                    ls="-" if i < 10 else "--", label=t)
        ax.set(xlabel="factor of best time (tau)", ylabel="fraction of instances")
        ax.legend(fontsize=7)
        save(fig, figs, "performance_profile")


def tune(src, out):
    """Pick cuckoo bucket size + max kicks on the training seed only."""
    cells = {}
    for f in sorted(src.glob("tune_k*.csv")):
        kicks = int(re.search(r"tune_k(\d+)", f.name).group(1))
        d = load(f)
        failed = set()
        for x in failures:
            failed |= set(x[x.file == f.name].table)
        m = medians(d[~d.table.isin(failed)])
        m = m[~m.phase.str.startswith("lat_")]
        for t, g in m.groupby("table"):
            cells[(int(t.rsplit("_b", 1)[1]), kicks)] = g.set_index(["experiment", "phase"] + INST).value
    if not cells:
        raise SystemExit("tuning: every configuration failed or no tune_k*.csv found")
    w = pd.DataFrame(cells).dropna()
    score = np.exp(np.log(w.clip(lower=0.1)).mean()).sort_values()
    b, k = score.index[0]
    print(score.to_string())
    (out / "tuning.json").write_text(json.dumps({"cuckoo_b": int(b), "kicks": int(k)}), encoding="utf-8")
    print(f"selected bucket={b} max_kicks={k} ({len(w)} training cells)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--in", dest="src", default="results/raw/full")
    ap.add_argument("--out", default="results")
    ap.add_argument("--figs", default="figures")
    ap.add_argument("--tune", action="store_true")
    a = ap.parse_args()
    src, out, figs = map(pathlib.Path, (a.src, a.out, a.figs))
    out.mkdir(parents=True, exist_ok=True)
    figs.mkdir(parents=True, exist_ok=True)
    if a.tune:
        return tune(src, out)
    raw = load(src / "main.csv")
    m = medians(raw)
    m.to_csv(out / "medians.csv", index=False)
    spread = raw[raw.phase.isin(TIMED) & (raw.metric == raw.phase.map(TIMED))]
    q = spread.groupby(["experiment", "phase"] + INST + ["table"]).value.quantile([.25, .5, .75]).unstack()
    q.columns = ["q1", "median", "q3"]
    q.to_csv(out / "spread_iqr.csv")
    summary(m, out)
    pairwise(m).to_csv(out / "significance.csv", index=False)
    ablation(src).to_csv(out / "ablation.csv", index=False)
    p = src / "probes.csv"
    if p.exists():
        d = load(p)
        d[d.metric == "probes_per_op"].groupby(["experiment", "phase"] + INST + ["table"]).value.median() \
            .to_csv(out / "probes.csv")
    figures(raw, m, figs)
    cols = CONFIG + ["note", "file"]
    (pd.concat(failures) if failures else pd.DataFrame(columns=cols)).to_csv(out / "failures.csv", index=False)
    print("done ->", out, figs)


if __name__ == "__main__":
    main()
