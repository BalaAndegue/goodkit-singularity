#!/usr/bin/env bash
# Exécute une campagne Firecracker paramétrée (un run).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
# shellcheck source=lib/common.sh
source "$(dirname "$0")/lib/common.sh"

usage() {
  cat <<EOF
Usage: run_one.sh --out RUN_DIR [options]

Options:
  --out DIR              Répertoire de sortie (obligatoire)
  --profile P            singularity | control | load  (défaut: singularity)
  --sleep SEC            Délai observeur avant IOCTL (défaut: 4)
  --target-mem MIB       RAM cible (défaut: 1024)
  --observer-mem MIB     RAM observeur (défaut: 2048)
  --vcpu N               vCPU (défaut: 1)
  --timeout SEC          Timeout Firecracker (défaut: 70 + 15×sleep, min 100)
  --template FILE        cfg YAML de base
  --run-id ID            Identifiant libre (protocole, répétition, …)
  --label TEXT           Étiquette humaine
EOF
}

OUT=""
RUN_ID=""
LABEL=""
TEMPLATE=""
TIMEOUT_EXPLICIT=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --out) OUT="$2"; shift 2 ;;
    --profile) CAMPAIGN_PROFILE="$2"; shift 2 ;;
    --sleep) OBSERVER_SLEEP="$2"; shift 2 ;;
    --target-mem) TARGET_MEM_MIB="$2"; shift 2 ;;
    --observer-mem) OBSERVER_MEM_MIB="$2"; shift 2 ;;
    --vcpu) VCPU_COUNT="$2"; shift 2 ;;
    --timeout) TIMEOUT_SEC="$2"; TIMEOUT_EXPLICIT=1; shift 2 ;;
    --template) TEMPLATE="$2"; shift 2 ;;
    --run-id) RUN_ID="$2"; shift 2 ;;
    --label) LABEL="$2"; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) die "Option inconnue: $1" ;;
  esac
done

[[ -n "$OUT" ]] || { usage; exit 1; }

if [[ "$TIMEOUT_EXPLICIT" -eq 0 ]]; then
  TIMEOUT_SEC="$(compute_timeout_sec "$OBSERVER_SLEEP")"
fi

require_prereqs
mkdir -p "$OUT"

CFG="$OUT/cfg.run.yml"
export CAMPAIGN_PROFILE OBSERVER_SLEEP TARGET_MEM_MIB OBSERVER_MEM_MIB VCPU_COUNT
if [[ -n "$TEMPLATE" ]]; then export TEMPLATE; fi
"$ROOT/scripts/campagne/lib/gen_config.sh" "$CFG"

SOCK="$OUT/firecracker.socket"
rm -f "$SOCK" "$ROOT/firecracker-main/Observer_n°0"
: > "$OUT/firecracker.log"

cd "$ROOT/firecracker-main"
WALL_START=$(date +%s%3N)
set +e
timeout --foreground --signal=TERM --kill-after=20s "$TIMEOUT_SEC" \
  stdbuf -oL -eL \
  "$FIRECRACKER_BIN" \
    --api-sock "$SOCK" \
    --no-seccomp \
    --level Info \
    --log-path "$OUT/firecracker.log" \
    --config-file "$CFG" \
  < /dev/null \
  > "$OUT/console_target.out" 2>&1
FC_RC=$?
set -e
WALL_END=$(date +%s%3N)
echo $((WALL_END - WALL_START)) > "$OUT/wall_time_ms.txt"

[[ -f Observer_n°0 ]] && cp -f Observer_n°0 "$OUT/observer_console.txt"

PARSE_EXTRA=()
[[ -n "$RUN_ID" ]] && PARSE_EXTRA+=("run_id=$RUN_ID")
[[ -n "$LABEL" ]] && PARSE_EXTRA+=("label=$LABEL")
PARSE_EXTRA+=("exit_code=$FC_RC")
PARSE_EXTRA+=("campaign_profile=$CAMPAIGN_PROFILE")
PARSE_EXTRA+=("observer_sleep=$OBSERVER_SLEEP")
PARSE_EXTRA+=("target_mem_mib=$TARGET_MEM_MIB")
PARSE_EXTRA+=("observer_mem_mib=$OBSERVER_MEM_MIB")
PARSE_EXTRA+=("vcpu_count=$VCPU_COUNT")

"$ROOT/scripts/campagne/lib/parse_run.sh" "$OUT" "${PARSE_EXTRA[@]}"

echo "Run terminé (rc=$FC_RC) → $OUT"
grep -E 'step1|step2|alive|marker_pid' "$OUT/run_meta.json" || true

exit 0
