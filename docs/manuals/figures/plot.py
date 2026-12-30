#!/usr/bin/env python3
"""Draws the diagrams of the manuals from the output of data.c: plot.py FOLDER"""

import csv
import sys
from pathlib import Path

import matplotlib

matplotlib.use("svg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib import font_manager  # noqa: E402
from matplotlib.ticker import FixedLocator, FuncFormatter, NullLocator  # noqa: E402

INK, MUTED, GRID = "#0B2239", "#5B6B7B", "#DCE3EA"
BLUE, ORANGE = "#1B6CA8", "#D9730D"
folder = Path(sys.argv[1])
fonts = sorted(Path("/usr/share/fonts").rglob("IBMPlexSans-*.ttf"))
if not fonts:
    sys.exit("the font IBM Plex Sans is missing (package fonts-ibm-plex)")
for font in fonts:
    font_manager.fontManager.addfont(font)

plt.rcParams.update({
    "font.family": "IBM Plex Sans", "font.size": 8, "text.color": INK,
    "axes.edgecolor": MUTED, "axes.labelcolor": INK, "axes.linewidth": 0.6,
    "axes.spines.top": False, "axes.spines.right": False,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.5, "axes.axisbelow": True,
    "xtick.color": MUTED, "ytick.color": MUTED, "xtick.major.width": 0.6, "ytick.major.width": 0.6,
    "lines.linewidth": 1.2, "svg.fonttype": "path", "svg.hashsalt": "mcm",
})


def read(name):
    with (folder / f"{name}.csv").open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    return {key: [float(row[key]) for row in rows] for key in rows[0]}


def save(figure, name):
    figure.savefig(folder / f"{name}.svg", metadata={"Date": None, "Creator": None})
    plt.close(figure)


def heading(axes, text):
    axes.set_title(text, loc="left", fontsize=8, fontweight="medium", color=INK, pad=5)


def clock():
    d = read("clock")
    figure, (top, bottom) = plt.subplots(2, 1, figsize=(6.4, 3.5), sharex=True, layout="constrained")
    top.plot(d["time_s"], d["arrival_ms"], color=ORANGE)
    heading(top, "Error if the time of the interrupt were used (ms)")
    top.set_ylim(-0.7, 14)
    bottom.plot(d["time_s"], d["clock_us"], color=BLUE)
    heading(bottom, "Error of the time from the driver (µs)")
    bottom.axhline(0, color=MUTED, linewidth=0.6)
    bottom.set_xlabel("Time since the start of the stream (s)")
    bottom.set_xlim(0, 15)
    save(figure, "clock")


def envelope():
    d = read("envelope")
    figure, axes = plt.subplots(2, 1, figsize=(6.4, 3.5), sharex=True, sharey=True,
                                layout="constrained")
    heading(axes[0], "Sound bearing: amplitude of the envelope (m/s²)")
    axes[0].plot(d["frequency_hz"], d["sound"], color=BLUE, linewidth=0.9)
    heading(axes[1], "Damaged outer race: amplitude of the envelope (m/s²)")
    axes[1].plot(d["frequency_hz"], d["damaged"], color=BLUE, linewidth=0.9)
    outer = 1480 / 60 * 9 / 2 * (1 - 7.94 / 39.04)
    top = max(d["damaged"])
    for h in (1, 2, 3):
        near = [(v, f) for f, v in zip(d["frequency_hz"], d["damaged"])
                if abs(f - h * outer) < 0.02 * h * outer]
        value, f = max(near)
        axes[1].annotate(f"{('1st', '2nd', '3rd')[h - 1]} harmonic\n{f:.0f} Hz", (f, value), xytext=(f + 9, value * 0.82),
                         fontsize=7.5, color=INK, va="center")
    axes[1].set_ylim(0, top * 1.12)
    axes[1].set_xlim(0, 400)
    axes[1].set_xlabel("Frequency (Hz)")
    save(figure, "envelope")


def sensitivity():
    d = read("sensitivity")
    figure, axes = plt.subplots(figsize=(6.4, 2.7), layout="constrained")
    axes.fill_between(d["strength"], d["lowest"], d["highest"], color=BLUE, alpha=0.18, linewidth=0)
    axes.plot(d["strength"], d["middle"], color=BLUE, linewidth=1.6)
    axes.set_yscale("log")
    axes.yaxis.set_major_locator(FixedLocator([1, 2, 5, 10, 20, 50, 100]))
    axes.yaxis.set_minor_locator(NullLocator())
    axes.yaxis.set_major_formatter(FuncFormatter(lambda v, _: f"{v:g}"))
    for limit, name in ((5, "Warning"), (10, "Alarm")):
        axes.axhline(limit, color=ORANGE, linewidth=1.0, linestyle=(0, (4, 2)))
        axes.text(4.0, limit * 0.93, f"{name}: {limit}", ha="right", va="top", color=INK, fontsize=7.5)
    axes.set_xlim(0, 4)
    heading(axes, "Indicator for the outer race: mean and range of 20 measurements")
    axes.set_xlabel("Peak of the impacts relative to the RMS of the background vibration")
    save(figure, "sensitivity")


def response():
    d = read("response")
    figure, axes = plt.subplots(figsize=(6.4, 2.3), layout="constrained")
    axes.plot(d["frequency_hz"], [100 * r for r in d["ratio"]], color=BLUE, linewidth=1.6)
    axes.set_xscale("log")
    axes.xaxis.set_major_locator(FixedLocator([3, 10, 30, 100, 300, 1000, 3000]))
    axes.xaxis.set_minor_locator(NullLocator())
    axes.xaxis.set_major_formatter(FuncFormatter(lambda v, _: f"{v:g}"))
    axes.set_xlim(3, 3000)
    axes.set_ylim(0, 115)
    heading(axes, "Measured velocity relative to the true value (%)")
    axes.set_xlabel("Frequency of the vibration (Hz)")
    save(figure, "response")


for draw in (clock, envelope, sensitivity, response):
    draw()
