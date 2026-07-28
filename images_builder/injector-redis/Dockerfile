FROM redis:alpine3.22

RUN apk add bash dtach  coreutils

COPY <<EOF /init.sh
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

/usr/local/bin/redis-server&
#need better solution
sleep 4
/usr/local/bin/redis-benchmark
bash

EOF

RUN chmod a+x /init.sh