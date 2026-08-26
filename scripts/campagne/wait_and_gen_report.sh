#!/usr/bin/env bash
# Attend la fin des campagnes A–E puis régénère campagne_stats_*.tex et figures.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TAG="${TAG:-2026-08-25_eval}"
LOG="$ROOT/documents/rapports/campagne_protocol_all_${TAG}.log"

echo "Attente fin campagnes (log: $LOG)..."
while [[ ! -f "$LOG" ]] || ! grep -q "Protocole E terminé" "$LOG"; do
  sleep 120
  if [[ -f "$LOG" ]]; then
    tail -1 "$LOG" | sed 's/^/  … /'
  fi
done

echo "Campagnes terminées — génération figures / stats LaTeX"
python3 "$ROOT/scripts/campagne/gen_report_figures.py" --tag "$TAG"
echo "OK → documents/rapports/campagne_stats_${TAG}.tex"
echo "Recompilation PDF..."
cd "$ROOT"
pdflatex -interaction=nonstopmode rapport_singularity.tex >/dev/null
pdflatex -interaction=nonstopmode rapport_singularity.tex >/dev/null
echo "PDF → $ROOT/rapport_singularity.pdf"
