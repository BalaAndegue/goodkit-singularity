#!/usr/bin/env python3
"""Schémas synthétiques pour le rapport Singularity / GOODKIT (matplotlib)."""

from __future__ import annotations

import os
from pathlib import Path

os.environ.setdefault("MPLBACKEND", "Agg")
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, FancyArrowPatch

INK = "#111111"
HOST = "#E8EEF7"
FC = "#D6EAF8"
OBS = "#D5F5E3"
TGT = "#FADBD8"
ACC = "#FCF3CF"
WHITE = "#FFFFFF"


def box(ax, x, y, w, h, text, fc=WHITE, ec=INK, fs=9):
    p = FancyBboxPatch(
        (x, y), w, h, boxstyle="round,pad=0.02,rounding_size=0.08",
        linewidth=1.2, edgecolor=ec, facecolor=fc, zorder=2,
    )
    ax.add_patch(p)
    ax.text(x + w / 2, y + h / 2, text, ha="center", va="center", fontsize=fs, color=INK, zorder=3)


def arrow(ax, x1, y1, x2, y2, text=None):
    ax.add_patch(
        FancyArrowPatch(
            (x1, y1), (x2, y2), arrowstyle="-|>", mutation_scale=12,
            linewidth=1.1, color=INK, zorder=4,
        )
    )
    if text:
        ax.text((x1 + x2) / 2, (y1 + y2) / 2 + 0.15, text, ha="center", fontsize=8, color=INK)


def fig_architecture(out: Path) -> None:
    fig, ax = plt.subplots(figsize=(10, 5.2))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, 5.2)
    ax.axis("off")
    ax.set_title(
        "Architecture expérimentale — GOODKIT + Singularity (vue jury)",
        loc="left", fontsize=11, fontweight="bold", pad=10,
    )
    box(ax, 0.3, 4.0, 9.4, 0.75, "Hôte Linux + KVM", fc=HOST)
    box(ax, 0.5, 1.0, 9.0, 2.7, "Firecracker (fork GOODKIT) — un processus VMM", fc=FC)
    box(ax, 0.8, 1.3, 3.8, 2.1, "MicroVM cible (1 GiB)\nlinux-6.18 + singularity.ko\n/proc filtré · task_struct intact", fc=TGT)
    box(ax, 5.4, 1.3, 3.8, 2.1, "MicroVM observeur (2 GiB)\nwalker STEP1 / STEP2\nIOCTL 21 · /app", fc=OBS)
    arrow(ax, 4.6, 2.35, 5.4, 2.35, "mmap RAM cible")
    box(ax, 3.2, 0.15, 3.6, 0.65, "Résultat : anomalie cross-view\n+ corrélation module (fenêtre temporelle)", fc=ACC, fs=8)
    arrow(ax, 2.7, 1.3, 4.2, 0.85)
    arrow(ax, 7.3, 1.3, 5.8, 0.85)
    fig.savefig(out, dpi=180, bbox_inches="tight", facecolor=WHITE)
    plt.close(fig)
    print("wrote", out)


def fig_timeline(out: Path) -> None:
    fig, ax = plt.subplots(figsize=(10, 3.8))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, 3.8)
    ax.axis("off")
    ax.set_title(
        "Chronologie Singularity — fenêtre d'observation STEP1 / STEP2",
        loc="left", fontsize=11, fontweight="bold", pad=10,
    )
    steps = [
        (0.5, "insmod\nsingularity.ko", TGT),
        (2.0, "Processus\nmasqué (/proc)", TGT),
        (3.5, "STEP1\nanomalie cross-view", OBS),
        (5.0, "Module\nencore listé", ACC),
        (6.5, "STEP2\ncorrélation", OBS),
        (8.0, "list_del\n(~5 s)", "#E5E7E9"),
    ]
    ax.plot([0.5, 8.5], [1.8, 1.8], color=INK, lw=2, zorder=1)
    for x, lab, fc in steps:
        box(ax, x - 0.45, 1.55, 0.9, 0.55, lab, fc=fc, fs=7.5)
        ax.plot([x, x], [1.55, 1.8], color=INK, lw=0.8)
    ax.axvspan(3.0, 5.5, ymin=0.05, ymax=0.35, color=OBS, alpha=0.35, zorder=0)
    ax.text(4.25, 0.35, "Fenêtre STEP2 possible (protocole C : 100 % si t≤4 s, 0 % si t≥5 s)", ha="center", fontsize=8.5)
    ax.text(5.0, 2.85, "STEP1 reste observable après list_del", ha="center", fontsize=8.5, style="italic")
    fig.savefig(out, dpi=180, bbox_inches="tight", facecolor=WHITE)
    plt.close(fig)
    print("wrote", out)


def main() -> None:
    root = Path(__file__).resolve().parents[1]
    out = root / "documents/rapports/figures"
    out.mkdir(parents=True, exist_ok=True)
    fig_architecture(out / "fig_jury_architecture.png")
    fig_timeline(out / "fig_jury_timeline_step12.png")


if __name__ == "__main__":
    main()
