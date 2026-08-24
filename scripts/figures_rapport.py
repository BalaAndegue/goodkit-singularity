#!/usr/bin/env python3
"""Diagrammes du rapport GOODKIT / Singularity, à partir des consoles de campagne."""

from __future__ import annotations

import argparse
import os
import re
from pathlib import Path

os.environ.setdefault("MPLBACKEND", "Agg")

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, FancyArrowPatch

NAVY = "#1B2A4A"
GOLD = "#C9A227"
GREEN = "#248255"
RED = "#AA3737"
BLUE = "#085099"
GREY = "#5A6570"
FILL = "#F5F7FA"
WHITE = "#FFFFFF"

plt.rcParams.update(
    {
        "font.family": "DejaVu Sans",
        "font.size": 10,
        "axes.edgecolor": NAVY,
        "axes.labelcolor": NAVY,
        "xtick.color": NAVY,
        "ytick.color": NAVY,
        "text.color": NAVY,
        "figure.facecolor": WHITE,
        "axes.facecolor": WHITE,
        "savefig.bbox": "tight",
        "savefig.dpi": 160,
    }
)


def parse_campaign(target: Path, observer: Path) -> dict:
    t = target.read_text(errors="replace")
    o = observer.read_text(errors="replace")

    def first(pat: str, text: str, default: str = "") -> str:
        m = re.search(pat, text)
        return m.group(1) if m else default

    pid = first(r"MARKER_PID=(\d+)", t, "399")
    built_t = first(r"Target VM built in (\d+) µs", t, "0")
    built_o = first(r"Observer 0 built in (\d+) µs", o if "Observer 0 built" in o else t, "0")
    if built_o == "0":
        built_o = first(r"Observer 0 built in (\d+) µs", t, "0")
    nproc = first(r"total target processes observed: (\d+)", o, "0")
    hidden = "hidden" in first(r"MARKER_PROC_AFTER=(\w+)", t, "")
    step1 = "STEP1 kernel-state" in o
    step2 = "DETECTED module name=singularity" in o and "STEP2 attribution" in o
    return {
        "pid": int(pid) if pid.isdigit() else 399,
        "target_us": int(built_t) if built_t.isdigit() else 0,
        "observer_us": int(built_o) if built_o.isdigit() else 0,
        "nproc": int(nproc) if nproc.isdigit() else 0,
        "hidden": hidden,
        "step1": step1,
        "step2": step2,
        "bytes_target": target.stat().st_size,
    }


def save(fig, path: Path) -> None:
    fig.savefig(path, facecolor=WHITE)
    plt.close(fig)
    print("wrote", path)


def fig_timeline(out: Path, data: dict) -> None:
    fig, ax = plt.subplots(figsize=(10.2, 3.6))
    steps = [
        (0.0, "Boot\nFirecracker", GOLD),
        (1.1, "insmod\nsingularity.ko", BLUE),
        (2.2, f"État initial\npid {data['pid']} dans /proc", GREEN),
        (3.3, "kill -59\nfiltre getdents", RED),
        (4.4, "Observeur\nsleep 4 s", GREY),
        (5.5, "STEP1\ntask_struct", GREEN),
        (6.6, "STEP2\nmodules", NAVY),
    ]
    ax.set_xlim(-0.3, 7.6)
    ax.set_ylim(0.15, 1.55)
    ax.plot([0, 7.1], [0.72, 0.72], color=NAVY, lw=2, zorder=1)
    for x, label, color in steps:
        ax.scatter([x], [0.72], s=90, color=color, zorder=3, edgecolors=NAVY, linewidths=0.6)
        ax.text(x, 1.18, label, ha="center", va="bottom", fontsize=8.5, color=NAVY)
        ax.plot([x, x], [0.72, 1.05], color=color, lw=1.1, zorder=2)
    ax.text(
        3.55,
        0.28,
        "Fenêtre utile : avant list_del du module (~5 s). IOCTL 21 à t≈4 s côté observeur.",
        ha="center",
        fontsize=8.2,
        color=GREY,
    )
    ax.axis("off")
    ax.set_title("Chronologie de la campagne Singularity (Firecracker / KVM)", loc="left", fontsize=12, pad=8)
    save(fig, out)


