
#include "../../include/linux_platform/run_use_case.h"
#include <stdio.h>

void run_use_case(int fd, int use_case, void *out) {
    int ret = 0;
    switch (use_case)
    {
    case USE_CASE_LIVENESS_DETECTION:
        ret = ioctl(fd,OBSERVER_UC_IOCTL_LIVENESS_DETECTION,out);
        break;
    case USE_CASE_RANSOMWARE_DETECTION:
        ret = 0;
        break;
    case USE_CASE_ROOTKIT_RUNQUEUE:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_ROOTKIT_RUNQUEUES, out);
        break;
    case USE_CASE_ROOTKIT_MODULES:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_ROOTKIT_SYSCALLS_MODULES, out);
        break;
    case USE_CASE_ROOTKIT_SINGULARITY:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_ROOTKIT_SINGULARITY, out);
        break;
    case USE_CASE_AFINFO:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_AFINFO, out);
        break;
    case USE_CASE_KEYBOARD_SNIFFER:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_KEYBOARD_SNIFFER, out);
        break;
    case USE_CASE_NETFILTER_HIJACKING:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_NETFILTER_HIJACKING, out);
        break;
    case USE_CASE_OPEN_FILE_LIST:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_OPEN_FILE_LIST, out);
        break;
    case USE_CASE_PRIVILEGE_ESCALATION:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_PRIVILEGE_ESCALATION, out);
        break;
    case USE_CASE_PROCESS_LIST:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_PROCESS_LIST, out);
        break;
    case USE_CASE_PROCESS_MEMMAP:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_PROCESS_MEMMAP, out);
        break;
    case USE_CASE_TTY_KEYLOGGER:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_TTY_KEYLOGGER, out);
        break;
    case USE_CASE_VFS_HOOK:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_VFS_HOOK, out);
        break;
    case USE_CASE_LOCK_UNLOCK:
	ret = ioctl(fd, OBSERVER_UC_IOCTL_LOCK_UNLOCK,out);
	break;
    case USE_CASE_MICROBENCH:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_MICROBENCH,out);
	break;
    case USE_CASE_ALLOC_PAGES:
        ret = ioctl(fd, OBSERVER_UC_IOCTL_ALLOC_PAGES, out);
        break;
    default:
        break;
    }

    if (ret < 0) {
        perror("ioctl");
    }
}
