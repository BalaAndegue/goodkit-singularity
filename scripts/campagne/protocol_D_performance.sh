#!/usr/bin/env bash
# Protocole D — Focus performance (latences hôte + marqueurs OBSERVER_TIMING)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=lib/common.sh
source "$(dirname "$0")/lib/common.sh"

N="${N:-10}"
QUICK="${QUICK:-0}"
if [[ "$QUICK" == "1" ]]; then N=2; fi

SERIES="$(series_out_dir D "${TAG:-}")"
mkdir -p "$SERIES"
write_series_manifest "$SERIES" D \
  "N=$N" "profile=singularity" "observer_sleep=${OBSERVER_SLEEP:-4}"

campaign_banner "D — performance (wall-clock + timings invité)"
echo "Série: $SERIES ($N runs)"
require_prereqs

for i in $(seq 1 "$N"); do
  echo "--- Run $i/$N ---"
  RUN_DIR="$(run_out_dir "$SERIES" "$i")"
  mkdir -p "$RUN_DIR"
  /usr/bin/time -f 'TIME_HOST elapsed_sec=%e user_sec=%U sys_sec=%S max_rss_kb=%M' \
    -o "$RUN_DIR/time_host.txt" \
    "$ROOT/scripts/campagne/run_one.sh" \
      --out "$RUN_DIR" \
      --profile singularity \
      --sleep "${OBSERVER_SLEEP:-4}" \
      --run-id "$i" \
      --label "D_performance"
done

"$ROOT/scripts/campagne/aggregate_results.py" "$SERIES" --protocol D
echo "Protocole D terminé → $SERIES"
