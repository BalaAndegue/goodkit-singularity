{ pkgs ? import <nixpkgs> {} }:

pkgs.stdenv.mkDerivation {
  pname = "app";
  version = "1.0";

  makeFlags = [
    "CC=${pkgs.stdenv.cc.targetPrefix}cc"
    "LDFLAGS+=-static"
  ];

  src = ./.;

  buildInputs = [ pkgs.glibc.static ];

  installPhase = ''
    install -m755 bin/app $out
  '';
}
