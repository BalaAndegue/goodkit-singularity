{ pkgs
, ioctl_injector 
}:

pkgs.writeShellApplication {
  name = "build-rootfs";

  runtimeInputs = [
    pkgs.podman
    pkgs.libarchive
    pkgs.e2fsprogs
    pkgs.coreutils
  ];

  text = ''
    set -euo pipefail

    usage() {
      cat >&2 <<'EOF'
Usage:
  build-rootfs <name> [<name> ...]
EOF
    }

    if [ "$#" -lt 1 ]; then
      usage
      exit 2
    fi

    BUILDER_DIR=images_builder
    IMG_DIR=images_builder/rootfs
    mkdir -p "$IMG_DIR"

    tmp="$(mktemp -d)"
    trap 'rm -rf "$tmp"' EXIT

    # IMPORTANT: escape Bash interpolation in Nix strings
    IOCTL_BIN="${ioctl_injector}"

    build_one() {
      local name="$1"
      local src_dir="$BUILDER_DIR/$name"

      [ -d "$src_dir" ] || { echo "Missing dir: $src_dir" >&2; exit 1; }
      [ -f "$src_dir/Dockerfile" ] || { echo "Missing Dockerfile: $src_dir/Dockerfile" >&2; exit 1; }

      local size_blocks
      if [ "$name" = "phoronix" ]; then
        size_blocks=9024000
      else
        size_blocks=90240
      fi

      local ctx="$tmp/ctx-$name"
      mkdir -p "$ctx"
      cp -a "$src_dir/." "$ctx/"

      if [ "$name" = "observer" ]; then
        cp -f "$IOCTL_BIN" "$ctx/app"
        chmod +x "$ctx/app"
      fi

      echo "==> podman build: $name"
      podman build -t "$name" "$ctx" >/dev/null

      local cid
      cid="$(podman create "$name")"

      echo "==> podman export: $cid"
      podman export "$cid" -o "$tmp/$name.tar" >/dev/null
      podman rm -f "$cid" >/dev/null

      local rootdir="$tmp/root-$name"
      mkdir -p "$rootdir"

      echo "==> extract tar"
      bsdtar -xf "$tmp/$name.tar" -C "$rootdir" --numeric-owner --no-same-owner

      local out="$IMG_DIR/$name.ext4"
      echo "==> mkfs.ext4 -> $out"
      mkfs.ext4 -b 4096 -d "$rootdir" -F "$out" "$size_blocks" >/dev/null

      echo "OK: $out"
    }

    for n in "$@"; do
      build_one "$n"
    done
  '';
}

