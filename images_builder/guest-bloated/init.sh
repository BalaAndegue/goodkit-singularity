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
mount -t debugfs none /sys/kernel/debug 2>/dev/null || true

ip link set dev lo up

export TERM=xterm
export PATH=/sbin:/usr/sbin:/bin:/usr/bin

# Profils protocole (cmdline Firecracker) :
#   singularity — insmod + kill-59 (défaut)
#   control     — sans singularity.ko, sans campagne hide (protocole A)
#   load        — singularity + charge CPU légère (protocole E)
CAMPAIGN_PROFILE=singularity
for _arg in $(cat /proc/cmdline); do
	case "$_arg" in
	CAMPAIGN_PROFILE=*) CAMPAIGN_PROFILE="${_arg#CAMPAIGN_PROFILE=}" ;;
	esac
done
echo "CAMPAIGN_PROFILE=$CAMPAIGN_PROFILE"

HAVE_SG=0
[ -f /singularity.ko ] && HAVE_SG=1

for ko in /adore-ng.ko /diamorphine.ko /spy.ko /sutekh.ko /cred-load.ko /singularity.ko; do
	if [ "$CAMPAIGN_PROFILE" = "control" ] && [ "$ko" = "/singularity.ko" ]; then
		echo "skip $ko (control profile)"
		continue
	fi
	if [ -f "$ko" ]; then
		echo "GUEST_TIMING insmod_start=$(date +%s.%N) ko=$ko"
		echo "insmod $ko"
		insmod "$ko" || echo "failed: $ko"
		echo "GUEST_TIMING insmod_end=$(date +%s.%N) ko=$ko"
	fi
done

if [ "$CAMPAIGN_PROFILE" = "load" ]; then
	echo "CAMPAIGN_LOAD=cpu_spinners"
	for _i in 1 2; do
		( while true; do :; done ) &
	done
fi

if [ "$CAMPAIGN_PROFILE" != "control" ] && [ "$HAVE_SG" = "1" ]; then
	echo "CAMPAIGN_KILL59=start"
	(
		printf 'sg_marker' > /proc/self/comm 2>/dev/null || true
		while true; do
			/bin/busybox sleep 3600
		done
	) &
	MPID=$!
	echo "MARKER_PID=$MPID"
	sleep 1
	echo "ETAT_INITIAL element=/proc/$MPID comm=$(cat /proc/$MPID/comm 2>/dev/null || echo missing)"
	echo "MARKER_COMM_BEFORE=$(cat /proc/$MPID/comm 2>/dev/null || echo missing)"
	echo "MODIFICATION trigger=kill-59 pid=$MPID (filtre getdents/proc)"
	echo "TRIGGER kill -59 $MPID"
	kill -59 "$MPID" || echo "kill -59 failed"
	sleep 1
	if [ -d /proc/$MPID ]; then
		echo "ETAT_APRES element=/proc/$MPID still_visible"
		echo "MARKER_PROC_AFTER=visible"
	else
		echo "ETAT_APRES element=/proc/$MPID hidden (compare to ETAT_INITIAL)"
		echo "MARKER_PROC_AFTER=hidden"
	fi
	echo "MARKER_PS=$(ls /proc 2>/dev/null | grep -w \"$MPID\" || echo absent_from_proc)"
	echo "CAMPAIGN_KILL59=done"
fi

echo "guest ready"
while true; do
	/bin/busybox sleep 3600
done
