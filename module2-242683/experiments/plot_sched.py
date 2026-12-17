#!/usr/bin/env python3
"""Draw the M6 graph for the Motion Detector (Member 2, Reyan).

Reads  graphs/motion_sjf_vs_priority.csv  (made by b20_motion_sched)
Writes graphs/motion_sjf_vs_priority.png

    python3 module2-242683/experiments/plot_sched.py
"""
import csv

import matplotlib
matplotlib.use("Agg")            # draw to a file, no window needed
import matplotlib.pyplot as plt

CSV = "graphs/motion_sjf_vs_priority.csv"
PNG = "graphs/motion_sjf_vs_priority.png"

rates, sjf, prio = [], [], []
with open(CSV) as f:
    for row in csv.DictReader(f):
        rates.append(int(row["arrival_rate_per_s"]))
        sjf.append(float(row["sjf_mean_wait_ms"]))
        prio.append(float(row["priority_mean_wait_ms"]))

INK, MUTED, GRID = "#191919", "#666666", "#e7e7e7"
BLUE, ORANGE = "#257de0", "#f47230"

fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
ax.plot(rates, prio, color=ORANGE, linewidth=2, marker="o", markersize=6, label="Priority")
ax.plot(rates, sjf, color=BLUE, linewidth=2, marker="o", markersize=6, label="SJF")

# name each line at its right end
ax.annotate(f"Priority {prio[-1]:.0f} ms", (rates[-1], prio[-1]), xytext=(8, 0),
            textcoords="offset points", va="center", color=INK, fontsize=10)
ax.annotate(f"SJF {sjf[-1]:.0f} ms", (rates[-1], sjf[-1]), xytext=(8, 0),
            textcoords="offset points", va="center", color=INK, fontsize=10)

ax.set_title("Motion detection jobs: SJF vs Priority scheduling",
             loc="left", color=INK, fontsize=13, pad=22)
ax.text(0, 1.02, "Simulation: 2000 jobs x 5 runs per rate, analysis time 5-45 ms, "
        "non-preemptive", transform=ax.transAxes, color=MUTED, fontsize=9)
ax.set_xlabel("Job arrival rate (jobs per second)", color=MUTED)
ax.set_ylabel("Mean waiting time (ms)", color=MUTED)
ax.set_xticks(rates)
ax.set_xlim(rates[0] - 1, rates[-1] + 7)
ax.set_ylim(bottom=0)
ax.grid(axis="y", color=GRID, linewidth=0.8)
ax.tick_params(colors=MUTED)
for side in ("top", "right"):
    ax.spines[side].set_visible(False)
for side in ("left", "bottom"):
    ax.spines[side].set_color("#c2c2c2")
ax.legend(frameon=False, loc="upper left", labelcolor=INK)

fig.tight_layout()
fig.savefig(PNG)
print("saved", PNG)
