#!/usr/bin/env bash
# set -x
# set -v

# https://github.com/firecracker-microvm/firecracker/blob/main/docs/getting-started.md
#

set -eux

echo --- SETUP INTERFACE ---
TAP_DEV="tap-vm"
TAP_IP="10.0.0.1"
MASK_SHORT="/24"
INTERFACE="enp103s0f1"

# Setup network interface
sudo ip link del "$TAP_DEV" 2> /dev/null || true
sudo ip tuntap add dev "$TAP_DEV" mode tap
sudo ip addr add "${TAP_IP}${MASK_SHORT}" dev "$TAP_DEV"
sudo ip link set dev "$TAP_DEV" up

# Enable ip forwarding
sudo sh -c "echo 1 > /proc/sys/net/ipv4/ip_forward"

# Set up microVM internet access
sudo iptables -t nat -D POSTROUTING -o $INTERFACE -j MASQUERADE || true
sudo iptables -D FORWARD -m conntrack --ctstate RELATED,ESTABLISHED -j ACCEPT \
	    || true
sudo iptables -D FORWARD -i $TAP_DEV -o $INTERFACE -j ACCEPT || true
sudo iptables -t nat -A POSTROUTING -o $INTERFACE -j MASQUERADE
sudo iptables -I FORWARD 1 -m conntrack --ctstate RELATED,ESTABLISHED -j ACCEPT
sudo iptables -I FORWARD 1 -i $TAP_DEV -o $INTERFACE -j ACCEPT


exit

mkdir -p old
mv results old/$(date +"%y-%m-%d_%H:%M.%S")
mkdir -p results/raw
mkdir results/perturbation

echo --- BENCH perturbation ----

#command lunch observer:
cd firecracker-main
target/release/firecracker --no-api --config-file ../cfg.yml --no-seccomp &
echo firecracker lunched
cd ../results/perturbation
#get result 
echo waiting result:
nc -l 1234|tar -x

pkill firecracker
exit

echo --- BENCH latency ----
NR=1
CASES=(
  USE_CASE_AFINFO
  USE_CASE_KEYLOGGER_CHECK
  USE_CASE_NETFILTER_FUNC_CHECK
  USE_CASE_CREDENTIAL_LIST
  USE_CASE_VM_AREA_CHECK
  USE_CASE_ROOTKIT_MODULES
  USE_CASE_TTY_CHECK
  USE_CASE_PROC_FILE_OPS
  USE_CASE_OPEN_FILE_LIST
  USE_CASE_PROCESS_LIST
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
        timeout --foreground 3 firecracker-main/target/release/firecracker  --no-api --no-seccomp --config-file /proc/self/fd/3 3<<<"$FILE" >results/raw/$CASE.std 2>&1
        cp Observer_n°0 results/raw/$CASE.observer
        grep -o '#USECASE:.*' Observer_n°0 >> results/$CASE
    done 
done
reset







# awk -F'[:,]' '
#   /^#USECASE:/ {
#     k = $2;                 # nom du use-case (entre ":" et ",")
#     v = $3 + 0;             # valeur numérique après la virgule
#     sum[k] += v;            # cumul
#     cnt[k]++;               # compteur
#   }
#   END {
#     for (k in sum)
#       printf "#USECASE:%s,%.0f\n", k, sum[k] / cnt[k];  # moyenne arrondie
#   }
# ' cat* | sort
