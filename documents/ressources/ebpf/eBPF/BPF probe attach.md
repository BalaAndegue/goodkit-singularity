[tl;dr](https://ebpfchirp.substack.com/p/tracepoints-kprobes-or-fprobes-which)
[résumer des probe](https://jvns.ca/blog/2017/07/05/linux-tracing-systems/) Gold
# tacing de openat

**tl;dr** les test suivant vont montrer que en fonction de la techno de traçage la méthodologie employer par bpftrace n'est pas la meme.

nous isoleron 2 partern d'attachement:
- `perf_event + ioctl`
- `BPF_RAW_TRACEPOINT_OPEN`


pour rechercher une probe parmis toute dispo on utilise`bpftrace -l "*openat*"`

pour avoir les argument utilisable -v:
`bpftrace -lv 'fentry:do_sys_openat2'`

il y a 3 type de probe possible:
- `fentry`
- `kprobe`
- `tracepoint`

## bpftrace *tracepoint*

### commande 

```
strace -e  bpf,perf_event_open,ioctl\
bpftrace -e 'tracepoint:syscalls:sys_exit_openat\
{ printf("openat: %s \n",comm); }' 2> tracepoint
```

### Analyse strace:

`BPF_PROG_LOAD` charge le programe ebpf dans le kernel lance la vérification, retourne un fd pour le manipuler
```
bpf(BPF_PROG_LOAD, {prog_type=BPF_PROG_TYPE_TRACEPOINT, insn_cnt=31, insns=0x60f19331b920, license="GPL", log_level=0, log_size=0, log_buf=NULL, kern_version=KERNEL_VERSION(6, 13, 8), prog_flags=0, prog_name="tracepoint_sysc", prog_ifindex=0, expected_attach_type=BPF_CGROUP_INET_INGRESS, prog_btf_fd=5, func_info_rec_size=8, func_info=0x60f193346c70, func_info_cnt=1, line_info_rec_size=16, line_info=0x60f19335fc60, line_info_cnt=1, attach_btf_id=0, attach_prog_fd=0, fd_array=NULL}, 148) = 6
```

`perf_event` crée un compteur d'événement avec `type=PERF_TYPE_TRACEPOINT` et `config=766`.
```
perf_event_open({type=PERF_TYPE_TRACEPOINT, size=0 /* PERF_ATTR_SIZE_??? */, config=766, sample_period=1, sample_type=0, read_format=0, precise_ip=0 /* arbitrary skid */, ...}, -1, 0, -1, PERF_FLAG_FD_CLOEXEC) = 8
```

on notera que **766** précise le point d'accroche pour un syscall sys_exit_openat.
`cat /sys/kernel/debug/tracing/events/syscalls/sys_exit_openat/id => 766`


activation du compteur sur le programe ebf:
on utilise le fd du compteur est du programe ebf, 8 et 6.

```
ioctl(8, PERF_EVENT_IOC_SET_BPF, 6)     = 0
ioctl(8, PERF_EVENT_IOC_ENABLE, 0)      = 0
```

### patern `perf_event + ioctl`

## bpftrace *kprobe*

### commande:

```
strace -e  bpf,perf_event_open,ioctl\
bpftrace -e 'kprobe:do_sys_openat\
{ printf("openat: %s \n",comm); }' 2> kprobe
```

### strace:

il y a plusieur bpf program loader j'ai du donc extraire celuit avec le pro_name le plus logique.

```
bpf(BPF_PROG_LOAD, {prog_type=BPF_PROG_TYPE_KPROBE, insn_cnt=31, insns=0x5f47e8e221d0, license="GPL", log_level=0, log_size=0, log_buf=NULL, kern_version=KERNEL_VERSION(6, 13, 8), prog_flags=0, prog_name="kprobe_do_sys_o", prog_ifindex=0, expected_attach_type=BPF_CGROUP_INET_INGRESS, prog_btf_fd=5, func_info_rec_size=8, func_info=0x5f47e8e1a200, func_info_cnt=1, line_info_rec_size=16, line_info=0x5f47e8e81d70, line_info_cnt=1, attach_btf_id=0, attach_prog_fd=0, fd_array=NULL}, 148) = 6

perf_event_open({type=0x8 /* PERF_TYPE_??? */, size=0x88 /* PERF_ATTR_SIZE_??? */, config=0, sample_period=1, sample_type=0, read_format=0, precise_ip=0 /* arbitrary skid */, ...}, -1, 0, -1, PERF_FLAG_FD_CLOEXEC) = 8

ioctl(8, PERF_EVENT_IOC_SET_BPF, 6) = 0

ioctl(8, PERF_EVENT_IOC_ENABLE, 0) = 0
```

cette foit strace ne peut pas lire la structure passer dans `perf_event_open`  mais je confirme que ces le bon type qui est passer a perf_event_open:

ou bien elle est donner en argumetn par le load 

`cat /sys/bus/event_source/devices/kprobe/type => 8`
###  patern ``perf_event + ioctl``


## bpftrace *fentry*
### commande
```
strace -e  bpf,perf_event_open,ioctl bpftrace -e 'fentry:vmlinux:do_sys_openat2 { printf("openat: %s \n",comm); }' 2> fentry
```
### strace:
```
bpf(BPF_PROG_LOAD, {prog_type=BPF_PROG_TYPE_TRACING, insn_cnt=384, insns=0x5d396025c610, license="Dual MIT/GPL", log_level=0, log_size=0, log_buf=NULL, kern_version=KERNEL_VERSION(6, 13, 8), prog_flags=0, prog_name="fentry", prog_ifindex=0, expected_attach_type=BPF_TRACE_FENTRY, prog_btf_fd=0, func_info_rec_size=0, func_info=NULL, func_info_cnt=0, line_info_rec_size=0, line_info=NULL, line_info_cnt=0, attach_btf_id=60190, attach_prog_fd=0, fd_array=NULL}, 152) = 20

bpf(BPF_RAW_TRACEPOINT_OPEN, {raw_tracepoint={name=NULL, prog_fd=6, cookie=0}}, 24) = 8
```
strace ne lit pas le noms du symbole.

### patern `BPF_RAW_TRACEPOINT_OPEN`
## Aya *fentry*

la attach_btf_id=60190 est commune entre les 2 

[btf format](https://docs.kernel.org/bpf/btf.html)


```
strace -e  bpf,perf_event_open,ioctl\
sh -c "RUST_LOG=info ./target/release/fentry" 2> fentry
```

comme bpftrace fentry

# etude fentry

comme vue précédament le symbole ou on va s'attacher est un type BTF on a vue que entre plusieur run ces le même, on remarque aussi que attach prend un btf file descriptor ces donc ici que le programe userspace l'attache

utiliser par `BPF_PROG_TYPE_TRACING`

### notion de [trampoline](https://docs.ebpf.io/linux/concepts/trampolines/):

ces ce qui permet de jump dans d'autre fonction.
utiliser par ebpf cela consiste a faire des trou dans le "prémisse" de la fonction, ces a dire insérée des NOPE. afin de les remplacer au runtime par un CALL en direction d'une fonction spécial


# analyse `bpf_raw_tracepoint_open`

cette fonction est notre entrypoint car elle est celle apres le `BPF_PROG_LOAD`, elle prend en argument un string de la probe a analyser et le df a attacher. néemoins dans notre cas le string est empty.

il est indiquer dans le code que si le string est vide il faut allor ce référée a la structure prog initialiser l'ors du `BPF_PROG_LOAD`  

dans notre démarche d'annoter le code guest il faut chercher comment `bpf_raw_tracepoint_open` il faut remplacer l'adresse de la probe résolue avec l'adresse de la probe du guest  kernel.

dans la fonction bpf_raw_tracepoint_open nous avons un type `BPF_PROG_TYPE_TRACING` le comentaire dit que on part du principe que le "btf_id" va être utiliser pour localiser le point d'acroche sachant qu'il a été set a moment du `BPF_PROG_LOAD` pour apres utiliser la fonction `bpf_tracing_prog_attach` on va load `tracing_prog_attach`

dans `tracing_prog_attach` on va effectivement copier 

trampoline est init au load pour a l'atache etre recycler

voir [[eBPF Callstack Probe]]

__ftrace_lookup_ip => modifier ça ne crash plus  ATTENTION => comprend pas pk modifier cette fonction 

## bpf_id --> trampoline

bpf_id est utiliser pour set le trampoline qui lui est utiliser pour l'installation du hook.

le bpf_id est donner au moment du `BPF_PROG_LOAD` est la structure trampoline est initialiser au moment de la vérification.

la clef est faite a partire du btf_id (dépend du context) est est hasher (linux fait des hash avec une multiplication d'un nombre impaire est garde juste les bit fort) pour acédée a une entrée dans la *trampoline_table*. ça utiliser [[liste head]]

btf_check va ce démener pour avoir "btf_vmlinux" dispo 

bpf_check_attach_target va utiliser btf_vmlinux pour pouvoir résoudre le symbole est avoir un noms

il va utiliser ce noms dans kallsyms_lookup_name qui va appeler 2 fonction une pour avoir le symbole en fonction du noms est l'autre pour avoir l'adresse du symbole en fonction de l'offset

bpf_check_attach_target va donc ensuite dans une structure ratacher au file descripteur(check) qui est utiliser pour build le trampoline attacher le noms de la fonction ou ce ratacher est sont addresse

ensuite le bpf_raw_tracepoint_open va appeler  bpf_trampoline_link_prog qui va être l'installation du trampoline 

bpf_get_btf_vmlinux --> btf_vmlinux = btf_parse_vmlinux() !!! header bpf pour la bpfid 


bpf_trampoline_update --> arch_prepare_bpf_trampoline -->  bpf_trampoline_link_prog


validar



Fprobes programs can be attached to BPF programs such as XDP, TC or cGroup programs which makes debugging eBPF programs easier. Kprobes lack this capability.


## ftrace_set_filter_ip

on s'attend a ce qu'on utilise "bpf_arch_text_poke" sauf que en réalitée on utilise ftrace_set_filter_ip.

car les fonction tester jusque la sont des fonction tracer sont déja pris en charge par ftrace 

en effect ftrace est une technique de débug qui n'es pas une "probe" exposer mais une technique de [trampoline](https://docs.ebpf.io/linux/concepts/trampolines/#ftrace) 



tracing:>


```
bpftrace  240419 100582.062024:    1120982 cycles:P:    
       ffffffff82d12d30 _find_next_bit+0x0 ([kernel.kallsyms])  
       ffffffff8283f7c7 smp_call_function_many_cond+0x177 ([kernel.kallsyms])  
       ffffffff8283fbf4 on_each_cpu_cond_mask+0x24 ([kernel.kallsyms])  
       ffffffff826a1350 text_poke_bp_batch+0x210 ([kernel.kallsyms])  
       ffffffff826a278f text_poke_finish+0x1f ([kernel.kallsyms])  
       ffffffff82891444 ftrace_modify_all_code+0x114 ([kernel.kallsyms])  
       ffffffff82896296 ftrace_startup+0xc6 ([kernel.kallsyms])  
       ffffffff82896370 register_ftrace_function_nolock+0x20 ([kernel.kallsyms])  
       ffffffff828967f6 register_ftrace_direct+0x2c6 ([kernel.kallsyms])  
       ffffffff82946f1e bpf_trampoline_update+0x41e ([kernel.kallsyms])  
       ffffffff8294722d __bpf_trampoline_link_prog+0xdd ([kernel.kallsyms])  
       ffffffff829473c2 bpf_trampoline_link_prog+0x32 ([kernel.kallsyms])  
       ffffffff828fce02 bpf_tracing_prog_attach+0x3d2 ([kernel.kallsyms])  
       ffffffff828fd1f4 bpf_raw_tp_link_attach+0x224 ([kernel.kallsyms])  
       ffffffff828fe801 __sys_bpf+0x1261 ([kernel.kallsyms])  
       ffffffff828ffd81 __x64_sys_bpf+0x21 ([kernel.kallsyms])  
       ffffffff833f8667 do_syscall_64+0xb7 ([kernel.kallsyms])  
       ffffffff82400130 entry_SYSCALL_64_after_hwframe+0x77 ([kernel.kallsyms])  
           7f7b11b19a1d syscall+0x1d (/nix/store/vbrdc5wgzn0w1zdp10xd2favkjn5fk7y-glibc-2.40-66/lib/libc.so.6)
```

cette fonction sert a ajouter l'addresse de la fonction prober dans la liste des ftrace a placer ça utilise des hashmap des des structure.

### ftrace_match_addr
cette fonction est utiliser pour pouvoir trouver la vrais addresse du nope est de savoir si ces suporter 

pour le POC on va forcer en utilsant une fonction don on connais l'adresse de début

on va le laisser s'initialiser avec le bon ip est on va le traduire apres l'addresse de la structure avant register_ftrace_direct


__ftrace_match_addr__ au finnal on va chercher le chift puis on va convertire l'addresse avec l'autre estpace d'adressage il faut le rendre effectif

### çamarche

faut traduire les address dans lookup_ip et changer le poke_text

oupa 