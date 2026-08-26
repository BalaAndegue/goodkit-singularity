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
from matplotlib.patches import FancyArrowPatch, FancyBboxPatch, Polygon, Rectangle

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


# Palette alignée sur les schémas GOODKIT (papier Inside Out).
INK = "#111111"
GUEST_F, GUEST_E = "#F6D5D5", "#C0392B"
OBS_F, OBS_E = "#D6EAF8", "#2E86C1"
NEW_F, NEW_E = "#FCF3CF", "#B7950B"
HELP_F, HELP_E = "#D5F5E3", "#1E8449"
USER_F, USER_E = "#FADBD8", "#922B21"
OTHER_F, OTHER_E = "#F5CBA7", "#AF601A"
PLAIN_F, PLAIN_E = "#FFFFFF", "#111111"
GREY_F = "#F4F6F7"


def _rect(ax, x, y, w, h, *, fc=PLAIN_F, ec=INK, lw=1.05, ls="-", z=2, radius=0.0):
    if radius:
        p = FancyBboxPatch(
            (x, y),
            w,
            h,
            boxstyle=f"round,pad=0.0,rounding_size={radius}",
            linewidth=lw,
            linestyle=ls,
            facecolor=fc,
            edgecolor=ec,
            zorder=z,
        )
    else:
        p = Rectangle((x, y), w, h, linewidth=lw, linestyle=ls, facecolor=fc, edgecolor=ec, zorder=z)
    ax.add_patch(p)
    return p


def _frame(ax, x, y, w, h, title, *, fc="none", ec=INK, lw=1.2, ls="-", radius=0.04):
    fill = WHITE if fc == "none" else fc
    _rect(ax, x, y, w, h, fc=fill, ec=ec, lw=lw, ls=ls, z=1, radius=radius)
    ax.text(
        x + 0.10,
        y + h - 0.07,
        title,
        ha="left",
        va="top",
        fontsize=8.3,
        fontweight="bold",
        color=INK,
        zorder=4,
    )


def _comp(ax, x, y, w, h, text, *, fc=PLAIN_F, ec=INK, lw=0.95, fs=7.1, weight="normal", ls="-"):
    _rect(ax, x, y, w, h, fc=fc, ec=ec, lw=lw, ls=ls, z=3)
    ax.text(
        x + w / 2,
        y + h / 2,
        text,
        ha="center",
        va="center",
        fontsize=fs,
        color=INK,
        zorder=4,
        fontweight=weight,
        linespacing=1.28,
    )


def _stack(ax, x, y, w, h, text, *, fc=PLAIN_F, ec=INK, n=3):
    for i in range(n - 1, -1, -1):
        dx, dy = 0.07 * i, 0.07 * i
        _rect(ax, x + dx, y + dy, w, h, fc=fc, ec=ec, lw=0.9, z=2 + (n - i))
    ax.text(x + w / 2, y + h / 2 + 0.05, text, ha="center", va="center", fontsize=7.0, color=INK, zorder=8)


def _arrow(ax, x1, y1, x2, y2, *, text=None, text_off=(0.0, 0.12), lw=1.05, style="-|>"):
    ax.add_patch(
        FancyArrowPatch(
            (x1, y1),
            (x2, y2),
            arrowstyle=style,
            mutation_scale=10,
            lw=lw,
            color=INK,
            zorder=5,
            shrinkA=1,
            shrinkB=1,
        )
    )
    if text:
        ax.text((x1 + x2) / 2 + text_off[0], (y1 + y2) / 2 + text_off[1], text, ha="center", va="bottom", fontsize=6.4, color=INK, zorder=6)


def _double(ax, x1, y1, x2, y2):
    """Canal de transport (double trait des schémas GOODKIT)."""
    ax.plot([x1, x2], [y1 + 0.045, y2 + 0.045], color=INK, lw=1.2, zorder=5, solid_capstyle="butt")
    ax.plot([x1, x2], [y1 - 0.045, y2 - 0.045], color=INK, lw=1.2, zorder=5, solid_capstyle="butt")


