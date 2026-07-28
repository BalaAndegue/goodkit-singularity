{
  pkgs ? import <nixpkgs> { },
}:
pkgs.mkShell {
  # nix-shell -p ocaml dune_3 ocamlPackages.{ocaml-lsp,ocamlformat,posix-time2,core,core_unix,findlib,ppxlib,ppx_deriving}
  packages =
    (with pkgs; [
      ocaml
      dune_3
    ])
    ++ (with pkgs.ocamlPackages; [
      ocaml-lsp
      ocamlformat
      posix-time2
      core
      core_unix
      findlib
      ppxlib
      ppx_deriving
      utop
    ]);
}
