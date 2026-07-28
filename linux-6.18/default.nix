{ pkgs ? import <nixpkgs> {} }:

let
  linux = pkgs.linuxPackages.kernel.configEnv;
in
pkgs.stdenv.mkDerivation {
  pname = "vmlinux";
  version = "local";
  src = ./.;

  # Hérite de l’environnement de build du kernel nixpkgs
  nativeBuildInputs = linux.nativeBuildInputs;

  postPatch = ''
    patchShebangs scripts
    patchShebangs tools
  '';
  buildPhase = ''
    #./scripts/diffconfig .config OK.config -m > patch.config
    cp fc_5.10.config .config
    #.config from firecracker-5.10 and is upgraded
    make olddefconfig 
    ./scripts/kconfig/merge_config.sh -m .config patch.config
    make olddefconfig 

    make -j$NIX_BUILD_CORES KCFLAGS="-Wno-missing-declarations -Wno-missing-prototypes -Wno-unused-variable -Wno-int-conversion -Wno-incompatible-pointer-types -Wno-return-type" vmlinux 
  '';

  installPhase = ''
    mkdir -p $out
    cp -v vmlinux $out/
  '';
}