def _channel_h(ax, x1, x2, y, label=None):
    _double(ax, x1, y, x2, y)
    if label:
        ax.text((x1 + x2) / 2, y + 0.14, label, ha="center", va="bottom", fontsize=6.5, color=INK, zorder=6)


def _bidir(ax, x1, x2, y, label=None):
    ax.annotate(
        "",
        xy=(x2, y),
        xytext=(x1, y),
        arrowprops=dict(arrowstyle="<|-|>", color=INK, lw=1.15, mutation_scale=10),
        zorder=5,
    )
    if label:
        ax.text((x1 + x2) / 2, y + 0.14, label, ha="center", va="bottom", fontsize=6.6, color=INK, zorder=6)


def _legend(ax, x, y, items):
    h = 0.28 + 0.32 * len(items)
    w = 2.55
    _rect(ax, x, y, w, h, fc=WHITE, ec=INK, lw=0.9, z=6)
    yy = y + h - 0.18
    for fc, ec, lab in items:
        _rect(ax, x + 0.12, yy - 0.11, 0.28, 0.18, fc=fc, ec=ec, lw=0.8, z=7)
        ax.text(x + 0.50, yy - 0.02, lab, ha="left", va="center", fontsize=6.6, color=INK, zorder=7)
        yy -= 0.30


def _schema(figsize, xlim, ylim):
    fig, ax = plt.subplots(figsize=figsize)
    ax.set_xlim(*xlim)
    ax.set_ylim(*ylim)
    ax.set_aspect("equal")
    ax.axis("off")
    return fig, ax


def _legend_h(ax, x, y, items):
    xx = x
    for fc, ec, lab in items:
        _rect(ax, xx, y, 0.28, 0.18, fc=fc, ec=ec, lw=0.8, z=7)
        ax.text(xx + 0.36, y + 0.09, lab, ha="left", va="center", fontsize=6.7, color=INK, zorder=7)
        xx += 2.70


def save_schema(fig, path: Path) -> None:
    fig.savefig(path, facecolor=WHITE, dpi=180, bbox_inches="tight", pad_inches=0.10)
    plt.close(fig)
    print("wrote", path)


