# mypython : a custom python executable with the most used libs preinstalled
{
  pkgs ? import <nixpkgs> { },
}:

let
  pythonpackage = pkgs.python3.withPackages (ps: with ps; [
    matplotlib
    pygobject3 # necessary for matplotlib wayland backend
    requests
    numpy
    scipy
    networkx
    pandas
    scikit-learn
  ]);
in
pkgs.mkShell {
  packages = [ pythonpackage pkgs.gobject-introspection pkgs.gtk4 pkgs.librsvg ];
}