def fig_crossview(out: Path, data: dict) -> None:
    fig, ax = plt.subplots(figsize=(8.8, 4.4))
    labels = ["pid dans /proc", "pid dans task_struct", "module singularity"]
    avant = [1, 1, 1]
    # Après kill -59, à t≈4 s : /proc cache le pid ; task_struct et
    # la liste des modules ne sont pas encore unlinkées (list_del vers 5 s).
    apres_guest = [0, 1, 1]
    apres_vmi = [1, 1, 1]
    x = range(len(labels))
    w = 0.25
    ax.bar([i - w for i in x], avant, w, label="État initial", color=BLUE, zorder=2)
    ax.bar(list(x), apres_guest, w, label="Après hide, in-guest", color=RED, zorder=2)
    ax.bar([i + w for i in x], apres_vmi, w, label="Après hide, VMI (4 s)", color=GREEN, zorder=2)
    ax.set_xticks(list(x))
    ax.set_xticklabels(labels)
    ax.set_ylim(0, 1.35)
    ax.set_yticks([0, 1])
    ax.set_yticklabels(["absent", "présent"])
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)
    ax.legend(frameon=False, loc="upper right")
    ax.set_title(
        f"Cross-view, pid {data['pid']} — ce que /proc cache, ce que GOODKIT lit",
        loc="left",
        fontsize=12,
        pad=8,
    )
    ax.axhline(0, color=NAVY, lw=0.6)
    save(fig, out)


def fig_surfaces(out: Path) -> None:
    fig, ax = plt.subplots(figsize=(8.8, 4.6))
    names = [
        "Processus sg_marker",
        "Module .ko (< 5 s)",
        "Module .ko (> 5 s)",
        "Fichiers / dossiers",
        "Socket 8081",
        "Maps eBPF",
        "Journaux dmesg",
        "LKRG",
    ]
    vmi = [1, 1, 0, 0, 0, 0, 0, 0]
    proc = [0, 0, 0, 0, 0, 0, 0, 0]
    y = range(len(names))
    ax.barh([i + 0.18 for i in y], vmi, 0.32, label="Détecté par VMI aujourd'hui", color=GREEN)
    ax.barh([i - 0.18 for i in y], proc, 0.32, label="Visible dans /proc après hide", color=RED)
    ax.set_yticks(list(y))
    ax.set_yticklabels(names)
    ax.set_xlim(0, 1.15)
    ax.set_xticks([0, 1])
    ax.set_xticklabels(["non", "oui"])
    ax.invert_yaxis()
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)
    ax.legend(frameon=False, loc="lower right")
    ax.set_title("Portée de la détection : surfaces Singularity vs walker actuel", loc="left", fontsize=12, pad=8)
    save(fig, out)


def _box(ax, x, y, w, h, text, fc, ec=NAVY):
    p = FancyBboxPatch(
        (x, y),
        w,
        h,
        boxstyle="round,pad=0.012,rounding_size=0.04",
        linewidth=1.1,
        facecolor=fc,
        edgecolor=ec,
    )
    ax.add_patch(p)
    ax.text(x + w / 2, y + h / 2, text, ha="center", va="center", fontsize=8.2, color=NAVY)


def fig_integration(out: Path) -> None:
    fig, ax = plt.subplots(figsize=(10.6, 4.5))
    ax.set_xlim(0, 10.4)
    ax.set_ylim(0, 4.8)
    ax.axis("off")
    ax.set_title("Chaîne d'intégration du cas d'usage dans GOODKIT", loc="left", fontsize=12, pad=4)

    _box(ax, 0.2, 3.3, 2.35, 1.1, "Payload\nusecase/singularity/\ngetdents, kill -59", FILL)
    _box(ax, 2.8, 3.3, 2.35, 1.1, "Guest\ninit.sh + .ko\nMARKER_PID", FILL)
    _box(ax, 5.4, 3.3, 2.35, 1.1, "Observeur /app\nid=16, mode=1\nioctl_injector", FILL, GREEN)
    _box(ax, 8.0, 3.3, 2.2, 1.1, "Firecracker\ncfg + campagne\nsocket API", FILL)

    _box(ax, 0.55, 1.65, 2.7, 1.1, "UAPI\nIOCTL nr=21\nobserver_use_case_args", FILL, BLUE)
    _box(ax, 3.7, 1.65, 2.8, 1.1, "Transporteur\ncopy_from_user\nswitch case 21", FILL, BLUE)
    _box(ax, 6.95, 1.65, 2.9, 1.1, "Walker noyau\nuse_case_singularity.c", FILL, GOLD)

    _box(ax, 1.2, 0.2, 3.5, 1.0, "STEP1  for_each_process_in_target", "#E6F4EC")
    _box(ax, 5.5, 0.2, 3.7, 1.0, "STEP2  scan_modules_for_singularity", "#EEF3FA")

    def arrow(x1, y1, x2, y2):
        ax.add_patch(
            FancyArrowPatch(
                (x1, y1),
                (x2, y2),
                arrowstyle="-|>",
                mutation_scale=11,
                lw=1.15,
                color=NAVY,
            )
        )

    for x in (2.55, 5.15, 7.75):
        arrow(x, 3.85, x + 0.24, 3.85)
    arrow(1.9, 3.3, 1.9, 2.75)
    arrow(3.25, 2.2, 3.7, 2.2)
    arrow(6.5, 2.2, 6.95, 2.2)
    arrow(8.4, 1.65, 7.35, 1.2)
    arrow(7.4, 1.65, 2.95, 1.2)
    save(fig, out)


