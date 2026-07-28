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

# Even if we don't have internet, start the loopback interface
ip link set dev lo up

export TERM=xterm

echo Lunch usecase: $@
# Guest : insmod + marker + 2x sleep 1 + kill (~3s). Observer boot ~2s.
sleep 4
/app $@
