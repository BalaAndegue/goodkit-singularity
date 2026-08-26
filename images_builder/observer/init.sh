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

ip link set dev lo up

export TERM=xterm

OBSERVER_SLEEP=4
for _arg in "$@"; do
	case "$_arg" in
	OBSERVER_SLEEP=*) OBSERVER_SLEEP="${_arg#OBSERVER_SLEEP=}" ;;
	esac
done
# Valeur aussi passable via cmdline kernel (boot_args)
for _arg in $(cat /proc/cmdline); do
	case "$_arg" in
	OBSERVER_SLEEP=*) OBSERVER_SLEEP="${_arg#OBSERVER_SLEEP=}" ;;
	esac
done

APP_ARGS=""
for _arg in "$@"; do
	case "$_arg" in
	OBSERVER_SLEEP=*) ;;
	*) APP_ARGS="$APP_ARGS $_arg" ;;
	esac
done

echo "Lunch usecase:$APP_ARGS"
echo "OBSERVER_SLEEP=$OBSERVER_SLEEP"
echo "OBSERVER_TIMING sleep_start=$(date +%s.%N)"
sleep "$OBSERVER_SLEEP"
echo "OBSERVER_TIMING sleep_end=$(date +%s.%N)"
echo "OBSERVER_TIMING app_start=$(date +%s.%N)"
/app $APP_ARGS
echo "OBSERVER_TIMING app_end=$(date +%s.%N)"
