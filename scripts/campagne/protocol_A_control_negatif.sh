#!/usr/bin/env bash
# Protocole A — Contrôle négatif (sans rootkit Singularity)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=lib/common.sh
source "$(dirname "$0")/lib/common.sh"

N="${N:-30}"
QUICK="${QUICK:-0}"
if [[ "$QUICK" == "1" ]]; then N=2; fi

SERIES="$(series_out_dir A "${TAG:-}")"
mkdir -p "$SERIES"
write_series_manifest "$SERIES" A \
  "N=$N" "profile=control" "observer_sleep=${OBSERVER_SLEEP:-4}"

campaign_banner "A — contrôle négatif (sans singularity.ko)"
echo "Série: $SERIES ($N runs)"
require_prereqs

for i in $(seq 1 "$N"); do
  echo "--- Run $i/$N ---"
  "$ROOT/scripts/campagne/run_one.sh" \
    --out "$(run_out_dir "$SERIES" "$i")" \
    --profile control \
    --sleep "${OBSERVER_SLEEP:-4}" \
    --run-id "$i" \
    --label "A_control_negatif"
done

"$ROOT/scripts/campagne/aggregate_results.py" "$SERIES" --protocol A
echo "Protocole A terminé → $SERIES"
