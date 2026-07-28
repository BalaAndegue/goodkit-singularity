#include <stdio.h>
#include "./include/observer_adapter/core.h"
#include "./include/linux_platform/target_mem.h"
#include "./include/linux_platform/run_use_case.h"
#include <string.h>
#include <sys/mman.h>
#include <stdlib.h>

#define NB_STREAMS 2


#define USECASE_NAME(x) #x

static const struct {
    const char *name;
    int value;
} use_cases[] = {
    {"USE_CASE_ROOTKIT_RUNQUEUE", USE_CASE_ROOTKIT_RUNQUEUE},
    {"USE_CASE_ROOTKIT_MODULES", USE_CASE_ROOTKIT_MODULES},
    {"USE_CASE_ROOTKIT_SINGULARITY", USE_CASE_ROOTKIT_SINGULARITY}, // by bala : ajout du nom du use case Singularity
    {"USE_CASE_LIVENESS_DETECTION", USE_CASE_LIVENESS_DETECTION},
    {"USE_CASE_RANSOMWARE_DETECTION", USE_CASE_RANSOMWARE_DETECTION},
    {"USE_CASE_KEYLOGGER_CHECK", USE_CASE_KEYBOARD_SNIFFER},
    {"USE_CASE_NETFILTER_FUNC_CHECK", USE_CASE_NETFILTER_HIJACKING},
    {"USE_CASE_OPEN_FILE_LIST", USE_CASE_OPEN_FILE_LIST},
    {"USE_CASE_CREDENTIAL_LIST", USE_CASE_PRIVILEGE_ESCALATION},
    {"USE_CASE_PROCESS_LIST", USE_CASE_PROCESS_LIST},
    {"USE_CASE_AFINFO", USE_CASE_AFINFO},
    {"USE_CASE_VM_AREA_CHECK", USE_CASE_PROCESS_MEMMAP},
    {"USE_CASE_TTY_CHECK", USE_CASE_TTY_KEYLOGGER},
    {"USE_CASE_PROC_FILE_OPS", USE_CASE_VFS_HOOK},
    {"USE_CASE_LOCK_UNLOCK", USE_CASE_LOCK_UNLOCK},
    {"USE_CASE_MICROBENCH", USE_CASE_MICROBENCH},
    {"USE_CASE_ALLOC_PAGES", USE_CASE_ALLOC_PAGES},
};

int main (int argc,char**argv) {
	//process user input
	int choose = -1;
	int loop = 0;
	int target_pid = 0;
	int mode = 0;
	int flags = 0;
	struct observer_use_case_args sing_args;
	void *ioctl_arg = NULL;

	if (argc < 2) goto err;

	for (int index = 0; index < sizeof(use_cases) / sizeof(use_cases[0]); index++) {
		if (strcmp(use_cases[index].name, argv[1]) == 0) {
			choose = use_cases[index].value;
			break;
		}
	}

	if (choose == -1) {
err:
		printf("invalid index do ./app USE_CASE_X [args]\n");
		for (int index = 0; index < sizeof(use_cases) / sizeof(use_cases[0]); index++) {
			printf("try %s\n", use_cases[index].name);
		}
		return 1;
	}

	if (choose == USE_CASE_ROOTKIT_SINGULARITY) {
		if (argc >= 3)
			target_pid = atoi(argv[2]);
		if (argc >= 4)
			mode = atoi(argv[3]);
		if (argc >= 5)
			flags = atoi(argv[4]);
		sing_args.use_case_id = USE_CASE_ROOTKIT_SINGULARITY;
		sing_args.mode = mode;
		sing_args.target_pid = target_pid;
		sing_args.flags = flags;
		ioctl_arg = &sing_args;
	} else {
		if (argc >= 3)
			loop = atoi(argv[2]);
		ioctl_arg = &loop;
	}
    long size;
    int fd;
    int max = 1;
    Context* context;
    //init the context
    int ret = init_context(&context, NB_STREAMS);

    struct process_info_observer process_info  = {
        .phys_addr_init = 0,
        .phys_addr_task = 0,
        .target_pid = 0
    };
    void* target_mem = init_target_mem_device(&size, &fd);
    
    if (target_mem == NULL) {
        perror("init_target_mem_device failed");
        return -1;
    }

    printf("[USERSPACE] Running use case %s\n", use_cases[choose].name);

    run_use_case(fd, choose, ioctl_arg);
    unmap_memory(target_mem, size);
    return 0;
}
