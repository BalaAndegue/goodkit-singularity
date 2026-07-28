FROM alpine:3.22.1

RUN apk add bash dtach iproute2 util-linux coreutils tmux

COPY app /app
COPY init.sh /init.sh

RUN chmod a+x /init.sh
