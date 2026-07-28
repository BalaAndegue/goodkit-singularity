set -eux
echo --- BENCH latency ----
NR=1
CASES=(
  USE_CASE_KEYLOGGER_CHECK
  USE_CASE_NETFILTER_FUNC_CHECK
  USE_CASE_CREDENTIAL_LIST
  USE_CASE_VM_AREA_CHECK
  USE_CASE_ROOTKIT_MODULES
  USE_CASE_TTY_CHECK
  USE_CASE_PROC_FILE_OPS
  USE_CASE_OPEN_FILE_LIST
  USE_CASE_PROCESS_LIST
  USE_CASE_MICROBENCH
  USE_CASE_ALLOC_PAGES
#   USE_CASE_ROOTKIT_RUNQUEUE
#   USE_CASE_LIVENESS_DETECTION
#   USE_CASE_RANSOMWARE_DETECTION
#   USE_CASE_PROCESS_LIST
#   USE_CASE_OPEN_FILE_LIST
)

for CASE in "${CASES[@]}"; do

    FILE=$(cat template.yml|sed s/USE_CASE/$CASE/g)

    for round in $(seq $NR); do
        echo RUN: $CASE-$round
        timeout --foreground 3 firecracker-main/target/release/firecracker  --no-api --no-seccomp --config-file /proc/self/fd/3 3<<<"$FILE" >latency/$CASE.std 2>&1
        cp Observer_n°0 latency/$CASE.observer
        grep -o '#USECASE:.*' Observer_n°0 >> latency/$CASE
    done 
done
reset
