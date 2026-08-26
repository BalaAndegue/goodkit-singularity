#!/usr/bin/env python3
"""Agrège run_meta.json d'une série de campagne en CSV + résumé Markdown."""
from __future__ import annotations

import argparse
import csv
import json
import statistics
import sys
from pathlib import Path


FIELDS = [
    "run_id",
    "label",
    "campaign_profile",
    "observer_sleep_sec",
    "target_mem_mib",
    "observer_mem_mib",
    "vcpu_count",
    "alive",
    "guest_ready",
    "step1",
    "step2",
    "step2_module_detected",
    "marker_pid",
    "marker_proc_hidden",
    "processes_enumerated",
    "wall_time_ms",
    "target_bytes",
    "observer_bytes",
    "exit_code",
]


def load_runs(series_dir: Path) -> list[dict]:
    runs = []
    for meta_path in sorted(series_dir.glob("run_*/run_meta.json")):
        data = json.loads(meta_path.read_text())
        runs.append(data)
    return runs


def rate(values: list[bool]) -> float | None:
    if not values:
        return None
    return sum(1 for v in values if v) / len(values)


def summarize_protocol(protocol: str, runs: list[dict]) -> str:
    lines = [f"# Synthèse protocole {protocol}", "", f"Runs analysés : {len(runs)}", ""]
    if not runs:
        lines.append("_Aucun run._")
        return "\n".join(lines) + "\n"

    s1 = rate([r.get("step1") for r in runs])
    s2 = rate([r.get("step2") for r in runs])
    alive = rate([r.get("alive") for r in runs])

    lines += [
        "| Métrique | Valeur |",
        "|---|---|",
        f"| Runs vivants (`guest ready`, >500 o) | {alive:.1%} |" if alive is not None else "| Runs vivants | n/a |",
        f"| STEP1 (anomalie cross-view) | {s1:.1%} |" if s1 is not None else "| STEP1 | n/a |",
        f"| STEP2 (corrélation module) | {s2:.1%} |" if s2 is not None else "| STEP2 | n/a |",
        "",
    ]

    if protocol.upper() == "C":
        by_sleep: dict[int, list[dict]] = {}
        for r in runs:
            s = r.get("observer_sleep_sec")
            if s is not None:
                by_sleep.setdefault(int(s), []).append(r)
        if by_sleep:
            lines += ["## Par délai d'observation (s)", "", "| sleep (s) | n | P(STEP1) | P(STEP2) |", "|---:|---:|---:|---:|"]
            for s in sorted(by_sleep):
                grp = by_sleep[s]
                lines.append(
                    f"| {s} | {len(grp)} | {rate([x.get('step1') for x in grp]):.1%} | {rate([x.get('step2') for x in grp]):.1%} |"
                )
            lines.append("")

    walls = [r["wall_time_ms"] for r in runs if r.get("wall_time_ms") is not None]
    if walls:
        lines += [
            "## Latence hôte (wall_time_ms)",
            "",
            f"- médiane : {statistics.median(walls):.0f} ms",
            f"- min / max : {min(walls)} / {max(walls)} ms",
            "",
        ]

    procs = [r["processes_enumerated"] for r in runs if r.get("processes_enumerated") is not None]
    if procs:
        lines += [
            "## Processus énumérés (VMI)",
            "",
            f"- médiane : {statistics.median(procs):.0f}",
            "",
        ]

    return "\n".join(lines) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description="Agrège une série de campagnes")
    ap.add_argument("series_dir", type=Path)
    ap.add_argument("--protocol", default="?", help="A|B|C|D|E")
    args = ap.parse_args()

    series_dir = args.series_dir.resolve()
    if not series_dir.is_dir():
        print(f"Dossier absent: {series_dir}", file=sys.stderr)
        return 1

    runs = load_runs(series_dir)
    csv_path = series_dir / "results.csv"
    md_path = series_dir / "summary.md"

    with csv_path.open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=FIELDS, extrasaction="ignore")
        w.writeheader()
        for r in runs:
            row = {k: r.get(k) for k in FIELDS}
            w.writerow(row)

    md_path.write_text(summarize_protocol(args.protocol, runs), encoding="utf-8")
    print(f"CSV  → {csv_path} ({len(runs)} runs)")
    print(f"Résumé → {md_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
