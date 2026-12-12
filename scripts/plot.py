#!/usr/bin/env python3
"""Make report figures from the benchmark CSVs.

  scaling   one line per queue: median of --metric vs --x (default threads),
            min-max error bars
  interval  throughput over time (stalled-thread runs), one line per queue
  bars      one bar per queue: median of --metric (e.g. perf counters per op)

Examples:
  python3 scripts/plot.py scaling results/20261103-2210-pairs.csv --socket-boundary 12
  python3 scripts/plot.py scaling results/x.csv --where local_work_ns=0 --name F2-pairs
  python3 scripts/plot.py scaling results/x.csv --queues "mutex spin"   # only these queues
  python3 scripts/plot.py scaling results/x.csv --include-null --log-y   # show the harness ceiling too
  python3 scripts/plot.py interval results/x-interval.csv --name F7-stall
  python3 scripts/plot.py interval results/x-interval.csv --run 0 --name F7-stall-run0
  python3 scripts/plot.py scaling results/F3.csv --x local_work_ns --name F3-localwork
  python3 scripts/plot.py scaling results/F4.csv --metric cas_failures/ops --ylabel "failed CAS per op"
  python3 scripts/plot.py bars results/F8-perf.csv --where event=cache-misses --metric per_op
Figures go to figures/<name>-<git hash>.pdf and .png.

The null queue (harness ceiling) is left out of scaling plots by default, because it is
~100x faster than any real queue and flattens them; its peak is written in the footnote.
"""
import argparse
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")   # no window needed; works over SSH too
import matplotlib.pyplot as plt
from matplotlib.ticker import MaxNLocator
import pandas as pd

# Each queue keeps one color in every figure (categorical palette, fixed order).
COLORS = {
    "mutex": "#2a78d6", "spin": "#eb6834", "two_lock": "#1baf7a", "ms": "#eda100",
    "faa": "#e87ba4", "lcrq": "#008300", "scq": "#6250d6", "wcq": "#e34948",
    "counter-cas": "#2a78d6", "counter-faa": "#eb6834",
    "null": "#8a8985",   # harness ceiling, drawn dashed
}
EXTRA = ["#2a78d6", "#eb6834", "#1baf7a", "#eda100", "#e87ba4", "#008300", "#6250d6", "#e34948"]
INK, MUTED, GRID = "#0b0b0b", "#52514e", "#e6e5e1"


def color_for(name, used):
    if name in COLORS:
        return COLORS[name]
    for c in EXTRA:   # unknown names take the next unused slot, never a generated hue
        if c not in used:
            return c
    sys.exit(f"too many series for one figure ({name}); split it into two figures")


