#!/usr/bin/env python3
"""Regenerate ITU result plots from results_mean.csv.

FER and BER use a log axis. A zero rate is drawn at the floor value so the
point remains visible, and the axis label says that floor.
"""

from __future__ import annotations

import argparse
import csv
from collections import defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

LOG_FLOOR = 1.0e-4
SCENARIOS = (
    "rural_open",
    "to_repeater",
    "urban_stationary",
    "walking_city",
    "vehicle_50kmh",
    "vehicle_120kmh",
)


def load_rows(path: Path) -> list[dict]:
    with path.open(newline="") as handle:
        return list(csv.DictReader(handle))


def series(rows: list[dict], scenario: str, field: str) -> tuple[list[float], list[float]]:
    picked = [
        row
        for row in rows
        if row["scenario"] == scenario and float(row["freq_offset_hz"]) == 0.0
    ]
    picked.sort(key=lambda row: float(row["snr_db"]))
    xs = []
    ys = []
    for row in picked:
        value = row[field]
        if value is None or value == "":
            continue
        xs.append(float(row["snr_db"]))
        ys.append(float(value))
    return xs, ys


def plot_metric(rows: list[dict], field: str, ylabel: str, path: Path, log_y: bool) -> None:
    fig, ax = plt.subplots(figsize=(8.0, 4.8))
    for scenario in SCENARIOS:
        xs, ys = series(rows, scenario, field)
        if not xs:
            continue
        if log_y:
            ys = [max(y, LOG_FLOOR) for y in ys]
        ax.plot(xs, ys, marker="o", label=scenario)
    ax.set_xlabel("Requested Es/N0 (dB)")
    ax.set_ylabel(ylabel)
    if log_y:
        ax.set_yscale("log")
        ax.set_ylim(LOG_FLOOR, 1.0)
    ax.grid(True, which="both", linestyle=":")
    ax.legend(fontsize=8)
    fig.tight_layout()
    fig.savefig(path, dpi=140)
    plt.close(fig)


def plot_cfo(rows: list[dict], path: Path) -> None:
    fig, ax = plt.subplots(figsize=(8.0, 4.8))
    grouped: dict[float, list[dict]] = defaultdict(list)
    for row in rows:
        name = row["scenario"]
        if name == "urban_stationary" or name.startswith("urban_stationary_cfo_"):
            grouped[float(row["freq_offset_hz"])].append(row)
    for offset in sorted(grouped):
        picked = sorted(grouped[offset], key=lambda row: float(row["snr_db"]))
        xs = []
        ys = []
        for row in picked:
            value = row["fer_mean"]
            if value is None or value == "":
                continue
            xs.append(float(row["snr_db"]))
            ys.append(max(float(value), LOG_FLOOR))
        if xs:
            ax.plot(xs, ys, marker="o", label=f"{offset:+.0f} Hz")
    ax.set_xlabel("Requested Es/N0 (dB)")
    ax.set_ylabel("Mean FER (log scale, zeros drawn at 1e-4)")
    ax.set_yscale("log")
    ax.set_ylim(LOG_FLOOR, 1.0)
    ax.grid(True, which="both", linestyle=":")
    ax.legend(fontsize=8, ncol=2)
    fig.tight_layout()
    fig.savefig(path, dpi=140)
    plt.close(fig)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("results_dir")
    args = parser.parse_args()
    root = Path(args.results_dir)
    rows = load_rows(root / "results_mean.csv")
    plot_metric(rows, "fer_mean", "Mean FER (log scale, zeros drawn at 1e-4)", root / "fer_vs_snr.png", True)
    plot_metric(rows, "pesq_mean", "Mean PESQ", root / "pesq_vs_snr.png", False)
    plot_metric(
        rows,
        "ber_after_ldpc_mean",
        "Mean BER after LDPC (log scale, zeros drawn at 1e-4)",
        root / "ber_after_ldpc_vs_snr.png",
        True,
    )
    plot_metric(rows, "stoi_mean", "Mean STOI", root / "stoi_vs_snr.png", False)
    plot_cfo(rows, root / "urban_stationary_cfo_fer_vs_snr.png")


if __name__ == "__main__":
    main()
