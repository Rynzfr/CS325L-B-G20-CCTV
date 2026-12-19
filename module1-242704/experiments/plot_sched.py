#!/usr/bin/env python3
"""Draw the M6 graph for Camera Feeds (Member 1, Sarim).

Reads  graphs/camera_fcfs_vs_rr.csv  (made by b20_camera_sched)
Writes graphs/camera_fcfs_vs_rr.png

    python3 module1-242704/experiments/plot_sched.py
"""
import csv

import matplotlib
matplotlib.use("Agg")            # draw to a file, no window needed
import matplotlib.pyplot as plt

CSV = "graphs/camera_fcfs_vs_rr.csv"
PNG = "graphs/camera_fcfs_vs_rr.png"

cameras, fcfs, rr = [], [], []
with open(CSV) as f:
    for row in csv.DictReader(f):
        cameras.append(int(row["cameras"]))
        fcfs.append(float(row["fcfs_mean_wait_ms"]))
        rr.append(float(row["rr_mean_wait_ms"]))

INK, MUTED, GRID = "#191919", "#666666", "#e7e7e7"
BLUE, ORANGE = "#257de0", "#f47230"

fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
ax.plot(cameras, rr, color=ORANGE, linewidth=2, marker="o", markersize=6, label="Round Robin (4 ms slice)")
ax.plot(cameras, fcfs, color=BLUE, linewidth=2, marker="o", markersize=6, label="FCFS")

# name each line at its right end
ax.annotate(f"RR {rr[-1]:.1f} ms", (cameras[-1], rr[-1]), xytext=(8, 0),
            textcoords="offset points", va="center", color=INK, fontsize=10)
ax.annotate(f"FCFS {fcfs[-1]:.1f} ms", (cameras[-1], fcfs[-1]), xytext=(8, 0),
            textcoords="offset points", va="center", color=INK, fontsize=10)

ax.set_title("Frame jobs: FCFS vs Round Robin scheduling",
             loc="left", color=INK, fontsize=13, pad=22)
ax.text(0, 1.02, "Simulation: 10 frames/s per camera, handling time 4-16 ms, "
        "20 runs of 10 s per point", transform=ax.transAxes, color=MUTED, fontsize=9)
ax.set_xlabel("Number of cameras", color=MUTED)
ax.set_ylabel("Mean frame waiting time (ms)", color=MUTED)
ax.set_xticks(cameras)
ax.set_xlim(cameras[0] - 0.3, cameras[-1] + 1.5)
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
