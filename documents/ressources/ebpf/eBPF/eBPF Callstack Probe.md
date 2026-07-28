```mermaid
graph TD
	SYSCALL_BPF --> bpf_prog_load
	SYSCALL_BPF --> bpf_raw_tracepoint_open
	


	bpf_prog_load --> bpf_check -- alloc trampoline --> check_attach_btf_id 
	check_attach_btf_id --> bpf_trampoline_compute_key -- used --> bpf_trampoline_get

	bpf_check -- init btf_vmlinux --> bpf_get_btf_vmlinux  --> btf_parse_vmlinux   -- depend __start_BTF --> btf_vmlinux([global btf_vmlinux])

	btf_vmlinux -- used --> bpf_check_attach_target -- set funk --> bpf_trampoline_get


	check_attach_btf_id --  link bpf_id to funk --> bpf_check_attach_target -- btf_name_by_offset --> kallsyms_lookup_name{{kallsyms_lookup_name}} -- find by name --> kallsyms_expand_symbol
	kallsyms_lookup_name -- get address --> kallsyms_sym_address
	


	bpf_trampoline_get --> dst_trampoline([prog->aux->dst_trampoline]) -- get --> bpf_trampoline_link_prog --> __bpf_trampoline_link_prog

	bpf_raw_tracepoint_open --> bpf_tracing_prog_attach --> bpf_trampoline_link_prog 
__bpf_trampoline_link_prog --> bpf_trampoline_update --> register_fentry -- set probe --> ftrace_set_filter_ip --> ftrace_set_addr -- register ftrace --> ftrace_set_hash --> ftrace_hash_move_and_update_ops --> __ftrace_hash_move_and_update_ops --> ftrace_hash_move 
__ftrace_hash_move_and_update_ops --> ftrace_ops_update_code  
ftrace_hash_move --indirect --> ftrace_hash_ipmodify_update -- find ip to tag flag--> __ftrace_hash_update_ipmodify

bpf_trampoline_update -- alloc ebpf memory --> bpf_tramp_image_alloc -- alloc TEXT memory --> arch_alloc_bpf_trampoline --> bpf_jit_alloc_exec --> execmem_alloc --> execmem_vmalloc -- find avaible vma --> __vmalloc_node_range

ftrace_set_hash -- lookup ftrace address-->  ftrace_match_addr --> __ftrace_match_addr --> ftrace_location -- find NOPE --> ftrace_location_range --> lookup_rec


__ftrace_match_addr -- register hash+shift guest addr --> add_hash_entry --> __add_hash_entry
ftrace_process_locs -- alloc ftrace pages --> lookup_rec

register_fentry -- manage handler addr --> register_ftrace_direct --> register_ftrace_function_nolock --> ftrace_startup -- non appler --> __register_ftrace_function --> ftrace_update_trampoline -- craft trampoline --> arch_ftrace_update_trampoline

ftrace_startup --> ftrace_hash_ipmodify_enable --> __ftrace_hash_update_ipmodify --> __ftrace_lookup_ip -- verify ip exist in pg table --> ftrace_lookup_ip

ftrace_startup -- command for enable --> ftrace_hash_rec_enable -- main engine --> __ftrace_hash_rec_update

ftrace_startup --> ftrace_startup_enable -- Poking text   --> ftrace_run_update_code --> arch_ftrace_update_code --> ftrace_modify_all_code --> ftrace_replace_code  -- get handler addr --> ftrace_get_addr_new -- prepare opcode --> ftrace_call_replace --> text_gen_insn --> __text_gen_insn
ftrace_replace_code -- replaced memcopy .text--> text_poke
 ```
 