def fig_integration(out: Path) -> None:
    """Figure 8 — architecture d'intégration, style schémas GOODKIT."""
    fig, ax = _schema((13.40, 8.70), (0, 13.40), (0, 8.70))

    _legend_h(
        ax,
        0.22,
        8.38,
        [
            (PLAIN_F, INK, "déjà dans GOODKIT"),
            (NEW_F, NEW_E, "ajouté (ce travail)"),
            (GUEST_F, GUEST_E, "cible / payload"),
            (OBS_F, OBS_E, "observeur"),
        ],
    )

    _frame(ax, 0.18, 0.88, 13.04, 7.28, "Firecracker  —  un processus VMM (GOODKIT)", lw=1.35)

    _frame(
        ax, 0.38, 4.55, 6.22, 3.35,
        "Observeur  (guest, 2 GiB, observer.ext4)",
        fc=OBS_F, ec=OBS_E, ls="--", radius=0.05,
    )
    _comp(
        ax, 0.55, 6.05, 2.88, 1.50,
        "ObserverModule  (fourni)\n/app  ioctl_injector\nid=16   mode=1   pid=0\nsleep 4 s  puis IOCTL",
        fc=USER_F, ec=USER_E, fs=6.6,
    )
    _comp(
        ax, 3.55, 6.05, 2.88, 1.50,
        "RequestParserObserver\nobserver_use_case_args\nuse_case_id · mode · flags",
        fc=HELP_F, ec=HELP_E, fs=6.6,
    )
    _arrow(ax, 3.43, 6.80, 3.55, 6.80, text="uses")
    _comp(
        ax, 0.55, 4.75, 5.88, 1.15,
        "TransporterFrontend   « interface »   IOCTL nr=21\nvirtio_observer  côté observeur",
        fc=NEW_F, ec=NEW_E, fs=7.0,
    )
    _arrow(ax, 3.48, 6.05, 3.48, 5.90)

    _frame(ax, 6.82, 4.55, 6.18, 3.35, "VMM  (espace utilisateur Firecracker)", fc=WHITE, radius=0.05)
    _comp(ax, 7.00, 6.05, 2.78, 1.50, "VMObserver\n(existant GOODKIT)", fc=OTHER_F, ec=OTHER_E, fs=6.8)
    _comp(ax, 10.00, 6.05, 2.80, 1.50, "TransportController\nhandle_request", fc=OTHER_F, ec=OTHER_E, fs=6.8)
    _comp(
        ax, 7.00, 4.75, 5.80, 1.15,
        "TransporterBackend   (ajouté)\ncopy_from_user  ·  switch (nr) case 21",
        fc=NEW_F, ec=NEW_E, fs=7.0,
    )
    _arrow(ax, 9.88, 6.80, 10.00, 6.80)
    _arrow(ax, 9.90, 6.05, 9.90, 5.90)

    _channel_h(ax, 6.43, 7.00, 5.32, "canal transporteur  nr=21")

    _frame(
        ax, 0.38, 1.10, 6.22, 3.20,
        "Cible  (1 GiB, linux-6.18, guest-bloated.ext4)",
        fc=GUEST_F, ec=GUEST_E, radius=0.05,
    )
    _comp(ax, 0.55, 2.35, 1.90, 1.55, "init.sh\ninsmod /singularity.ko\nMARKER_PID", fc=PLAIN_F, fs=6.6)
    _comp(ax, 2.55, 2.35, 1.90, 1.55, "Program\nsleep → sg_marker\npid 399  (prctl)", fc=PLAIN_F, fs=6.6)
    _comp(
        ax, 4.55, 2.35, 1.88, 1.55,
        "singularity.ko\ngetdents, kill -59\nlist_del @ 5000 ms",
        fc=NEW_F, ec=NEW_E, fs=6.5, weight="bold",
    )
    _comp(
        ax, 0.55, 1.28, 5.88, 0.92,
        "/proc : pid filtré après hide     ·     task_struct : encore chaîné\nmodules : listé jusqu'à list_del (~5 s)",
        fc=WHITE, fs=6.4,
    )

    _frame(
        ax, 6.82, 1.10, 6.18, 3.20,
        "Walker noyau observeur  —  use_case_singularity.c",
        fc=WHITE, radius=0.05,
    )
    _comp(
        ax, 7.00, 2.55, 5.82, 1.35,
        "obs_qrspin_lock (tasklist_lock)   puis   for_each_process_in_target\nne lit pas /proc   ·   compare l'élément au marqueur sg_marker",
        fc=NEW_F, ec=NEW_E, fs=6.5,
    )
    _comp(
        ax, 7.00, 1.28, 2.78, 1.12,
        "STEP1\nHIDDEN_MARKER_FOUND\npid dans task_struct",
        fc=HELP_F, ec=HELP_E, fs=6.5, weight="bold",
    )
    _comp(
        ax, 10.00, 1.28, 2.80, 1.12,
        "STEP2\nscan_modules_for_singularity\nDETECTED name=singularity",
        fc=OBS_F, ec=OBS_E, fs=6.4, weight="bold",
    )
    _arrow(ax, 9.78, 1.84, 10.00, 1.84, text="si marqueur")
    ax.annotate(
        "",
        xy=(6.60, 1.90),
        xytext=(6.82, 1.90),
        arrowprops=dict(arrowstyle="-|>", color=INK, lw=1.1, mutation_scale=9),
        zorder=5,
    )
    ax.text(6.71, 2.08, "lecture\ntask_struct / modules", ha="center", va="bottom", fontsize=6.2, color=INK, zorder=6)

    _rect(ax, 0.18, 0.14, 13.04, 0.58, fc=GREY_F, ec=INK, lw=1.05)
    ax.text(
        6.70, 0.43,
        "Linux hôte  ·  KVM (non modifié)  ·  politique ObserverAfterTarget",
        ha="center", va="center", fontsize=8.0, color=INK,
    )
    _arrow(ax, 6.70, 0.88, 6.70, 0.72)

    save_schema(fig, out)