def fig_boot(out: Path, data: dict) -> None:
    fig, ax = plt.subplots(figsize=(7.2, 3.8))
    names = ["Cible\n(1024 MiB)", "Observeur\n(2048 MiB)"]
    vals = [data["target_us"] / 1000.0, data["observer_us"] / 1000.0]
    bars = ax.bar(names, vals, color=[BLUE, GOLD], width=0.45, zorder=2)
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)
    ax.set_ylabel("Temps de construction (ms)")
    ax.set_title("Construction des deux microVM dans le même processus Firecracker", loc="left", fontsize=11, pad=8)
    for b, v in zip(bars, vals):
        ax.text(b.get_x() + b.get_width() / 2, v + 1.2, f"{v:.1f} ms", ha="center", fontsize=9)
    ymax = max(vals) if vals else 1
    ax.set_ylim(0, ymax * 1.25 + 8)
    save(fig, out)


def fig_step12(out: Path, data: dict) -> None:
    fig, ax = plt.subplots(figsize=(9.6, 3.4))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, 3.2)
    ax.axis("off")
    ax.set_title("Méthode observeur : comparaison puis attribution", loc="left", fontsize=12, pad=4)
    boxes = [
        (0.2, 1.0, 2.2, 1.4, "1. Élément\npid dans /proc", FILL),
        (2.7, 1.0, 2.3, 1.4, "2. Modification\nkill -59", "#F8E8E8"),
        (5.3, 1.0, 2.2, 1.4, "STEP1\ntask_struct\nencore là", "#E6F4EC"),
        (7.8, 1.0, 2.0, 1.4, "STEP2\nmodule\nsingularity", "#EEF3FA"),
    ]
    for x, y, w, h, text, fc in boxes:
        _box(ax, x, y, w, h, text, fc)
    for x in (2.4, 5.0, 7.5):
        ax.annotate("", xy=(x + 0.28, 1.7), xytext=(x, 1.7), arrowprops=dict(arrowstyle="-|>", color=NAVY, lw=1.2))
    ok1 = "oui" if data["step1"] else "non"
    ok2 = "oui" if data["step2"] else "non"
    ax.text(6.4, 0.35, f"Campagne de référence : STEP1 = {ok1}, STEP2 = {ok2}, {data['nproc']} processus VMI.", fontsize=8.5, color=GREY)
    save(fig, out)


def main() -> None:
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--campagne",
        default=str(root / "documents/rapports/campagne_2026-08-24_live"),
    )
    parser.add_argument("--out", default=str(root / "documents/rapports/figures"))
    args = parser.parse_args()
    camp = Path(args.campagne)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    data = parse_campaign(camp / "console_target.out", camp / "observer_console.txt")
    fig_timeline(out / "diag_timeline.png", data)
    fig_crossview(out / "diag_crossview.png", data)
    fig_surfaces(out / "diag_surfaces.png")
    fig_integration(out / "diag_integration.png")
    fig_boot(out / "diag_boot.png", data)
    fig_step12(out / "diag_step12.png", data)
    print("pid", data["pid"], "nproc", data["nproc"], "target_ms", data["target_us"] / 1000)


if __name__ == "__main__":
    main()
