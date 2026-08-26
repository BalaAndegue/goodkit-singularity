#!/usr/bin/env bash
# Protocole C — Balayage temporel OBSERVER_SLEEP ∈ {1..8}
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=lib/common.sh
source "$(dirname "$0")/lib/common.sh"

REPS="${REPS:-20}"
SLEEP_MIN="${SLEEP_MIN:-1}"
SLEEP_MAX="${SLEEP_MAX:-8}"
QUICK="${QUICK:-0}"
if [[ "$QUICK" == "1" ]]; then REPS=2; SLEEP_MAX=4; fi

SERIES="$(series_out_dir C "${TAG:-}")"
mkdir -p "$SERIES"
write_series_manifest "$SERIES" C \
  "reps=$REPS" "sleep_min=$SLEEP_MIN" "sleep_max=$SLEEP_MAX" "profile=singularity"

campaign_banner "C — balayage temporel"
echo "Série: $SERIES (sleep $SLEEP_MIN..$SLEEP_MAX × $REPS reps)"
require_prereqs

run_idx=0
for sleep_sec in $(seq "$SLEEP_MIN" "$SLEEP_MAX"); do
  for rep in $(seq 1 "$REPS"); do
    run_idx=$((run_idx + 1))
    echo "--- sleep=${sleep_sec}s rep=${rep}/${REPS} (run $run_idx) ---"
    "$ROOT/scripts/campagne/run_one.sh" \
      --out "$(run_out_dir "$SERIES" "$run_idx")" \
      --profile singularity \
      --sleep "$sleep_sec" \
      --run-id "$run_idx" \
      --label "C_sleep_${sleep_sec}_rep_${rep}"
  done
done

"$ROOT/scripts/campagne/aggregate_results.py" "$SERIES" --protocol C
echo "Protocole C terminé → $SERIES"
