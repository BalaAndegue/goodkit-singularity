{
  description = "Makefile alternative for nix";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
  let
    system = "x86_64-linux";
    pkgs = import nixpkgs { inherit system; };

    ioctl_injector = pkgs.callPackage ioctl_injector/default.nix { };

    firecracker = pkgs.callPackage ./firecracker-main/package.nix { };
    linux = pkgs.callPackage ./linux-6.18/default.nix { };

    buildRootfs = pkgs.callPackage ./images_builder/builder.nix {
      inherit ioctl_injector;
    };
  in {
    packages.${system} = {
      inherit ioctl_injector firecracker linux;
      build-rootfs = buildRootfs;
      
      all = pkgs.symlinkJoin {
        name  = "all-artifacts";
        paths = [ buildRootfs firecracker linux ];
      };
      
      default = self.packages.${system}.all;
    };

    #apps //lunch firecracker

    #devShells
  };
}

