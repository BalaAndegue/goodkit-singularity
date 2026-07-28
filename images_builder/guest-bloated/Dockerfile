FROM alpine:3.22.1

RUN apk add bash dtach iproute2 util-linux coreutils tmux strace

COPY init.sh /init.sh
COPY *.ko /

RUN chmod a+x /init.sh
