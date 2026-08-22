# GoodKit Singularity Integration — Changelog

This changelog tracks the **integration and testing of the Singularity LKM rootkit within the GoodKit introspection framework**. Each version focuses on advancing rootkit stealth capabilities, eBPF evasion techniques, and framework validation.

## [v0.2.0] — Unreleased (eBPF Hook Refinement)

### Features
- **eBPF Hook Infrastructure**: Complete ftrace-based interception of `bpf_map_lookup_elem`, `bpf_ringbuf_*`, `perf_event_output`, and `__bpf_prog_run`.
- **Process Hiding via BPF**: Hide arbitrary PIDs from eBPF-based security tools (Falco, Tracee).
- **Network Port Masking**: Hide TCP/UDP connections on configured ports from both netlink and eBPF iterators.
- **Ring Buffer Filtering**: Suppress eBPF ring buffer events for hidden processes.

### Research Topics
- Analysis of kernel BPF map structures and trampolines (ftrace-based hooks at symbol level).
- Verifier bypass techniques via kernel-space modification.
- Comparison of hook placement: `bpf_map_*` vs `perf_event_output` vs ring buffer intercepts.

---

## [v0.1.1] — 2026-08-22 (Initial Release - Core Singularity + GoodKit Validation)

**Status**: ✅ First professional release with validated framework integration.

### Components Validated
- ✅ Firecracker VMM with observer VM support
- ✅ Linux 6.18 kernel with custom BPF/ftrace hooks
- ✅ Singularity LKM loaded and functional in guest VM
- ✅ IOCTL injector for observer introspection
- ✅ Basic process hiding and network masking

### Singularity Features Integrated
- **ftrace-based hooking**: All major system call and kernel function interception.
- **Process hiding**: PIDs removed from `/proc`, `ps`, monitoring tools.
- **File/directory hiding**: Pattern-based concealment.
- **Network hiding**: TCP/UDP connections and ports.
- **Signal-based privilege escalation**: `kill -59` for instant root access.
- **Audit log filtering**: Real-time dmesg/journalctl/klogctl sanitization.
- **Self-hiding**: Module removed from `lsmod`, `/sys/module`.
- **eBPF evasion (preliminary)**: Hooks on `bpf_map_lookup_elem`, `bpf_map_update_elem`, `__bpf_prog_run`.

### Test Results
- **Framework bootup**: Target + Observer VMs co-located in Firecracker, communication via VirtIO channels.
- **Rootkit loading**: `singularity.ko` insmod successful; automatic module hiding confirmed.
- **Process list discrepancy**: Hidden processes invisible to observer via `/proc` but visible via kernel memory introspection.
- **eBPF tool evasion**: Preliminary success hiding from Falco/Tracee ring buffer and perf events.

### Known Limitations & Open Questions
- Kernel build on CI is slow (timeout risk); pre-built vmlinux fallback needed.
- Ring buffer discard (`bpf_ringbuf_discard`) not always effective on all Falco versions.
- Security tools using direct kernel memory reads bypass eBPF hooks entirely — kernel module introspection still a gap.
- eBPF verifier modifications would require kernel recompilation; impact not yet quantified.

### Documentation & Setup
- Makefile orchestrates toolchain builds (Firecracker, kernel, IOCTL, rootkits).
- GitHub Actions release workflow triggered on tag `vX.Y.Z`.
- Release notes auto-generated from changelog.

---

## [v0.1.0] — 2024-Q1 (Framework Setup)

**Status**: 🏗️ Proof-of-concept integration of GoodKit + Singularity.

### Initial Setup
- Firecracker VMM forked and modified to support observer VMs.
- Linux 6.18 kernel with custom kernel module for introspection.
- Singularity LKM integrated as target workload.
- IOCTL-based communication between observer and target.

### Features
- Basic process listing from observer.
- Simple file/network hiding mechanisms.
- Module self-defense against basic detection.

---

## Release Schedule & Versioning

Versions follow **YYYY.MM** calendar versioning with incremental patches:

- **0.1.x**: Framework validation & core Singularity integration.
- **0.2.x**: eBPF evasion techniques refinement.
- **0.3.x**: Advanced kernel bypass (verifier, LSM, seccomp).
- **1.0.0**: Production-ready rootkit + framework for research publication.

Each release includes:
1. **Features**: New rootkit capabilities or framework enhancements.
2. **Test Results**: Documented observations on evasion effectiveness.
3. **Known Limitations**: Honest assessment of gaps and attack surface.
4. **Research Questions**: Open problems for next iteration.

---

## How to Contribute

Contributions to Singularity integration and eBPF evasion research are welcome:
1. Fork and create a feature branch.
2. Add tests or documentation for your changes.
3. Submit a PR; ensure labels align with release categories (`feat`, `fix`, `research`, `evasion`).

See [CONTRIBUTING.md](CONTRIBUTING.md) for more details.

---

## References

- **Singularity GitHub**: https://github.com/MatheuZSecurity/Singularity
- **GoodKit Framework**: This repository (introspection + observer VM setup).
- **Research Materials**: See `documents/ressources/ebpf/` for detailed eBPF analysis.

---

*Last updated: 2026-08-22*
