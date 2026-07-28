#ifndef RUN_USE_CASE_H
#define RUN_USE_CASE_H

#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <stdint.h>
#include "obs_ioctl.h"


#define USE_CASE_ROOTKIT_RUNQUEUE 0
#define USE_CASE_ROOTKIT_MODULES 1
#define USE_CASE_ROOTKIT_SINGULARITY 16 // by bala : valeur du use case Singularity
#define USE_CASE_LIVENESS_DETECTION 2
#define USE_CASE_RANSOMWARE_DETECTION 3
#define USE_CASE_KEYBOARD_SNIFFER 4
#define USE_CASE_NETFILTER_HIJACKING 5
#define USE_CASE_OPEN_FILE_LIST 6
#define USE_CASE_PRIVILEGE_ESCALATION 7
#define USE_CASE_PROCESS_LIST 8
#define USE_CASE_AFINFO 9
#define USE_CASE_PROCESS_MEMMAP 10
#define USE_CASE_TTY_KEYLOGGER 11
#define USE_CASE_VFS_HOOK 12
#define USE_CASE_LOCK_UNLOCK 13
#define USE_CASE_MICROBENCH 14
#define USE_CASE_ALLOC_PAGES 15
void run_use_case(int fd, int use_case, void *out);

#endif
