#!/usr/bin/env bash
# Bibliothèque partagée — campagnes protocole A–E
set -euo pipefail

CAMP_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO_ROOT="$(cd "$CAMP_ROOT/../.." && pwd)"
LIB_DIR="$CAMP_ROOT/lib"

# Défauts alignés sur cfg_singularity.yml (campagne de référence)
: "${TARGET_MEM_MIB:=1024}"
: "${OBSERVER_MEM_MIB:=2048}"
: "${VCPU_COUNT:=1}"
: "${OBSERVER_SLEEP:=4}"
: "${CAMPAIGN_PROFILE:=singularity}"
: "${TIMEOUT_SEC:=90}"
: "${FIRECRACKER_BIN:=$REPO_ROOT/firecracker-main/target/release/firecracker}"

die() { echo "ERROR: $*" >&2; exit 1; }

# Vérifie que init.sh embarqué dans une image ext4 contient les marqueurs attendus.
rootfs_init_has() {
  local rootfs="$1"
  local marker="$2"
  local tmp
  tmp="$(mktemp)"
  if ! debugfs -R "cat /init.sh" "$rootfs" > "$tmp" 2>/dev/null; then
    rm -f "$tmp"
    return 1
  fi
  grep -q "$marker" "$tmp"
  local rc=$?
  rm -f "$tmp"
  return $rc
}

require_prereqs() {
  [[ -x "$FIRECRACKER_BIN" ]] || die "Firecracker absent: $FIRECRACKER_BIN (cargo build --release dans firecracker-main/)"
  [[ -f "$REPO_ROOT/linux-6.18/vmlinux" ]] || die "vmlinux absent"
  [[ -f "$REPO_ROOT/images_builder/rootfs/guest-bloated.ext4" ]] || die "rootfs guest absent — ./scripts/build_rootfs_nodocker.sh"
  [[ -f "$REPO_ROOT/images_builder/rootfs/observer.ext4" ]] || die "rootfs observer absent — ./scripts/build_rootfs_nodocker.sh"

  command -v debugfs >/dev/null 2>&1 || die "debugfs absent (e2fsprogs) — requis pour valider les rootfs"

  rootfs_init_has "$REPO_ROOT/images_builder/rootfs/guest-bloated.ext4" "CAMPAIGN_PROFILE=" \
    || die "rootfs guest sans support CAMPAIGN_PROFILE — ./scripts/build_rootfs_nodocker.sh"
  rootfs_init_has "$REPO_ROOT/images_builder/rootfs/observer.ext4" "OBSERVER_SLEEP=" \
    || die "rootfs observeur sans support OBSERVER_SLEEP — ./scripts/build_rootfs_nodocker.sh"
}

# Timeout Firecracker : boot (~30 s) + OBSERVER_SLEEP + IOCTL + marge arrêt
compute_timeout_sec() {
  local sleep_sec="${1:-${OBSERVER_SLEEP:-4}}"
  local t=$((100 + sleep_sec * 15))
  [[ $t -lt 150 ]] && t=150
  echo "$t"
}

campaign_banner() {
  echo "============================================================"
  echo " Protocole $1 — $(date -Iseconds)"
  echo " Repo: $REPO_ROOT"
  echo "============================================================"
}

# Répertoire de sortie pour une série (A, B, C, …)
series_out_dir() {
  local protocol="$1"
  local tag="${2:-$(date +%Y-%m-%d_%H%M%S)}"
  echo "$REPO_ROOT/documents/rapports/campagne_protocol_${protocol}_${tag}"
}

# Répertoire d'un run individuel
run_out_dir() {
  local series_dir="$1"
  local run_id="$2"
  echo "${series_dir}/run_$(printf '%04d' "$run_id")"
}

write_series_manifest() {
  local series_dir="$1"
  local protocol="$2"
  shift 2
  python3 - "$series_dir/manifest.json" "$protocol" "$@" <<'PY'
import json, sys
from datetime import datetime
out, protocol = sys.argv[1], sys.argv[2]
params = {}
for arg in sys.argv[3:]:
    if "=" in arg:
        k, v = arg.split("=", 1)
        params[k] = v
doc = {
    "protocol": protocol,
    "created_at": datetime.now().isoformat(timespec="seconds"),
    "parameters": params,
}
open(out, "w").write(json.dumps(doc, indent=2, ensure_ascii=False) + "\n")
PY
}
