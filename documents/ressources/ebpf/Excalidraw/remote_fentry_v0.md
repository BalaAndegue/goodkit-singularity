---

excalidraw-plugin: parsed
tags: [excalidraw]

---
==⚠  Switch to EXCALIDRAW VIEW in the MORE OPTIONS menu of this document. ⚠== You can decompress Drawing data with the command palette: 'Decompress current Excalidraw file'. For more info check in plugin settings under 'Saving'



# Code Block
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

ftrace_set_hash -- lookup ftrace address-->  ftrace_match_addr --> __ftrace_match_addr --> ftrace_location -- find NOPE --> ftrace_location_range --> lookup_rec


__ftrace_match_addr -- register hash+shift guest addr --> add_hash_entry --> __add_hash_entry
ftrace_process_locs -- alloc ftrace pages --> lookup_rec

register_fentry -- set handler --> register_ftrace_direct --> register_ftrace_function_nolock --> ftrace_startup -- non appler --> __register_ftrace_function --> ftrace_update_trampoline -- craft trampoline --> arch_ftrace_update_trampoline

ftrace_startup --> ftrace_hash_ipmodify_enable --> __ftrace_hash_update_ipmodify --> __ftrace_lookup_ip -- verify ip exist in pg table --> ftrace_lookup_ip

ftrace_startup -- command for enable --> ftrace_hash_rec_enable -- main engine --> __ftrace_hash_rec_update

ftrace_startup --> ftrace_startup_enable -- Poking text   --> ftrace_run_update_code --> arch_ftrace_update_code --> ftrace_modify_all_code --> ftrace_replace_code --> ftrace_get_addr_new  
ftrace_replace_code --> ftrace_call_replace
 ```
# Excalidraw Data

## Text Elements
## Element Links
wWmWIoky: [[eBPF Callstack Probe]]

%%
## Drawing
```compressed-json
N4KAkARALgngDgUwgLgAQQQDwMYEMA2AlgCYBOuA7hADTgQBuCpAzoQPYB2KqATLZMzYBXUtiRoIACyhQ4zZAHoFAc0JRJQgEYA6bGwC2CgF7N6hbEcK4OCtptbErHALRY8RMpWdx8Q1TdIEfARcZgRmBShcZQUebQBGAAYEmjoghH0EDihmbgBtcDBQMBKIEm4ICgB1fSqASTYAaxhUkshYRAqMzQRiYlxNYNbSzG5nHgAWAHYAVm0ATimlxIBm

RJ4ZgA4Vnf5SlrRxyYA2BKWpzfnN1fn5mYm9yAoSdW4V+MvtHnj4iZuVmaLHjHR5SBCEZTSN7xHjJRLHTbHIHHFbzHibUHWZRDNCJUHMKCkJoIADCbHwbFIFQAxPEEHS6cNIJpcNhGsoiUIOMQyRSqRJCdZmHBcIFskyIAAzQj4fAAZVgOPQklZGkCEoJRMaCCqL0k3Hi+MJxIVMCVEEEHglnMhHHCuTQhsKkDYIuwagOqCSeOdEE53LtzAdqA4Q

ll+IQvW4Uwm1ymoMYLHYXDQGxWCaYrE4ADlOGIDXcJpNNvEZk62hAhHB+lAo47ZujtokpkiViDfYRmAARdK14jcSUEMKgjnCOB1YjBvIAXVBmmE3IAosFMtkp7PfUQOI0Knk8ggAEIABQAYqgSQR8ATWY1UEeiT1p9OJRS2XXUIOrwh8e5xKgCm0YDlm08TOhuFbYEIBIGF2uBRNwxQVvoxD3q6waIRWUEIAA8vYJBOD2g5hjkA5Dt+zqlCybKjl

yxAALJwdgkgXhw9ChKRX6PJRN40dyDFQExy4ZFkUDcISQjkYBzI8f6PLkpSNKSkpTLcdRsnYW6HrcMcPpSRA86kMQTD8YJK4iWJpASVxzKUkZpC8gpEjUkpkoqTZhlMBprJabi1lSjKWS4JkABqnaEIMf6fmEFEAL7OjFoKENyWAVLgiQSpK5CZBO3ChrKhRxWA4EQLgcBwAqcF/oh0CSMJFREJCol7AwhAIBQB4yQucl8opLnKc1kGkGKUB1LW+

gKlqpLyfy6C0vS83DBAg3DaNGQdWpXUOTN0DkBwwqiuZA0iCtY0njK8qKn+FrkuUR1DSJq3jca2q6sQrypndJ0ZBNJqXRUlq3YUS3HQ9Y0AErCLa9oGp9oMZF57qwAaiS6ZAy1w/oJ6cFAJ5BTKnozLD2SPVj2RyoQRh/rCRMjWNAAqWBQAAgg1KboMEkpNUD6PE2NFWkMzQ1sBQtW4P2aB5fgNOPYu3JM0LIshOL6CikSVDS2N8tq3T8BXbJi3M

NgRKygAGm8qzJMcEwzMcPDzDpfwo4TQOG8b+AAJrcDwabaDMqzHLbHwzBsEztqURhsAYCG+mxvh/skKwlhM8QrAVGsZBDtGBsGfpdYtHIkOTlNe6jEAF8QCoIHA3DO6U5d0WwRmywMwTK1FkmQOXW3RxWB7ksrfrKCyAAU3zxrw8Tj2P1CoMkMwAJQSmDCDKGGooVKQQ+4KPawzzwu+8Afc+L2n3Mg2Tz04XAUDJsGkvNZlQUIMvyWkElyg96UgU

Rcr4kd2jRBq5oD/qCDgT8LJWV9MIKAW4/x/1PqUOwAArBA2AchyjAXABuTcwE/w4sOIGrIb6MDppHfAn92i63+ukNByYJSQWgvoHWnQJZhilpuNgb425kVBJlAwcoaE304Pg/+EB8ChGZrQkhZDcpsIKuABKdBpTBHQnFGKQA===
```
%%