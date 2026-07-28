


la question est de ce poser de quoi a besoin l'environnement ebpf pour fonctionner


runtime callable [man bpf helper](https://man7.org/linux/man-pages/man7/bpf-helpers.7.html):
- kstack -> **bpf_get_stack** need _ctx_
- getpid

il faut chercher en prio: 

quelle sont les argument d'entrée / structure donnée a eBPF au démarage


usecase:
savoir la fréquance d'appelle d'un fentry pour ça on fait un bpf_get_current_pid_tgid => a besoin de la strucure task

| func                     | variable |
| ------------------------ | -------- |
| bpf_get_current_pid_tgid | task     |
| backtrace                | ctx      |
task => read current task => current=> current_task


backtrace => __bpf_get_stack => get_perf_callchain ->get_perf_callchain

ctx est passer en argument au démarage 


spoof symbole function remote


you take the symbole and change addr dynamiclyw

le ctx est 



---
### getting the stack done:

```c
regs = task_pt_regs(task);
 __bpf_get_stack(regs, task, NULL, buf, size, flags, may_fault);


get_callchain_entry_for_task(struct task_struct *task, u32 max_depth)
stack_trace_save_tsk
arch_stack_walk
```