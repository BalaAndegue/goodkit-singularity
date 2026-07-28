# DummyFS : dummy fuse filesystem

Fuse file system to emulate a custom-sized file named “virtualfile” filled with
null bytes. A read operation will always return null bytes, and a write
operation will always succeed but do nothing to the file's contents.

## Usage

```
dummyfs <size in bytes> <mounting point>
```

For example, to have the fake file "/mnt/virtualfile" of size 128GiB, just run:
```
dummyfs 137438953472 /mnt
```

## Build instruction

Make sure fuse development libraries are installed and just run `make`

If you have [nix](https://nixos.org/) installed, you can also run `nix-build` and the resulting binary will be in "./result/bin"
