#!/bin/bash
set -euo pipefail

cd /mnt/vmi/vmobserver
/mnt/vmi/vmobserver/firecracker-main/target/release/firecracker --no-api --config-file /mnt/vmi/vmobserver/cfg.yml --no-seccomp
