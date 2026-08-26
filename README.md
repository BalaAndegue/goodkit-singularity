# goodkit-singularity

Intégration du rootkit LKM Singularity comme cas d'usage VMI dans GOODKIT (Firecracker / KVM).

| | |
|---|---|
| Laboratoire | BetaLab |
| Auteur | Bala Andegue |
| Encadrement académique | Pr. Alain Tchana |
| Encadrement laboratoire | Dr Bessala Bessala Parfait Célestin |
| Rapport | [rapport_singularity.pdf](rapport_singularity.pdf) |

**Sujets :** `vmi` · `kvm` · `firecracker` · `linux` · `lkm` · `rootkit` · `kernel` · `introspection` · `goodkit` · `singularity` · `ftrace` · `procfs` · `sysfs` · `forensics` · `virtualization` · `security` · `microvm`

L'observeur GOODKIT, colocalisé avec la cible dans le même processus Firecracker, compare l'état noyau (liste des `task_struct`) à la vue in-guest (`/proc`) après hide, puis parcourt la liste des modules pour nommer `singularity`.

```bash
# Campagne de référence (un run)
TIMEOUT=90 ./scripts/run_singularity_campaign.sh /tmp/campagne_live

# Évaluation étendue protocoles A–E (tag 2026-08-25_eval)
./scripts/campagne/run_protocol.sh all

# Figures et stats LaTeX depuis résultats agrégés
python3 scripts/campagne/gen_report_figures.py --tag 2026-08-25_eval
python3 scripts/figures_rapport.py --campagne /tmp/campagne_live
```

