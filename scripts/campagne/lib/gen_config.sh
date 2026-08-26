#!/usr/bin/env bash
# Génère un cfg Firecracker paramétré pour une campagne.
set -euo pipefail

usage() {
  cat <<'EOF'
Usage: gen_config.sh OUTPUT.yml
  Variables d'environnement :
    CAMPAIGN_PROFILE   singularity | control | load  (défaut: singularity)
    OBSERVER_SLEEP     secondes avant IOCTL (défaut: 4)
    TARGET_MEM_MIB     RAM cible (défaut: 1024)
    OBSERVER_MEM_MIB   RAM observeur (défaut: 2048)
    VCPU_COUNT         vCPU par microVM (défaut: 1)
    TEMPLATE           cfg de base (défaut: cfg_singularity.yml)
EOF
}

[[ $# -ge 1 ]] || { usage; exit 1; }

OUT="$1"
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"

: "${CAMPAIGN_PROFILE:=singularity}"
: "${OBSERVER_SLEEP:=4}"
: "${TARGET_MEM_MIB:=1024}"
: "${OBSERVER_MEM_MIB:=2048}"
: "${VCPU_COUNT:=1}"
: "${TEMPLATE:=$ROOT/cfg_singularity.yml}"

[[ -f "$TEMPLATE" ]] || { echo "Template absent: $TEMPLATE" >&2; exit 1; }

GUEST_BOOT="console=ttyS0 reboot=k panic=1 pci=off init=/init.sh CAMPAIGN_PROFILE=${CAMPAIGN_PROFILE}"
OBS_BOOT="console=ttyS0 reboot=k panic=1 pci=off init=/init.sh USE_CASE_ROOTKIT_SINGULARITY 0 1 OBSERVER_SLEEP=${OBSERVER_SLEEP}"

python3 - "$TEMPLATE" "$OUT" <<PY
import re, sys, pathlib
template, out = sys.argv[1], sys.argv[2]
text = pathlib.Path(template).read_text()

guest_boot = """${GUEST_BOOT}"""
obs_boot = """${OBS_BOOT}"""
target_mem = int("""${TARGET_MEM_MIB}""")
observer_mem = int("""${OBSERVER_MEM_MIB}""")
vcpu = int("""${VCPU_COUNT}""")

# boot_args cible (première occurrence boot-source du fichier, hors observers)
text = re.sub(
    r"(^boot-source:\n(?:  .+\n)*?  boot_args: ).+$",
    r"\g<1>" + guest_boot,
    text,
    count=1,
    flags=re.M,
)

# RAM cible
text = re.sub(
    r"(^machine-config:\n(?:  .+\n)*?  mem_size_mib: )\d+",
    r"\g<1>" + str(target_mem),
    text,
    count=1,
    flags=re.M,
)

# vCPU cible
text = re.sub(
    r"(^machine-config:\n(?:  .+\n)*?  vcpu_count: )\d+",
    r"\g<1>" + str(vcpu),
    text,
    count=1,
    flags=re.M,
)

# Observer boot_args
text = re.sub(
    r"(    boot-source:\n      kernel_image_path: .+\n      boot_args: ).+$",
    r"\g<1>" + obs_boot,
    text,
    count=1,
    flags=re.M,
)

# Observer RAM + vCPU (bloc observer_machine_cfg)
text = re.sub(
    r"(  observer_machine_cfg: &observer_machine_cfg\n    vcpu_count: )\d+",
    r"\g<1>" + str(vcpu),
    text,
    count=1,
)
text = re.sub(
    r"(  observer_machine_cfg: &observer_machine_cfg\n    vcpu_count: \d+\n    mem_size_mib: )\d+",
    r"\g<1>" + str(observer_mem),
    text,
    count=1,
)

pathlib.Path(out).write_text(text)
print(f"Config écrite: {out}")
print(f"  CAMPAIGN_PROFILE={guest_boot.split('CAMPAIGN_PROFILE=')[-1]}")
print(f"  OBSERVER_SLEEP={obs_boot.split('OBSERVER_SLEEP=')[-1]}")
print(f"  TARGET_MEM_MIB={target_mem} OBSERVER_MEM_MIB={observer_mem} VCPU={vcpu}")
PY
