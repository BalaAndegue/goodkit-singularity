FROM alpine:3.22.1@sha256:4bcff63911fcb4448bd4fdacec207030997caf25e9bea4045fa6c8c44de311d1

RUN apk add bash dtach iproute2 util-linux coreutils tmux strace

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

# change terminal size with passed arguments
#stty rows $1 cols $2

export TERM=xterm

#  # Use the same env from the postgres docker image
#  # See `docker inspect postgres:alpine`
#  export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
#  export GOSU_VERSION=1.19
#  export LANG=en_US.utf8
#  export PG_MAJOR=18
#  export PG_VERSION=18.0
#  export PG_SHA256=0d5b903b1e5fe361bca7aa9507519933773eb34266b1357c4e7780fdee6d6078
#  export DOCKER_PG_LLVM_DEPS=llvm19-dev \t\tclang19
#  export PGDATA=/var/lib/postgresql/18/docker
#  
#  # Add env variable for setting password for postgres (mandatory)
#  export POSTGRES_PASSWORD=password
#  
#  # In the original docker image, there is a default volume
#  mount -t tmpfs tmpfs /var/lib/postgresql
#  
#  # Launch docker image entrypoint
#  docker-entrypoint.sh postgres &
	echo "$@"  et $1
	bash
EOF

RUN chmod a+x /init.sh
