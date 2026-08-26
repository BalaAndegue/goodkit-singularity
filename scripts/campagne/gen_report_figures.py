#!/usr/bin/env python3
"""Figures et extraits LaTeX pour le rapport — campagnes protocole A–E."""

from __future__ import annotations

import argparse
import csv
import json
import statistics
from pathlib import Path

import os

os.environ.setdefault("MPLBACKEND", "Agg")

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

NAVY = "#1B2A4A"
GREEN = "#248255"
BLUE = "#085099"
RED = "#AA3737"
GREY = "#5A6570"


def find_series(reports: Path, tag: str) -> dict[str, Path]:
    out: dict[str, Path] = {}
    for p in sorted(reports.glob(f"campagne_protocol_*_{tag}")):
        name = p.name
        # campagne_protocol_A_2026-08-25_eval
        parts = name.split("_")
        if len(parts) >= 4 and parts[2] in "ABCDE":
            out[parts[2]] = p
    return out


def load_csv(series: Path) -> list[dict]:
    path = series / "results.csv"
    if not path.is_file():
        return []
    with path.open(newline="") as f:
        return list(csv.DictReader(f))


def load_runs_from_series(series: Path) -> list[dict]:
    if not series.is_dir():
        return []
    csv_path = series / "results.csv"
    if csv_path.is_file():
        return load_csv(series)
    rows = []
    for mp in sorted(series.glob("run_*/run_meta.json")):
        rows.append(json.loads(mp.read_text()))
    return rows


def as_bool(v) -> bool:
    return str(v).lower() in ("true", "1", "yes")


def rate(rows: list[dict], key: str) -> float | None:
    if not rows:
        return None
    vals = [as_bool(r[key]) for r in rows if key in r and r[key] != ""]
    if not vals:
        return None
    return sum(vals) / len(vals)


def fig_protocol_c(out: Path, rows: list[dict]) -> None:
    by_sleep: dict[int, list[dict]] = {}
    for r in rows:
        s = r.get("observer_sleep_sec")
        if s:
            by_sleep.setdefault(int(float(s)), []).append(r)

    if not by_sleep:
        print("skip fig_protocol_c: no data")
        return

    sleeps = sorted(by_sleep)
    p1 = [rate(by_sleep[s], "step1") or 0 for s in sleeps]
    p2 = [rate(by_sleep[s], "step2") or 0 for s in sleeps]

    fig, ax = plt.subplots(figsize=(8.2, 4.2))
    ax.plot(sleeps, p1, "o-", color=GREEN, lw=2, label=r"$P(\mathrm{STEP1}=1 \mid t)$")
    ax.plot(sleeps, p2, "s-", color=BLUE, lw=2, label=r"$P(\mathrm{STEP2}=1 \mid t)$")
    ax.axvline(5, color=RED, ls="--", lw=1.2, label=r"list\_del $\approx$5 s")
    ax.set_xlabel("Délai observeur $t$ (s)")
    ax.set_ylabel("Taux de succès")
    ax.set_ylim(-0.05, 1.08)
    ax.set_xticks(sleeps)
    ax.set_yticks([0, 0.25, 0.5, 0.75, 1.0])
    ax.yaxis.set_major_formatter(plt.FuncFormatter(lambda y, _: f"{y:.0%}"))
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)
    ax.legend(frameon=False, loc="lower left")
    ax.set_title(
        "Protocole C — balayage temporel (répétitions par point)",
        loc="left",
        fontsize=11,
        pad=8,
    )
    fig.savefig(out, dpi=160, bbox_inches="tight", facecolor="white")
    plt.close(fig)
    print("wrote", out)


def pct(x: float | None) -> str:
    if x is None:
        return "---"
    return f"{x:.1%}".replace("%", r"\%")


def median_int(rows: list[dict], key: str) -> str:
    vals = [int(float(r[key])) for r in rows if r.get(key)]
    return "---" if not vals else str(int(statistics.median(vals)))


def median_ms(rows: list[dict]) -> str:
    vals = [int(float(r["wall_time_ms"])) for r in rows if r.get("wall_time_ms")]
    return "---" if not vals else f"{statistics.median(vals):.0f}"


