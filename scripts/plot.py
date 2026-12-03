#!/usr/bin/env python3
"""Make report figures from the benchmark CSVs.

  scaling   one line per queue: median Mops/s vs threads, min-max error bars
  interval  throughput over time (stalled-thread runs), one line per queue

Examples:
  python3 scripts/plot.py scaling results/20261103-2210-pairs.csv --socket-boundary 12
  python3 scripts/plot.py scaling results/x.csv --where local_work_ns=0 --name F2-pairs
  python3 scripts/plot.py scaling results/x.csv --queues "mutex spin"   # leave out null
  python3 scripts/plot.py interval results/x-interval.csv --name F7-stall
Figures go to figures/<name>-<git hash>.pdf and .png.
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


def style(ax, xlabel, ylabel):
    ax.set_xlabel(xlabel, color=MUTED)
    ax.set_ylabel(ylabel, color=MUTED)
    ax.grid(True, color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(GRID)
    ax.tick_params(colors=MUTED)
    ax.set_ylim(bottom=0)


def load(path, args):
    # keep_default_na=False: otherwise pandas reads the queue name "null" as missing
    df = pd.read_csv(path, keep_default_na=False, na_values=[""])
    if args.queues:
        df = df[df["queue"].isin(args.queues.split())]
    return apply_filters(df, args.where)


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
    keys = ["queue", "threads"]
    for col in ("workload", "local_work_ns"):
        if df[col].nunique() > 1:
            sys.exit(f"rows mix several {col} values; pick one with --where {col}=...")
    g = df.groupby(keys)[args.metric].agg(["median", "min", "max", "count"]).reset_index()

    fig, ax = plt.subplots(figsize=(7, 4.2))
    used = []
    for queue, part in g.groupby("queue"):
        part = part.sort_values("threads")
        c = color_for(queue, used)
        used.append(c)
        dashed = queue == "null"
        ax.errorbar(part["threads"], part["median"],
                    yerr=[part["median"] - part["min"], part["max"] - part["median"]],
                    color=c, linewidth=1.5, linestyle="--" if dashed else "-",
                    marker="o", markersize=5, markeredgecolor="white", markeredgewidth=1,
                    capsize=2, elinewidth=1, label=queue)
        last = part.iloc[-1]   # direct label at the line end, in ink (not the series color)
        ax.annotate(f" {queue}", (last["threads"], last["median"]), color=INK,
                    fontsize=9, va="center")
    if args.socket_boundary:
        ax.axvline(args.socket_boundary + 0.5, color=MUTED, linewidth=1, linestyle=":")
        ax.text(args.socket_boundary + 0.6, ax.get_ylim()[1] * 0.97, "2nd socket →",
                color=MUTED, fontsize=8, va="top")
    style(ax, "threads", args.ylabel or args.metric)
    ax.set_xlim(left=0)
    ax.xaxis.set_major_locator(MaxNLocator(integer=True))
    ax.legend(frameon=False, fontsize=9)
    if args.title:
        ax.set_title(args.title, color=INK, loc="left")
    n = int(g["count"].min())
    ax.text(0, -0.2, f"median of {n}+ runs per point; bars show min-max", transform=ax.transAxes,
            color=MUTED, fontsize=8)
    save(fig, df, args.name or "scaling")


def plot_interval(args):
    df = load(args.csv, args)
    fig, ax = plt.subplots(figsize=(7, 3.6))
    used = []
    for queue, part in df.groupby("queue"):
        c = color_for(queue, used)
        used.append(c)
        ax.plot(part["t_ms"], part["mops_per_s"], color=c, linewidth=1.5, label=queue)
    stall = df.iloc[0]
    if int(stall["stall_thread"]) >= 0:
        start = float(stall["stall_at_s"]) * 1000
        ax.axvspan(start, start + float(stall["stall_for_s"]) * 1000, color=GRID, alpha=0.6, linewidth=0)
        ax.text(start, ax.get_ylim()[1] * 0.97, f" thread {int(stall['stall_thread'])} stalled",
                color=MUTED, fontsize=8, va="top")
    style(ax, "time in window (ms)", "Mops/s")
    if df["queue"].nunique() > 1:
        ax.legend(frameon=False, fontsize=9)
    if args.title:
        ax.set_title(args.title, color=INK, loc="left")
    save(fig, df, args.name or "interval")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("kind", choices=["scaling", "interval"])
    p.add_argument("csv")
    p.add_argument("--where", action="append", default=[], metavar="COL=VALUE",
                   help="keep only rows where COL equals VALUE (repeatable)")
    p.add_argument("--queues", default="", help='only these queues, e.g. "mutex spin"')
    p.add_argument("--metric", default="mops_per_s", help="scaling: column to plot")
    p.add_argument("--ylabel", default="Mops/s")
    p.add_argument("--socket-boundary", type=int, default=0,
                   help="scaling: cores per socket; draws a line between N and N+1 threads")
    p.add_argument("--title", default="")
    p.add_argument("--name", default="", help="file name stem in figures/")
    args = p.parse_args()
    plot_scaling(args) if args.kind == "scaling" else plot_interval(args)


if __name__ == "__main__":
    main()