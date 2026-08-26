#!/usr/bin/env bash
# Point d'entrée — protocoles expérimentaux A–E
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SCRIPT_DIR="$(dirname "$0")"

usage() {
  cat <<EOF
Usage: run_protocol.sh {A|B|C|D|E|all} [options]

Protocoles (rapport GOODKIT / Singularity) :
  A   Contrôle négatif — Linux sans singularity.ko (N runs, défaut 30)
  B   Répétitions Singularity avant list_del (N runs, défaut 30)
  C   Balayage OBSERVER_SLEEP 1..8 s (REPS/defaut 20 par point)
  D   Performance — wall-clock hôte + timings invité (N=10)
  E   Robustesse — RAM, vCPU, charge CPU (matrice de configs)
  all Enchaîne A→E (long ; préférer QUICK=1 pour smoke test)

Variables d'environnement communes :
  QUICK=1          Réduit N/REPS pour test rapide
  TAG=2026-08-25   Suffixe du dossier de série
  OBSERVER_SLEEP=4  (A, B, D, E)
  N=30             (A, B, D)
  REPS=20          (C)

Prérequis :
  1. Reconstruire les rootfs après modification des init.sh :
     ./scripts/build_rootfs_nodocker.sh
  2. Firecracker compilé : firecracker-main/target/release/firecracker

Exemples :
  QUICK=1 ./scripts/campagne/run_protocol.sh B
  N=5 ./scripts/campagne/run_protocol.sh A
  REPS=3 SLEEP_MAX=6 ./scripts/campagne/run_protocol.sh C
EOF
}

[[ $# -ge 1 ]] || { usage; exit 1; }

PROTO="$1"
shift

run_proto() {
  local p="$1"
  case "$p" in
    A|a) bash "$SCRIPT_DIR/protocol_A_control_negatif.sh" "$@" ;;
    B|b) bash "$SCRIPT_DIR/protocol_B_repetitions.sh" "$@" ;;
    C|c) bash "$SCRIPT_DIR/protocol_C_balayage_temporel.sh" "$@" ;;
    D|d) bash "$SCRIPT_DIR/protocol_D_performance.sh" "$@" ;;
    E|e) bash "$SCRIPT_DIR/protocol_E_robustesse.sh" "$@" ;;
    *) echo "Protocole inconnu: $p" >&2; exit 1 ;;
  esac
}

case "$PROTO" in
  all|ALL)
    for p in A B C D E; do
      run_proto "$p" "$@"
    done
    ;;
  *)
    run_proto "$PROTO" "$@"
    ;;
esac