def style(ax, xlabel, ylabel, log_y=False):
    ax.set_xlabel(xlabel, color=MUTED)
    ax.set_ylabel(ylabel, color=MUTED)
    ax.grid(True, color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(GRID)
    ax.tick_params(colors=MUTED)
    if log_y:
        ax.set_yscale("log")
    else:
        ax.set_ylim(bottom=0)


def load(path, args):
    # keep_default_na=False: otherwise pandas reads the queue name "null" as missing
    df = pd.read_csv(path, keep_default_na=False, na_values=[""])
    if args.queues:
        df = df[df["queue"].isin(args.queues.split())]
    df = apply_filters(df, args.where)
    if args.metric == "ok_mops_per_s" and "ok_mops_per_s" not in df.columns:
        # successful operations only: ops counts every attempt, including
        # dequeues that found the queue empty and enqueues that found it full
        ok = df["ops"] - df["empty_deqs"] - df["failed_enqs"]
        df["ok_mops_per_s"] = ok / df["measured_s"] / 1e6
    if "/" in args.metric:   # a ratio of two columns, e.g. cas_failures/ops
        num, den = args.metric.split("/", 1)
        for col in (num, den):
            if col not in df.columns:
                sys.exit(f"--metric: no column named {col}")
        if df[num].isna().all():
            sys.exit(f"column {num} is empty: was this CSV made with the stats build?")
        df[args.metric] = df[num] / df[den]
    return df


def apply_filters(df, where):
    for cond in where:
        key, _, value = cond.partition("=")
        if key not in df.columns:
            sys.exit(f"--where: no column named {key}")
        df = df[df[key].astype(str) == value]
    if df.empty:
        sys.exit("no rows left after --where filters")
    return df


def save(fig, df, name):
    hashes = sorted(df["git_hash"].astype(str).unique())
    tag = hashes[0] if len(hashes) == 1 else "mixed"
    if len(hashes) > 1:
        print(f"warning: rows come from {len(hashes)} commits: {', '.join(hashes)}")
    out = Path("figures")
    out.mkdir(exist_ok=True)
    for ext in ("pdf", "png"):
        path = out / f"{name}-{tag}.{ext}"
        fig.savefig(path, dpi=200, bbox_inches="tight")
        print(f"wrote {path}")


def plot_scaling(args):
    df = load(args.csv, args)
    x = args.x
    keys = ["queue", x]
    for col in ("workload", "local_work_ns", "threads"):
        if col != x and (df.groupby("queue")[col].nunique() > 1).any():
            sys.exit(f"rows mix several {col} values; pick one with --where {col}=...")
    null_note = ""
    if not args.include_null and "null" in df["queue"].values and df["queue"].nunique() > 1:
        peak = df[df["queue"] == "null"].groupby(x)[args.metric].median().max()
        null_note = f"; empty queue (harness ceiling) peaks at {peak:,.0f} {args.ylabel}, not shown"
        df = df[df["queue"] != "null"]
    g = df.groupby(keys)[args.metric].agg(["median", "min", "max", "count"]).reset_index()

    fig, ax = plt.subplots(figsize=(7, 4.2))
    used = []
    for queue, part in g.groupby("queue"):
        part = part.sort_values(x)
        c = color_for(queue, used)
        used.append(c)
        dashed = queue == "null"
        ax.errorbar(part[x], part["median"],
                    yerr=[part["median"] - part["min"], part["max"] - part["median"]],
                    color=c, linewidth=1.5, linestyle="--" if dashed else "-",
                    marker="o", markersize=5, markeredgecolor="white", markeredgewidth=1,
                    capsize=2, elinewidth=1, label=queue)
    style(ax, x.replace("_", " "), args.ylabel or args.metric, args.log_y)
    if args.socket_boundary and x == "threads":
        ax.axvline(args.socket_boundary + 0.5, color=MUTED, linewidth=1, linestyle=":")
        # y in axes units (0..1), so the label stays at the top on linear and log axes
        ax.text(args.socket_boundary + 0.6, 0.97, "2nd socket →", transform=ax.get_xaxis_transform(),
                color=MUTED, fontsize=8, va="top")
    ax.set_xlim(left=0)
    ax.xaxis.set_major_locator(MaxNLocator(integer=True))
    # one legend outside the plot, so it never covers a line and labels never overlap
    ax.legend(frameon=False, fontsize=9, loc="upper left", bbox_to_anchor=(1.01, 1))
    if args.title:
        ax.set_title(args.title, color=INK, loc="left")
    n = int(g["count"].min())
    ax.text(0, -0.2, f"median of {n}+ runs per point; bars show min-max{null_note}",
            transform=ax.transAxes, color=MUTED, fontsize=8)
    save(fig, df, args.name or "scaling")


def plot_interval(args):
    df = load(args.csv, args)
    # The CSV can hold several runs per queue, one after another. A new run starts
    # wherever t_ms goes back down; number them so runs are never joined by a line.
    df["run"] = df.groupby("queue")["t_ms"].transform(lambda t: (t.diff() < 0).cumsum())
    runs = int(df.groupby("queue")["run"].nunique().min())
    if args.run is not None:
        df = df[df["run"] == args.run]
        if df.empty:
            sys.exit(f"--run {args.run}: each queue has runs 0..{runs - 1}")
    # Put samples on a common 10 ms grid, so runs line up even if sample times jitter.
    step = df.groupby(["queue", "run"])["t_ms"].diff().median()
    step = step if step and step > 0 else 10
    df["t_bin"] = (df["t_ms"] / step).round() * step
    g = df.groupby(["queue", "t_bin"])["mops_per_s"].median().reset_index()

    fig, ax = plt.subplots(figsize=(7, 3.6))
    used = []
    for queue, part in g.groupby("queue"):
        c = color_for(queue, used)
        used.append(c)
        part = part.sort_values("t_bin")
        ax.plot(part["t_bin"], part["mops_per_s"], color=c, linewidth=1.2, label=queue)
    stall = df.iloc[0]
    if int(stall["stall_thread"]) >= 0:
        start = float(stall["stall_at_s"]) * 1000
        ax.axvspan(start, start + float(stall["stall_for_s"]) * 1000, color=GRID, alpha=0.6, linewidth=0)
        ax.text(start, 0.97, f" thread {int(stall['stall_thread'])} stalled",
                transform=ax.get_xaxis_transform(), color=MUTED, fontsize=8, va="top")
    style(ax, "time in window (ms)", "Mops/s")
    if g["queue"].nunique() > 1:
        ax.legend(frameon=False, fontsize=9, loc="upper left", bbox_to_anchor=(1.01, 1))
    if args.title:
        ax.set_title(args.title, color=INK, loc="left")
    shown = f"run {args.run} only" if args.run is not None else f"median of {runs} runs"
    ax.text(0, -0.24, f"{shown} per {step:g} ms sample", transform=ax.transAxes,
            color=MUTED, fontsize=8)
    save(fig, df, args.name or "interval")


def plot_bars(args):
    df = load(args.csv, args)
    g = df.groupby("queue")[args.metric].agg(["median", "min", "max", "count"])
    order = [q for q in COLORS if q in g.index] + [q for q in g.index if q not in COLORS]
    g = g.loc[order]
    fig, ax = plt.subplots(figsize=(6, 3.6))
    used = []
    colors = []
    for q in g.index:
        colors.append(color_for(q, used))
        used.append(colors[-1])
    xs = range(len(g))
    ax.bar(xs, g["median"], color=colors, width=0.6,
           yerr=[g["median"] - g["min"], g["max"] - g["median"]], capsize=3,
           error_kw={"elinewidth": 1, "ecolor": MUTED})
    ax.set_xticks(list(xs), list(g.index))
    style(ax, "", args.ylabel or args.metric)
    ax.grid(False, axis="x")
    if args.title:
        ax.set_title(args.title, color=INK, loc="left")
    ax.text(0, -0.2, f"median of {int(g['count'].min())}+ runs per bar; bars show min-max",
            transform=ax.transAxes, color=MUTED, fontsize=8)
    save(fig, df, args.name or "bars")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("kind", choices=["scaling", "interval", "bars"])
    p.add_argument("csv")
    p.add_argument("--where", action="append", default=[], metavar="COL=VALUE",
                   help="keep only rows where COL equals VALUE (repeatable)")
    p.add_argument("--queues", default="", help='only these queues, e.g. "mutex spin"')
    p.add_argument("--metric", default="mops_per_s",
                   help="column to plot, or a ratio of two columns such as cas_failures/ops")
    p.add_argument("--x", default="threads", help="scaling: column on the x axis")
    p.add_argument("--ylabel", default="Mops/s")
    p.add_argument("--socket-boundary", type=int, default=0,
                   help="scaling: cores per socket; draws a line between N and N+1 threads")
    p.add_argument("--include-null", action="store_true",
                   help="scaling: also draw the null queue (left out by default)")
    p.add_argument("--log-y", action="store_true", help="scaling: log-scale y axis")
    p.add_argument("--run", type=int, default=None,
                   help="interval: draw only this run (0, 1, ...) instead of the median of all runs")
    p.add_argument("--title", default="")
    p.add_argument("--name", default="", help="file name stem in figures/")
    args = p.parse_args()
    {"scaling": plot_scaling, "interval": plot_interval, "bars": plot_bars}[args.kind](args)


if __name__ == "__main__":
    main()