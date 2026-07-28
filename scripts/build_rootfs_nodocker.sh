#!/usr/bin/env bash
# Build guest-bloated.ext4 and observer.ext4 without Docker (Alpine minirootfs).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ALPINE_TGZ="${ALPINE_TGZ:-/tmp/alpine-minirootfs.tar.gz}"
OUT="$ROOT/images_builder/rootfs"
WORKDIR="${TMPDIR:-/tmp}/gk_rootfs_$$"

die() { echo "ERROR: $*" >&2; exit 1; }

[[ -f "$ALPINE_TGZ" ]] || die "missing $ALPINE_TGZ (download alpine minirootfs first)"
[[ -f "$ROOT/images_builder/observer/app" ]] || die "missing observer/app (cp ioctl_injector/bin/app)"
[[ -f "$ROOT/images_builder/guest-bloated/singularity.ko" ]] || die "missing singularity.ko"
[[ -f "$ROOT/images_builder/guest-bloated/init.sh" ]] || die "missing guest-bloated/init.sh"
[[ -f "$ROOT/images_builder/observer/init.sh" ]] || die "missing observer/init.sh"

mkdir -p "$OUT" "$WORKDIR"

build_one() {
  local name="$1"
  local srcdir="$2"
  local size_blocks="${3:-90240}"  # 4096-byte blocks => ~353 MiB
  local stage="$WORKDIR/$name"

  rm -rf "$stage"
  mkdir -p "$stage"
  tar -xzf "$ALPINE_TGZ" -C "$stage"

  # Minimal devices for early boot (Firecracker provides real ones via virtio)
  mkdir -p "$stage"/{proc,sys,dev,tmp,run,root}

  case "$name" in
    guest-bloated)
      # Keep guest alive without interactive bash (no TTY needed for campaign)
      sed 's/^bash$/echo "guest ready"; while true; do sleep 3600; done/' \
        "$srcdir/init.sh" > "$stage/init.sh"
      chmod a+x "$stage/init.sh"
      cp -f "$srcdir"/*.ko "$stage/" 2>/dev/null || true
      ;;
    observer)
      cp -f "$srcdir/init.sh" "$stage/init.sh"
      chmod a+x "$stage/init.sh"
      cp -f "$srcdir/app" "$stage/app"
      chmod a+x "$stage/app"
      ;;
    *)
      die "unknown image $name"
      ;;
  esac

  # Busybox ash is enough; ensure /bin/sh exists
  [[ -x "$stage/bin/sh" ]] || die "/bin/sh missing in alpine rootfs"

  local img="$OUT/${name}.ext4"
  rm -f "$img"
  # Create sparse file then format with contents
  truncate -s $((size_blocks * 4096)) "$img"
  mkfs.ext4 -b 4096 -d "$stage" -F "$img" >/dev/null
  echo "built $img ($(du -h "$img" | awk '{print $1}'))"
}

build_one guest-bloated "$ROOT/images_builder/guest-bloated" 90240
build_one observer "$ROOT/images_builder/observer" 90240

rm -rf "$WORKDIR"
echo "OK: images in $OUT"
ls -la "$OUT"/*.ext4
