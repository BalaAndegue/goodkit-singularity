#!/usr/bin/env bash

IOCTL=ioctl_injector
IOCTL_BIN=ioctl_injector/bin/app

FIRECRACKER=firecracker-main
FIRECRACKER_BIN=$FIRECRACKER/target/release/firecracker

nix-build $IOCTL -o $IOCTL_BIN
nix-build $FIRECRACKER -o $FIRECRACKER_BIN
make