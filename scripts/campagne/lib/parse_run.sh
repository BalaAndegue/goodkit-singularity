#!/usr/bin/env bash
# Extrait les métriques d'un run et écrit run_meta.json
set -euo pipefail

usage() {
  echo "Usage: parse_run.sh RUN_DIR [extra_key=val ...]" >&2
  exit 1
}

[[ $# -ge 1 ]] || usage

RUN_DIR="$1"
shift

TARGET="$RUN_DIR/console_target.out"
OBSERVER="$RUN_DIR/observer_console.txt"
META="$RUN_DIR/run_meta.json"

python3 - "$RUN_DIR" "$TARGET" "$OBSERVER" "$META" "$@" <<'PY'
import json, re, sys, pathlib
from datetime import datetime

run_dir, target_p, observer_p, meta_p = sys.argv[1:5]
extras = {}
for arg in sys.argv[5:]:
    if "=" in arg:
        k, v = arg.split("=", 1)
        extras[k] = v

def read(p):
    path = pathlib.Path(p)
    return path.read_text(errors="replace") if path.is_file() else ""

target = read(target_p)
observer = read(observer_p)
combined = target + "\n" + observer

def yes_no(pattern, text, invert=False):
    m = re.search(pattern, text, re.I | re.M)
    if not m:
        return False
    if invert:
        return "no singularity" not in m.group(0).lower()
    return True

step1 = bool(re.search(r"HIDDEN_MARKER_FOUND|STEP1 kernel-state", observer))
step2_ok = bool(re.search(r"DETECTED module name=singularity", observer))
step2_attribution = bool(re.search(r"STEP2 attribution: module list walk names", observer))
step2_fail = bool(re.search(r"STEP2 attribution: no singularity", observer))

marker_pid = None
m = re.search(r"MARKER_PID=(\d+)", target)
if m:
    marker_pid = int(m.group(1))
m = re.search(r"HIDDEN_MARKER_FOUND pid=(\d+)", observer)
if m:
    marker_pid = int(m.group(1))

proc_hidden = "MARKER_PROC_AFTER=hidden" in target
guest_ready = "guest ready" in target
insmod_ok = bool(re.search(r"insmod /singularity\.ko", target)) and "failed" not in target.split("insmod /singularity.ko")[-1][:80]

total_proc = None
m = re.search(r"total target processes observed:\s*(\d+)", observer)
if m:
    total_proc = int(m.group(1))

profile = "singularity"
m = re.search(r"CAMPAIGN_PROFILE=(\w+)", target)
if m:
    profile = m.group(1)

observer_sleep = None
m = re.search(r"OBSERVER_SLEEP=(\d+)", observer)
if m:
    observer_sleep = int(m.group(1))

timings = {}
for line in observer.splitlines():
    if line.startswith("OBSERVER_TIMING "):
        kv = line.split(" ", 1)[1]
        if "=" in kv:
            k, v = kv.split("=", 1)
            timings[k] = v

for line in target.splitlines():
    if line.startswith("GUEST_TIMING "):
        kv = line.split(" ", 1)[1]
        if "=" in kv:
            k, v = kv.split("=", 1)
            timings["guest_" + k] = v

# Durée wall-clock hôte si présente
wall_ms = None
wall_file = pathlib.Path(run_dir) / "wall_time_ms.txt"
if wall_file.is_file():
    try:
        wall_ms = int(wall_file.read_text().strip())
    except ValueError:
        pass

alive = guest_ready and len(target) > 500

meta = {
    "run_dir": run_dir,
    "parsed_at": datetime.now().isoformat(timespec="seconds"),
    "alive": alive,
    "guest_ready": guest_ready,
    "target_bytes": len(target),
    "observer_bytes": len(observer),
    "campaign_profile": profile,
    "observer_sleep_sec": observer_sleep,
    "marker_pid": marker_pid,
    "marker_proc_hidden": proc_hidden,
    "insmod_singularity": insmod_ok,
    "step1": step1,
    "step2": step2_ok or step2_attribution,
    "step2_module_detected": step2_ok,
    "step2_failed_hide": step2_fail,
    "processes_enumerated": total_proc,
    "wall_time_ms": wall_ms,
    "timings": timings,
    **extras,
}

pathlib.Path(meta_p).write_text(json.dumps(meta, indent=2, ensure_ascii=False) + "\n")
print(json.dumps(meta, ensure_ascii=False))
PY
