# Ransomware replicator and detector

This folder contains an [OCaml dune](https://github.com/ocaml/dune) project to build program used to replicate ransomware IOs from the [RanSAP](https://github.com/manabu-hirano/RanSAP) dataset or detect if a ransomware is running in the Target VM by looking at virtio layer.

## Usage

This project provide the following binaries:

- `trace_analysis.exe` : Analyze IO traces from RanSAP dataset, calculate block statistics on each 10s frame and export them to ".csv" to train a new model (see `../model_training/`)
- `trace_detector.exe` : Analyze IO traces from RanSAP dataset and print the answer of the detector model. It is used to validate if the model works
- `trace_replay.exe` : Replay IO traces from RanSAP dataset to an external disk (!! The disk will be overwritten !!). It is used to simulate the execution of a ransomware in the Target VM (if you don't have enough space on your disk to give to the VM, you can use `../dummyFS/` to emulate one)
- `goodkit_detector.exe` : Analyze virtio requests saved by the goodkit hypervisor and detect if a ransomware is running on the Target VM from the Observer VM (the "observer_transporter" driver must be built in the Observer VM kernel and the correct `ioctl` must be available)

> **_NOTE:_** Run binaries without arguments to see help

> **_NOTE:_** Use the environment variable `export VERBOSE=1` to print more information in the console when running programs

## Build instructions

(section will be updated in the future)

TODO: give commands to build in a chroot matching the ubuntu userspace version in the VMs (otherwise you will have linking issues)

1. [Install OCaml "opam" package manager](https://ocaml.org/install#linux_mac_bsd)
2. Install project dependencies: `opam install --deps-only .`
3. Build project with dune: `dune build`
4. Run binaries: `_build/default/bin/<binary_name>.exe`

> **_NOTE:_** To use in a VM, copy the entire `_build` folder into the VM rootfs

## Project software architecture

TODO: make clean diagrams with content similar to "./architecture_draft.webp"

The main modules of the project are "./lib/replay_disk" and "./lib/analyze_disk".
They provide respectively the skeletons for a process that replicate disk IOs and a Ransomware detector.

### Replay_disk : Replicate disk IOs

This module takes a source/sequence of disk IOs in input and one or more output functions to build a process that replicate IOs:

- A source can be the module "./lib/ransap" to replicate traces from RanSAP dataset.
- An output function, called a "replay" can be either a "print to stdout" function or the module "./lib/disk_rw" to redo read/write from/to an actual disk (The data on the disk will be overwritten in this case)

### Analyze_disk : Analyze disk IOs and detect ransomwares

This module takes a source/sequence of disk IOs in input, zero on one classifier function that detect ransomware based on 10s timeframe statistics and one or more output functions to print frame statistics and if its detected as BENIGN/RANSOMWARE:

- A source can be the module "./lib/ransap" to read traces from RanSAP dataset.
- A classifier is the module "./lib/classifier" that implements a simple classifier following "../model_training"
- A timeframe statistics output function can be either a "print_to_stdout" function or the module "./lib/mycsv" to export data to a CSV used by "../model_training" to train a new model
- A timeframe "detected class" output function is usually a function that print "BENIGN" in green or "VIRUS" in red if the timeframe looks suspicious
