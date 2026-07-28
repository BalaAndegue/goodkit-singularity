
The extended Berkeley Packet Filter (eBPF) subsys-
tem in Linux enables the extension of kernel functionality with-
out modifying kernel code. In addition to its use in networking,
eBPF provides the flexibility to perform tracing, add security
checks, etc. To ensure that eBPF does not enable attackers to
compromise the kernel, eBPF includes a verifier to validate
every eBPF program before its execution, which includes
checks that aim to prevent eBPF programs from modifying
kernel memory due to memory errors. 

principe de sécuritée discuter dans [[ebpf-safety]]

[play with kernel events](https://www.kernel.org/doc/html/v5.0/trace/events.html)

# fonctionement

[tl;dr](https://www.srodi.com/posts/how-to-write-and-run-an-ebpf-program-on-linux/) quick tuto c ebpf

pour utiliser ebpf il faut un programe ebpf compiler est l'injecteur.

## User space: injecteur
partie du programe qui sert a charger le dit program eBPF.

en c ces la macro ... de la lib  libbpf, en rust ces auto

la macro va caller les bon syscall étudier dans [[BPF probe attach]] pour pouvoir charger [[verifier-fonctionement]] est attacher les probe


source [docs.kernel.org](https://docs.kernel.org/bpf/btf.html#bpf-prog-load)

```
Application:
    BPF_BTF_LOAD
        |
        v
    BPF_MAP_CREATE and BPF_PROG_LOAD
        |
        V
    ......
```

BPF_PROG_LOAD, va allouer et copier depuis l'espace utilisateur le code a executer ebpf est le vérifier est va init des structure pour attacher les probe

## kernel space: eBPF

code ebpf passer en 

partie réel eBPF, le programe ebpf est un bytecode d'une ISA imaginaire fait pour être facilement traduit en x86 par exemple par le JIT 


## ebpf environement
voir [[eBPF - Env]]

# Composition

- probe
- map
- helper
- bpf binary
- verifier
- jit

## probe

la premierre question qui nous interresse ces de savoir comment on attache notre programe eBPF a un événemnet.

analyse détailler du fonctionnement de la création de probe dans ebpf [[BPF probe attach]]
une explication général des probe dans [[Tra]]
## verrifier

va faire une analyse du programe ebpf donner par l'user voir [[verifier-fonctionement]] pour ensuite le charger est le compiler avec le JIT pui executer dans le kernel

## eBPF helper

fonction qui font proxy pour pour pouvoir accédée a de la mémoir ou des object ou interragire avec les api elle sont écrit (cotée ebpf) de magnierre a être safe (elle font des check) est de ce fait le verifier n'a pas besoin de les vérifier

par exemple parsing de packet

pour executer un program ebpf on a besoin de 2 partie

## MAP

permet de faire le lien entre le program eBPF kernel space est le programe user space. la plupart du temps ces une structure pour partager de la mémoir

PerCPU: Since preemption is disabled during program execution, no other programs will be able to concurrently access the same memory. This guarantees there will never be any race conditions and improves the performance due to the lack of congestion and synchronization logic, at the cost of having a large memory footprint.


## BTF

symbole additionell

[source](https://docs.ebpf.io/concepts/btf/)
[btf co-re](https://ebpfchirp.substack.com/p/why-does-my-ebpf-program-work-on) used for compatibility

fentry l'utilise pour localiser la fonction a debuguer


# tool/debug


voir [[debuging]]

[aya chain call exemple](https://yuki-nakamura.com/2024/10/12/ebpf-tail-calls-with-rust-aya/)
## observability
- pixie [datadog_tuto](https://www.datadoghq.com/blog/ebpf-guide/)
- cilium

## bpftrace:

superbe tool:

ces utiliser pour pouvoir faire des filtre ebpf en une ligne de commande.

`strace -e  bpf,perf_event_open,ioctl,ppoll  bpftrace -e 'uprobe:/bin/iwlist:iw_essid_escape { printf("openat:\n"); }'`

a besoin d'avoir le kernel compiler avec le suport btf pour fentry

### ebpf event type:

- [Probes](https://aya-rs.dev/book/programs/probes/)
- [Tracepoints](https://aya-rs.dev/book/programs/tracepoints/) => 2.6.32 2009 version  4.7
- [Socket Programs](https://aya-rs.dev/book/programs/sockets/)
- [Classifiers](https://aya-rs.dev/book/programs/classifiers/)
- [Cgroups](https://aya-rs.dev/book/programs/cgroups/)
- [Cgroup SKB](https://aya-rs.dev/book/programs/cgroup-skb/)
- [XDP](https://aya-rs.dev/book/programs/xdp/)
- [LSM](https://aya-rs.dev/book/programs/lsm/)

### Types de Probes Listing
##### utiliser: `bpftrace -l "*open*"` 

| Type         | Hook In  | Lister ce qu’on peut accrocher                  |
| ------------ | -------- | ----------------------------------------------- |
| `kprobe`     | kernel   | `cat /proc/kallsyms`                            |
| `fentry`     | kernel   | `bpftool btf dump file /sys/kernel/btf/vmlinux` |
| `tracepoint` | kernel   | `ls /sys/kernel/debug/tracing/events/`          |
| `uprobe`     | userland | `nm -D /chemin/vers/le/binaire`                 |

probe avaible: 
- `"/sys/kernel/debug/tracing/available_events"`
- `/proc/kallsyms`


avoir connaitre les *offset* et *size* des structure 
`/sys/kernel/debug/tracing/events/[category]/[name]`

Kprobe type for open fd
`/sys/bus/event_source/devices/kprobe/type`
### attach methodology:
voir doc `/usr/include/linux/bpf.h`

- `BPF_PROG_ATTACH`  (principalement du cgroup)
- `BPF_LINK_CREATE` (structure intermediaire) [doc](https://docs.ebpf.io/linux/syscall/BPF_LINK_CREATE/)
- `BPF_PROG_TYPE_TRACING` (utiliser pour les fentry)
-  `perf_event_open` + `ioctl` (classique pour kprobes, tracepoints),

résumer du travail dans [[BPF probe attach]]

[weakness](https://bughunters.google.com/blog/6303226026131456/a-deep-dive-into-cve-2023-2163-how-we-found-and-fixed-an-ebpf-linux-kernel-vulnerability)
