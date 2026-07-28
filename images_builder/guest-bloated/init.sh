#!/bin/sh

# Because we don't start a true init system, mount all missing things
mount -t tmpfs none /tmp
mkdir -p /tmp/pts
mount -t devpts devpts /tmp/pts
mkdir -p /dev/pts
mount -t devpts devpts /dev/pts
mount -t proc proc /proc
mkdir -p /dev/shm
mount -t tmpfs tmpfs /dev/shm
ln -sf /proc/self/fd /dev/fd

mount -t sysfs sysfs /sys
mount -t debugfs /sys/kernel/debug

ip link set dev lo up

export TERM=xterm

# Charge les rootkits présents dans l'image (Makefile RK)
for ko in /adore-ng.ko /diamorphine.ko /spy.ko /sutekh.ko /cred-load.ko /singularity.ko; do
	if [ -f "$ko" ]; then
		echo "insmod $ko"
		insmod "$ko" || echo "failed: $ko"
	fi
done

bash
