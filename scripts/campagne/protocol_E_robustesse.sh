#!/usr/bin/env bash
# Protocole E — Robustesse (RAM, vCPU, charge CPU)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=lib/common.sh
source "$(dirname "$0")/lib/common.sh"

QUICK="${QUICK:-0}"

# Matrice : nom target_mem observer_mem vcpu profile template
MATRIX=(
  "ref 1024 2048 1 singularity cfg_singularity.yml"
  "lowmem 512 768 1 singularity cfg_singularity_lowmem.yml"
  "vcpu2 1024 2048 2 singularity cfg_singularity.yml"
  "load 1024 2048 1 load cfg_singularity.yml"
)

if [[ "$QUICK" == "1" ]]; then
  MATRIX=(
    "ref 1024 2048 1 singularity cfg_singularity.yml"
    "lowmem 512 768 1 singularity cfg_singularity_lowmem.yml"
  )
fi

SERIES="$(series_out_dir E "${TAG:-}")"
mkdir -p "$SERIES"
write_series_manifest "$SERIES" E "matrix=${#MATRIX[@]} configs"

campaign_banner "E — robustesse (RAM / vCPU / charge)"
echo "Série: $SERIES"
require_prereqs

run_idx=0
for row in "${MATRIX[@]}"; do
  read -r name target_mem observer_mem vcpu profile template <<< "$row"
  run_idx=$((run_idx + 1))
  echo "--- Config $name (target=${target_mem}MiB observer=${observer_mem}MiB vcpu=$vcpu profile=$profile) ---"
  "$ROOT/scripts/campagne/run_one.sh" \
    --out "$(run_out_dir "$SERIES" "$run_idx")" \
    --profile "$profile" \
    --sleep "${OBSERVER_SLEEP:-4}" \
    --target-mem "$target_mem" \
    --observer-mem "$observer_mem" \
    --vcpu "$vcpu" \
    --template "$REPO_ROOT/$template" \
    --run-id "$run_idx" \
    --label "E_${name}"
done

"$ROOT/scripts/campagne/aggregate_results.py" "$SERIES" --protocol E
echo "Protocole E terminé → $SERIES"
