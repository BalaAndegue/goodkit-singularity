FROM alpine:3.22.1 as builder
RUN apk add --no-cache build-base
COPY forker.c .
RUN gcc -O3 -pthread forker.c -o forker

FROM alpine:3.22.1

RUN apk add bash dtach iproute2 util-linux coreutils tmux strace
COPY --from=builder forker forker
COPY init.sh /init.sh

RUN chmod a+x /init.sh

