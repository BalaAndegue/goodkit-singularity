{ stdenv, gnumake, pkg-config, fuse }:

stdenv.mkDerivation rec {
  name = "dummyfs-${version}";
  version = "1.0";

  src = ./.;

  nativeBuildInputs = [
    pkg-config
    gnumake
  ];

  buildInputs = [
    fuse
  ];

  installPhase = ''
    make install PREFIX=$out
  '';
}