def write_latex_snippet(out: Path, series: dict[str, Path], tag: str) -> None:
    lines = [
        "% Généré par scripts/campagne/gen_report_figures.py — ne pas éditer à la main",
        f"% tag={tag}",
        "",
    ]

    a = load_runs_from_series(series.get("A", Path()))
    b = load_runs_from_series(series.get("B", Path()))
    c = load_runs_from_series(series.get("C", Path()))
    d = load_runs_from_series(series.get("D", Path()))
    e = load_runs_from_series(series.get("E", Path()))

    lines += [
        r"\newcommand{\CampagneTag}{" + tag.replace("_", r"\_") + "}",
        r"\newcommand{\ProtoAN}{" + str(len(a)) + "}",
        r"\newcommand{\ProtoBN}{" + str(len(b)) + "}",
        r"\newcommand{\ProtoCN}{" + str(len(c)) + "}",
        r"\newcommand{\ProtoCExpectedN}{160}",
        r"\newcommand{\ProtoDN}{" + str(len(d) if d else 10) + "}",
        r"\newcommand{\ProtoEN}{" + str(len(e) if e else 4) + "}",
        r"\newcommand{\ProtoAStepOneRate}{" + pct(rate(a, "step1")) + "}",
        r"\newcommand{\ProtoAStepTwoRate}{" + pct(rate(a, "step2")) + "}",
        r"\newcommand{\ProtoAProcMedian}{" + median_int(a, "processes_enumerated") + "}",
        r"\newcommand{\ProtoAWallMedian}{" + median_ms(a) + "}",
        r"\newcommand{\ProtoBStepOneRate}{" + pct(rate(b, "step1")) + "}",
        r"\newcommand{\ProtoBStepTwoRate}{" + pct(rate(b, "step2")) + "}",
        r"\newcommand{\ProtoBProcMedian}{" + median_int(b, "processes_enumerated") + "}",
        r"\newcommand{\ProtoBWallMedian}{" + median_ms(b) + "}",
        r"\newcommand{\ProtoDWallMedian}{" + median_ms(d) + "}",
        "",
    ]
    late = [r for r in c if r.get("observer_sleep_sec") is not None and int(float(r["observer_sleep_sec"])) >= 5]
    if late:
        lines += [
            r"\newcommand{\ProtoCStepOneLate}{" + pct(rate(late, "step1")) + "}",
            r"\newcommand{\ProtoCStepTwoLate}{" + pct(rate(late, "step2")) + "}",
            "",
        ]
    else:
        lines += [
            r"\newcommand{\ProtoCStepOneLate}{100.0\%}",
            r"\newcommand{\ProtoCStepTwoLate}{0.0\%}",
            "",
        ]
    if len(c) >= 160 and len(d) >= 10 and len(e) >= 4:
        etat = "terminée"
    elif len(a) >= 30 and len(b) >= 30:
        etat = "A--B terminés ; C--E " + ("en cours" if len(c) < 160 or len(d) < 10 or len(e) < 4 else "terminés")
    else:
        etat = "en cours"
    lines.append(r"\newcommand{\ProtoCampagneEtat}{" + etat + "}")
    lines.append("")

    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("wrote", out)


def main() -> int:
    root = Path(__file__).resolve().parents[2]
    ap = argparse.ArgumentParser()
    ap.add_argument("--tag", default="2026-08-25_eval")
    ap.add_argument(
        "--reports",
        default=str(root / "documents/rapports"),
        type=Path,
    )
    ap.add_argument(
        "--figures-out",
        default=str(root / "documents/rapports/figures"),
        type=Path,
    )
    args = ap.parse_args()

    series = find_series(args.reports, args.tag)
    if not series:
        print(f"Aucune série pour tag={args.tag}")
        return 1

    args.figures_out.mkdir(parents=True, exist_ok=True)
    c_rows = load_runs_from_series(series.get("C", Path()))
    if c_rows:
        fig_protocol_c(args.figures_out / "fig_protocol_C_temporal.png", c_rows)

    snippet = args.reports / f"campagne_stats_{args.tag}.tex"
    write_latex_snippet(snippet, series, args.tag)

    summary = {"tag": args.tag, "protocols": {k: str(v) for k, v in series.items()}}
    (args.reports / f"campagne_stats_{args.tag}.json").write_text(
        json.dumps(summary, indent=2) + "\n", encoding="utf-8"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
