#!/usr/bin/env bash
# Protocole B — Répétitions Singularity (avant list_del, sleep=4)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=lib/common.sh
source "$(dirname "$0")/lib/common.sh"

N="${N:-30}"
QUICK="${QUICK:-0}"
if [[ "$QUICK" == "1" ]]; then N=2; fi

SERIES="$(series_out_dir B "${TAG:-}")"
mkdir -p "$SERIES"
write_series_manifest "$SERIES" B \
  "N=$N" "profile=singularity" "observer_sleep=${OBSERVER_SLEEP:-4}"

campaign_banner "B — répétitions Singularity (référence)"
echo "Série: $SERIES ($N runs)"
require_prereqs

for i in $(seq 1 "$N"); do
  echo "--- Run $i/$N ---"
  "$ROOT/scripts/campagne/run_one.sh" \
    --out "$(run_out_dir "$SERIES" "$i")" \
    --profile singularity \
    --sleep "${OBSERVER_SLEEP:-4}" \
    --run-id "$i" \
    --label "B_singularity_reference"
done

"$ROOT/scripts/campagne/aggregate_results.py" "$SERIES" --protocol B
echo "Protocole B terminé → $SERIES"