**Release courante :** [v1.1.0](https://github.com/BalaAndegue/goodkit-singularity/releases/tag/v1.1.0) — rapport mis à jour, campagnes A–E, figures d'architecture.

---

# GOODKIT presentation

Goodkit is the name of the framework that we are building. That framework is used in order to build observers as side VMs that colocates in the same VMM as the target it introspects.

## Folders structure

- **firecracker-main**: Modified Firecracker source code. Firecracker is a lightweight VMM (Virtual Machine Monitor) developed by AWS. This version has been modified to support observer VMs that can introspect a target VM's memory.

- **images_builder**: Contains Dockerfiles and scripts to build ext4 rootfs images for the guest and observer VMs. Each subfolder (guest, observer, etc.) contains a Dockerfile that defines the filesystem contents.

- **ioctl_injector**: A userspace application that runs inside the observer VM. It uses ioctl calls to communicate with the custom kernel module and perform memory introspection operations on the target VM.

- **usecase**: Contains the source code for various security use cases and detection modules. These are automatically integrated into the target VM during image building. Examples include:
  - Rootkit detection modules (diamorphine, adore-ng, sutekh, spy, cred-load, singularity)
  - Ransomware detection and replay tools
  - Each use case demonstrates a specific introspection capability

- **linux-6.18**: Modified Linux kernel source code containing the GoodKit kernel module.

## Nix Compilation

you just need a nix package manager installed on your machine (tester working on fedora)

just:  `nix build`, it will create a ./result file with firecracker and the vmlinux compiled
for generating the images: 
```bash
nix run .#build-rootfs -- observer guest
```
if you using nixos for dev you should nix-shell or allow direnv on firecracker or linux 

## Kernel setup

This project requires compiling a custom Linux kernel. The setup works on **Ubuntu/Debian** systems.

### Install required packages

Install the necessary packages for kernel compilation:

```bash
sudo apt-get update
sudo apt-get install -y build-essential libncurses-dev bison flex libssl-dev libelf-dev bc dwarves
```

For more details on kernel compilation prerequisites, see: https://phoenixnap.com/kb/build-linux-kernel

**Note:** If you are using a different distribution, please refer to your distribution's package manager to install equivalent packages. Do not follow the tutorial for .config setup as we provide a ready-to-use configuration file.

### Compile the kernel

The `.config` file is already provided in the `linux-6.18` folder, so you do not need to configure it manually. Simply navigate to the kernel folder and build:

```bash
cd linux-6.18
make -j$(nproc) vmlinux
```

This will produce the `vmlinux` kernel image that will be used by both the target and observer VMs. It is located at `linux-6.18/vmlinux`.

## Firecracker setup

Firecracker requires Rust and Docker to build.

### Install Rust

Follow the official Rust installation guide:

```bash
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh
source $HOME/.cargo/env
```

### Install Docker

Follow the official Docker installation guide for your distribution, or on Ubuntu/Debian.

For more details, refer to the official Docker documentation: https://docs.docker.com/engine/install/


### Compile Firecracker


To build Firecracker, run:

```bash
cd firecracker-main
cargo build --release
```

The binary will be located at `firecracker-main/target/release/firecracker`.

## System compilation

A Makefile in the `root folder` orchestrates the build of all components. Running `make` will build:

- Firecracker VMM
- The Linux kernel (vmlinux)
- The ioctl injector application
- The rootfs images for guest and observer VMs

```bash
make
```

Individual targets are also available:

```bash
make firecracker  # Build only Firecracker
make kernel       # Build only the kernel
make images       # Build only the rootfs images
make ioctl        # Build only the ioctl injector
```

## Use cases

The following introspection use cases are available:

| Use Case | Description |
| -- |  -- |
| `USE_CASE_PROCESS_LIST` | List all running processes in the target VM |
| `USE_CASE_OPEN_FILE_LIST` | List open files in the target VM |
| `USE_CASE_CREDENTIAL_LIST` | Inspect credential structures |
| `USE_CASE_ROOTKIT_MODULES` | Detect hidden kernel modules |
| `USE_CASE_ROOTKIT_SINGULARITY` | Detect Singularity LKM (process hide / heuristics / module scan) |
| `USE_CASE_TTY_CHECK` | Check TTY/keyboard input monitoring |
| `USE_CASE_KEYLOGGER_CHECK` | Detect keylogger presence |
| `USE_CASE_NETFILTER_FUNC_CHECK` | Check netfilter function hooks |
| `USE_CASE_VM_AREA_CHECK` | Inspect virtual memory areas |
| `USE_CASE_PROC_FILE_OPS` | Check /proc file operations for tampering |
| `USE_CASE_MICROBENCH` | Performance microbenchmark (Target must have at least 3 vcpu) |
| `USE_CASE_ALLOC_PAGES` | Memory allocation introspection (Does not handle more than 1 Observer running this use case at a time) |

### Create your own use case

You can add your own use cases by apllying these changes to the kernel and the ioctl_injector:
1. In the kernel:
- **Create** your use case and add it to the `linux-6.18/drivers/virtio/virtio_observer` folder
- **Add** the use case's header to the `linux-6.18/include/uapi/linux` folder
- **Assign** a macro to your use case in `virtio_observer_transporter.h` with the following template:
```c
#define OBSERVER_UC_IOCTL_/*Macro name*/ \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, /*Macro Id*/, __u32)
```
- **Include** your use case header to the `virtio_observer_transporter.c` and add a case in the `obs_target_mem_ioctl()` function using the macro you just created:
```c
case OBSERVER_UC_IOCTL_/*Macro name*/:
		result = /*name of your function*/(vo);
    break;
```
- **Add** the binary to the `linux-6.18/drivers/virtio/Makefile`:
```bash
obj-y += virtio_observer/use_case_spam_lock.o
```
2. In the ioctl_in:
- **Assign** an available value to your use case macro inside `run_use_case.h` and then add it to the dictionary in the `main.c`:
```c
{"Use case name", value}, /*this name will later be used for the cfg.yml*/
``` 
- **Add** a case in the `run_use_case()` (located in the `run_use_case.c` file) using the value you defined:
```c
case value:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_/*Macro name*/, out);
        break;
```

## Run the system

### Configure cfg.yml

The `cfg.yml` file is the main configuration file for the system. Key sections:

**boot-source**: Defines the kernel and boot arguments for the target VM
```yaml
boot-source:
  kernel_image_path: ../linux-6.18/vmlinux
  boot_args: console=ttyS0 reboot=k panic=1 pci=off init=/init.sh
```

**drives**: Defines the root filesystem for the target VM
```yaml
drives:
  - drive_id: rootfs
    path_on_host: ../images_builder/rootfs/guest.ext4
    is_root_device: true
    is_read_only: false
```

**machine-config**: Target VM resources (vCPUs and memory)
```yaml
machine-config:
  vcpu_count: 1
  mem_size_mib: 1024
```
*The number of vcpu's must match the value in `linux-6.18/drivers/memory/debuguer.c` in the `event_listener()` function*

**observers**: List of observer VMs. Each observer has its own configuration:
- `dom0-role`: Role of the observer (Default, Server, Client)
- `drives`: Observer's root filesystem
- `boot-source`: Observer kernel and boot args (specify use case here, e.g., `init=/init.sh USE_CASE_PROCESS_LIST`)
- `machine-config`: Observer resources including `access_target_memory: true` to enable introspection
- `memory-region`: (Optional) Restrict which memory regions the observer can access
- `allowed-functions`: (Optional) List of allowed functions in the observer.
- `probes-configuration`: (Optional) Configuration for probes if needed.
- `allowed-symbol`: (Optional) List of allowed symbols in the observer.

The default configuration applies if the optional attributes are not specified.
You can add multiple observers by adding more entries to the `observers` list.

To change the use case, modify the `boot_args` in the observer's `boot-source` section.

### Run Firecracker

Navigate to the firecracker-main folder and run:

```bash
cd firecracker-main
./target/release/firecracker --no-api --config-file ../cfg.yml --no-seccomp
```

Where `cfg.yml` is your configuration file.

**Output:**
- The target VM output will be printed to the terminal
- Observer outputs will be written to files named `Observer_n°X` where X is the observer ID (0, 1, 2, ...)



# RELATED WORK LINKS
## LibMicroVMI : 

- https://archive.fosdem.org/2020/schedule/event/rust_vm_introspection/  : Rustifying VMI 
- https://wenzel.github.io/libmicrovmi/index.html : LibVMI documentation. 

## LibVMI
https://libvmi.com/

This is a tool that can be leveraged not a framework
# OTHER LINKS

- Diamorphine (rootkit) :  https://github.com/m0nad/Diamorphine
- Commix (rootkit) :  https://github.com/commixproject/commix?tab=readme-ov-file
- Chkrootkit (rootkit) : https://www.chkrootkit.org/

# RELATED WORK LINKS
## LibMicroVMI : 

- https://archive.fosdem.org/2020/schedule/event/rust_vm_introspection/  : Rustifying VMI 
- https://wenzel.github.io/libmicrovmi/index.html : LibVMI documentation. 

## Malware

- Perfct malware
	* https://arstechnica.com/security/2024/10/persistent-stealthy-linux-malware-has-infected-thousands-since-2021/
	* https://www.aquasec.com/blog/perfctl-a-stealthy-malware-targeting-millions-of-linux-servers/

- Diamorphine LKM rootkit for Linux Kernels
	* https://github.com/m0nad/Diamorphine
		

# IO Pattern Capture with Block Probe

GoodKit provides a **Block probe** that intercepts and captures IO operations from the target VM. This probe is useful for analyzing disk access patterns, which can be leveraged for security use cases such as ransomware detection.

## How it works

The Block probe hooks into the target VM's block device layer and captures IO patterns (reads/writes). The collected data is made available to the observer VM for analysis.

## Configuration

To enable the Block probe, add the `probes-configuration` attribute to your observer configuration in `cfg.yml`:

```yaml
observers:
  - dom0-role: Default
    drives:
      - drive_id: rootfs_observer
        path_on_host: ../images_builder/rootfs/observer_alpine_io_consumer.ext4
        is_root_device: true
        is_read_only: false
    boot-source:
      kernel_image_path: ../linux-6.18/vmlinux
      boot_args: console=ttyS0 reboot=k panic=1 pci=off init=/init.sh
    machine-config: *observer_machine_cfg
    observer-transporter: *observer_transporter
    probes-configuration:
      - Block
      - Configuration
```

By adding an observer description in the `observers` field an other observer instance will be created during the firecracker boot.
Currently the recomended maximum number of observer running simutanously is 2, the module is able to handle more but might lead to some untested issues.

The `probes-configuration` list specifies which probes to enable:
- `Block`: Enables IO pattern capture
- `Configuration`: Enables configuration probing

## Analyzing collected data

An application running inside the observer VM can consume and analyze the captured IO data. The `usecase/replay_detect_ransomware/` folder contains tools for ransomware detection based on IO pattern analysis, including:

- **goodkit_detector**: An application that analyzes IO patterns to detect ransomware behavior
- **trace_replay**: Tools for replaying and analyzing disk traces

You can build your own analysis applications to process the captured IO data for custom security use cases.