def fig_chaine(out: Path) -> None:
    """Figure 9 — banc expérimental, style VMM / observeur GOODKIT."""
    fig, ax = _schema((13.15, 8.35), (0, 13.15), (0, 8.35))

    _legend_h(
        ax, 0.25, 8.05,
        [
            (NEW_F, NEW_E, "ajouté (ce travail)"),
            (GUEST_F, GUEST_E, "cible"),
            (OBS_F, OBS_E, "observeur"),
            (PLAIN_F, INK, "déjà dans GOODKIT"),
        ],
    )

    _comp(ax, 0.25, 7.12, 3.55, 0.72, "cfg_singularity.yml\n1024 MiB + 2048 MiB · noyau 6.18", fc=NEW_F, ec=NEW_E, fs=6.8)
    _comp(ax, 4.15, 7.12, 4.20, 0.72, "run_singularity_campaign.sh\ntimeout --foreground · stdin fermé · pas --no-api", fc=NEW_F, ec=NEW_E, fs=6.8)
    _comp(ax, 8.70, 7.12, 4.15, 0.72, "socket API Firecracker\nObserverAfterTarget", fc=PLAIN_F, fs=6.8)
    _arrow(ax, 3.80, 7.48, 4.15, 7.48)
    _arrow(ax, 8.35, 7.48, 8.70, 7.48)
    _arrow(ax, 6.25, 7.12, 6.25, 6.90)

    _frame(ax, 0.22, 1.55, 12.70, 5.35, "VMM   Firecracker  (un seul processus, espace utilisateur)", lw=1.35, radius=0.05)

    _frame(ax, 0.48, 3.55, 5.72, 3.05, "Cible", fc=GUEST_F, ec=GUEST_E, radius=0.08)
    _comp(
        ax, 0.68, 4.85, 5.32, 1.35,
        "linux-6.18  ·  guest-bloated.ext4  ·  1024 MiB\ninsmod /singularity.ko\nhide (kill -59)  ·  ps /proc  ·  guest ready",
        fc=WHITE, fs=7.0,
    )
    _comp(
        ax, 0.68, 3.75, 5.32, 0.95,
        "Payload usecase/singularity/\ngetdents · kill · list_del @ 5 s",
        fc=NEW_F, ec=NEW_E, fs=6.7,
    )

    _frame(ax, 6.95, 3.55, 5.72, 3.05, "Observeur", fc=OBS_F, ec=OBS_E, ls="--", lw=1.25, radius=0.08)
    _comp(
        ax, 7.15, 4.85, 5.32, 1.35,
        "linux-6.18  ·  observer.ext4  ·  2048 MiB\nmmap RAM cible (1 GiB)  ·  /app\nUSE_CASE_ROOTKIT_SINGULARITY  0  1",
        fc=WHITE, fs=7.0,
    )
    _comp(
        ax, 7.15, 3.75, 5.32, 0.95,
        "IOCTL nr=21  après sleep 4 s\nwalker STEP1 puis STEP2",
        fc=NEW_F, ec=NEW_E, fs=6.7,
    )

    _bidir(ax, 6.20, 6.95, 5.08, "membrane  (RAM cible)")

    _frame(ax, 0.48, 1.75, 12.20, 1.55, "Services VMM", fc=WHITE, radius=0.04)
    _comp(ax, 0.68, 1.95, 2.75, 0.95, "émulation\npériphériques / virtio", fc=OBS_F, ec=OBS_E, fs=6.7)
    _comp(ax, 3.58, 1.95, 2.75, 0.95, "émulation I/O", fc=OBS_F, ec=OBS_E, fs=6.7)
    _comp(ax, 6.48, 1.95, 2.75, 0.95, "autres services\n(existant GOODKIT)", fc=PLAIN_F, fs=6.7)
    _comp(ax, 9.38, 1.95, 3.08, 0.95, "gestion observeur", fc=GREY_F, ec="#5D6D7E", fs=6.8, ls="--")

    _arrow(ax, 3.34, 3.55, 3.34, 2.90)
    _arrow(ax, 9.81, 3.55, 9.81, 2.90)

    ax.plot([0.22, 12.92], [1.38, 1.38], color=INK, ls=":", lw=1.1, zorder=2)
    ax.text(0.35, 1.42, "espace noyau hôte", ha="left", va="bottom", fontsize=6.6, color=INK)

    _rect(ax, 0.22, 0.20, 12.70, 0.98, fc=WHITE, ec=INK, lw=1.15)
    ax.text(6.57, 0.69, "KVM", ha="center", va="center", fontsize=11, fontweight="bold", color=INK)
    _arrow(ax, 6.57, 1.75, 6.57, 1.18)

    save_schema(fig, out)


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
    """Figure 17 — protocole STEP1/STEP2, style flux d'observation GOODKIT."""
    fig, ax = _schema((13.20, 9.15), (0, 13.20), (0, 9.15))

    pid = data["pid"]
    ok1 = "oui" if data["step1"] else "non"
    ok2 = "oui" if data["step2"] else "non"
    nproc = data["nproc"]
    t_ms = data["target_us"] / 1000.0
    o_ms = data["observer_us"] / 1000.0

    _legend_h(
        ax, 0.25, 8.78,
        [
            (GUEST_F, GUEST_E, "vue in-guest (/proc)"),
            (OBS_F, OBS_E, "vue VMI (observeur)"),
            (HELP_F, HELP_E, "STEP1 comparaison"),
            (NEW_F, NEW_E, "STEP2 attribution"),
        ],
    )

    _frame(ax, 0.22, 0.70, 6.28, 7.88, "Cible  —  vue in-guest", fc=GUEST_F, ec=GUEST_E, radius=0.05)
    _frame(ax, 6.70, 0.70, 6.28, 7.88, "Observeur  —  vue VMI", fc=OBS_F, ec=OBS_E, ls="--", radius=0.05)

    ax.scatter([3.36], [8.12], s=42, color=INK, zorder=6)
    ax.scatter([9.84], [8.12], s=42, color=INK, zorder=6)
    ax.text(3.56, 8.12, "start", fontsize=6.5, va="center", color=INK)
    ax.text(10.04, 8.12, "start", fontsize=6.5, va="center", color=INK)

    _comp(ax, 0.45, 7.15, 5.82, 0.70, f"Construction microVM   {t_ms:.1f} ms   ·   1024 MiB", fc=WHITE, fs=7.0)
    _comp(ax, 6.93, 7.15, 5.82, 0.70, f"Construction microVM   {o_ms:.1f} ms   ·   2048 MiB", fc=WHITE, fs=7.0)
    _arrow(ax, 3.36, 8.05, 3.36, 7.85)
    _arrow(ax, 9.84, 8.05, 9.84, 7.85)

    _comp(
        ax, 0.45, 6.18, 5.82, 0.80,
        "insmod /singularity.ko\ntaint noyau  ·  vermagic 6.18.0  ·  279 Ko",
        fc=USER_F, ec=USER_E, fs=6.8,
    )
    _comp(ax, 6.93, 6.18, 5.82, 0.80, "sleep 4 s\n(avant list_del du module, ~5 s)", fc=WHITE, fs=7.0)
    _arrow(ax, 3.36, 7.15, 3.36, 6.98)
    _arrow(ax, 9.84, 7.15, 9.84, 6.98)

    _comp(
        ax, 0.45, 5.22, 5.82, 0.80,
        f"1. Élément d'état\npid {pid} présent dans /proc   (MARKER_COMM_BEFORE)",
        fc=WHITE, fs=6.8,
    )
    _comp(
        ax, 6.93, 5.22, 5.82, 0.80,
        "mmap de la RAM cible (1 GiB)\npas de dump hors ligne",
        fc=WHITE, fs=6.8,
    )
    _arrow(ax, 3.36, 6.18, 3.36, 6.02)
    _arrow(ax, 9.84, 6.18, 9.84, 6.02)

    _comp(
        ax, 0.45, 4.20, 5.82, 0.85,
        f"2. Modification   kill -59\ngetdents retire {pid} de /proc   ·   MARKER_PROC_AFTER=hidden",
        fc=USER_F, ec=USER_E, fs=6.7,
    )
    _comp(
        ax, 6.93, 4.20, 5.82, 0.85,
        "/app USE_CASE_ROOTKIT_SINGULARITY 0 1\nIOCTL nr=21  ·  mode 1  ·  pid heuristique 0",
        fc=NEW_F, ec=NEW_E, fs=6.7,
    )
    _arrow(ax, 3.36, 5.22, 3.36, 5.05)
    _arrow(ax, 9.84, 5.22, 9.84, 5.05)

    dia = Polygon(
        [(9.84, 3.95), (11.40, 3.48), (9.84, 3.01), (8.28, 3.48)],
        closed=True, facecolor=WHITE, edgecolor=INK, lw=1.05, zorder=4,
    )
    ax.add_patch(dia)
    ax.text(9.84, 3.48, f"pid {pid} dans\ntask_struct ?", ha="center", va="center", fontsize=6.6, color=INK, zorder=5)
    _arrow(ax, 9.84, 4.20, 9.84, 3.95)
    ax.text(10.08, 3.18, "oui", fontsize=6.5, color=INK)

    _comp(
        ax, 0.45, 2.95, 5.82, 1.05,
        f"/proc  :  pid {pid} absent\nps / pgrep ne voient plus sg_marker\n(le sleep existe toujours dans le scheduler)",
        fc=WHITE, fs=6.6,
    )
    _arrow(ax, 3.36, 4.20, 3.36, 4.00)
    _arrow(ax, 6.27, 3.48, 8.28, 3.48, text="cross-view")

    _comp(
        ax, 6.93, 2.05, 5.82, 0.82,
        f"STEP1  for_each_process_in_target\nHIDDEN_MARKER_FOUND pid={pid}  ·  comm=sg_marker",
        fc=HELP_F, ec=HELP_E, fs=6.6, weight="bold",
    )
    _arrow(ax, 9.84, 3.01, 9.84, 2.87)

    _comp(
        ax, 0.45, 1.00, 5.82, 1.20,
        "list_del du module vers t ≈ 5 s\nfenêtre STEP2 fermée ensuite\nreset dmesg  ·  socket 8081  ·  eBPF  : hors walker",
        fc=WHITE, fs=6.6,
    )
    _arrow(ax, 3.36, 2.95, 3.36, 2.20)

    _comp(
        ax, 6.93, 1.00, 5.82, 0.88,
        "STEP2  scan_modules_for_singularity\nDETECTED module name=singularity",
        fc=NEW_F, ec=NEW_E, fs=6.6, weight="bold",
    )
    _arrow(ax, 9.84, 2.05, 9.84, 1.88)

    ax.text(
        6.60, 0.32,
        f"Campagne de référence : STEP1 = {ok1},  STEP2 = {ok2},  {nproc} processus VMI,  "
        f"console cible {data['bytes_target']} octets.",
        ha="center", va="center", fontsize=7.4, color=INK,
    )

    save_schema(fig, out)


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
    fig_chaine(out / "diag_chaine.png")
    fig_boot(out / "diag_boot.png", data)
    fig_step12(out / "diag_step12.png", data)
    print("pid", data["pid"], "nproc", data["nproc"], "target_ms", data["target_us"] / 1000)


if __name__ == "__main__":
    main()
