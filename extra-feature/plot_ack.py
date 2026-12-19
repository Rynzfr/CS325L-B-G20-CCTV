#!/usr/bin/env python3
"""Draw the extra feature graph (emergency mode acknowledgement time).

Reads  graphs/emergency_ack_time.csv  (made by b20_ack_experiment)
Writes graphs/emergency_ack_time.png

    python3 extra-feature/plot_ack.py
"""
import csv

import matplotlib
matplotlib.use("Agg")            # draw to a file, no window needed
import matplotlib.pyplot as plt

CSV = "graphs/emergency_ack_time.csv"
PNG = "graphs/emergency_ack_time.png"

workers, each, group = [], [], []
with open(CSV) as f:
    for row in csv.DictReader(f):
        workers.append(int(row["workers"]))
        each.append(float(row["kill_each_ms"]))
        group.append(float(row["killpg_ms"]))

INK, MUTED, GRID = "#191919", "#666666", "#e7e7e7"
BLUE, ORANGE = "#257de0", "#f47230"

fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
ax.plot(workers, each, color=ORANGE, linewidth=2, marker="o", markersize=6,
        label="kill() to each worker")
ax.plot(workers, group, color=BLUE, linewidth=2, marker="o", markersize=6,
        label="one killpg() to the worker group")

# name each line at its right end
ax.annotate(f"kill() each {each[-1]:.3f} ms", (workers[-1], each[-1]), xytext=(8, 6),
            textcoords="offset points", va="center", color=INK, fontsize=10)
ax.annotate(f"killpg() {group[-1]:.3f} ms", (workers[-1], group[-1]), xytext=(8, -6),
            textcoords="offset points", va="center", color=INK, fontsize=10)

ax.set_title("Emergency mode: time until all workers acknowledge",
             loc="left", color=INK, fontsize=13, pad=22)
ax.text(0, 1.02, "Measured: SIGURG to 1-8 worker processes, mean of 1000 rounds per point",
        transform=ax.transAxes, color=MUTED, fontsize=9)
ax.set_xlabel("Number of workers", color=MUTED)
ax.set_ylabel("Time until all acknowledged (ms)", color=MUTED)
ax.set_xticks(workers)
ax.set_xlim(workers[0] - 0.3, workers[-1] + 2.2)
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
