# pour build le kernel, juste faire
# `make olddefconfig && make -j $(nproc) vmlinux`
with import <nixpkgs> {};
{
     testEnv = stdenv.mkDerivation {
       name = "libgoodkit-run-scripts-env";
       buildInputs = [
           gcc
	   gnumake
	   squashfsTools
	   e2fsprogs
       ];
     };
}
