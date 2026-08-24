#!/usr/bin/env bash
# Campagne dynamique Singularity sous Firecracker (Membrane / API path).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$ROOT/documents/rapports/campagne_$(date +%Y-%m-%d)_singularity}"
mkdir -p "$OUT"
SOCK="$OUT/firecracker.socket"
rm -f "$SOCK" "$ROOT/firecracker-main/Observer_n°0"
: > "$OUT/firecracker.log"

cd "$ROOT/firecracker-main"
timeout --foreground --signal=TERM --kill-after=20s "${TIMEOUT:-90}" \
  stdbuf -oL -eL \
  ./target/release/firecracker \
    --api-sock "$SOCK" \
    --no-seccomp \
    --level Info \
    --log-path "$OUT/firecracker.log" \
    --config-file "${CONFIG_FILE:-../cfg_singularity.yml}" \
  < /dev/null \
  > "$OUT/console_target.out" 2>&1 || true

[[ -f Observer_n°0 ]] && cp -f Observer_n°0 "$OUT/observer_console.txt"
echo "Artefacts dans $OUT"
ls -la "$OUT"
echo "---- guest (insmod / panic) ----"
grep -E 'insmod|guest ready|singularity|usercopy|panic|Modules linked' "$OUT/console_target.out" || true
echo "---- observer (use case) ----"
grep -E 'Lunch|Singularity|STEP1|STEP2|HIDDEN_MARKER|DETECTED module|cross-view' "$OUT/observer_console.txt" 2>/dev/null || true
