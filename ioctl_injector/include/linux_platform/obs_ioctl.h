#ifndef OBS_IOCTL_H
#define OBS_IOCTL_H

#include <sys/ioctl.h>
#include <linux/ioctl.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include "../observer_adapter/types.h"

#define OBSERVER_TRANSPORTER_DEVICE_FILE "/dev/obs_transporter"
#define OBSERVER_TRANSPORTER_IOCTL_MAGIC 'h'

struct stream_request_ioctl {
    struct stream* stream;
    struct request* request;
};

/*
write this in Cwith the documentation
pub enum ResponseStatus {
    /// The request was successful
    #[default]
	RequestStatusOk = 0,
    /// The location of the request probe is not a VMM
	RequestStatusErrorLocationNotVmm = 1,
    /// The location of the request is not a VM
	RequestStatusErrorLocationNotVm = 2,
    /// The request failed from probe
	RequestStatusErrorFailureFromProbe = 3,
    ///Internal VMM error
    RequestStatusErrorInternalVmm = 4,
}
*/
enum {
    REQUEST_STATUS_OK = 0, //The request was successful
    REQUEST_STATUS_ERROR_LOCATION_NOT_VMM = 1, //The location of the request probe is not a VMM
    REQUEST_STATUS_ERROR_LOCATION_NOT_VM = 2, //The location of the request is not a VM
    REQUEST_STATUS_ERROR_FAILURE_FROM_PROBE = 3, //The request failed from probe
    REQUEST_STATUS_ERROR_INTERNAL_VMM = 4, //Internal VMM error
};

//create OBSERVER_TRANSPORTER_IOCTL_REQUEST that takes a request from userspace as an argument
#define OBSERVER_TRANSPORTER_IOCTL_REQUEST _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 0, struct request*)
//create OBSERVER_TRANSPORTER_IOCTL_STREAM that takes a stream and a request from userspace as an argument
#define OBSERVER_TRANSPORTER_IOCTL_START_STREAM _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 1, struct stream_request_ioctl*)
//create an ioctl that will end a stream
#define OBSERVER_TRANSPORTER_IOCTL_END_STREAM _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 2,char*)
//create an ioctl that modifies the status of a stream
#define OBSERVER_TRANSPORTER_IOCTL_SET_STATUS _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 3, unsigned int)

//Use cases ioctls
#define OBSERVER_UC_IOCTL_ROOTKIT_RUNQUEUES _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 6, uint32_t)
//Use case: ROOTKIT SYSCALL TABLE AND MODULES
#define OBSERVER_UC_IOCTL_ROOTKIT_SYSCALLS_MODULES _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 7, uint32_t)
// Use case: ROOTKIT SINGULARITY DETECTION
struct observer_use_case_args {
    uint32_t use_case_id;
    uint32_t mode;
    uint32_t target_pid;
    uint32_t flags;
};

#define OBSERVER_UC_IOCTL_ROOTKIT_SINGULARITY _IOW(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 21, struct observer_use_case_args) // IOCTL userland pour Singularity
//Use case: LIVENESS DETECTION
#define OBSERVER_UC_IOCTL_LIVENESS_DETECTION _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 8, uint32_t)
// Use case : AFINFO
#define OBSERVER_UC_IOCTL_AFINFO \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 19, uint32_t)
// Use case : Keyboard sniffer
#define OBSERVER_UC_IOCTL_KEYBOARD_SNIFFER \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 10, uint32_t)
// netfilter hijacking
#define OBSERVER_UC_IOCTL_NETFILTER_HIJACKING \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 11, uint32_t)
// open file list
#define OBSERVER_UC_IOCTL_OPEN_FILE_LIST \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 12, uint32_t)
// privilege escalation
#define OBSERVER_UC_IOCTL_PRIVILEGE_ESCALATION \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 13, uint32_t)
// process list
#define OBSERVER_UC_IOCTL_PROCESS_LIST \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 14, uint32_t)
// process emmap
#define OBSERVER_UC_IOCTL_PROCESS_MEMMAP \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 15, uint32_t)
// tty keylogger
#define OBSERVER_UC_IOCTL_TTY_KEYLOGGER \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 16, uint32_t)
// vfs hook
#define OBSERVER_UC_IOCTL_VFS_HOOK \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 17, uint32_t)
// Lock only
#define OBSERVER_UC_IOCTL_LOCK_UNLOCK \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 18, uint32_t)
// total war microbench
#define OBSERVER_UC_IOCTL_MICROBENCH \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 9, uint32_t)
// alloc pages use case
#define OBSERVER_UC_IOCTL_ALLOC_PAGES \
    _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 20, uint32_t)

// signature for a function that sends an ioctl request to the kernel
int send_request(int fd, void* data);
//signature for a function that sends a stream request to the kernel
int send_stream_request(int fd, struct stream* stream, struct request* request);
//signature for a function that sends a should end stream request to the kernel 
int send_end_stream_request(int fd, char* stream_name);
//set stream status
int set_stream_status(int fd, unsigned int stream_id, unsigned int status);

/*write a function that takes an unsigned integer, and parse the status of the request. 
The 2 lower bytes of the request represents the status of the request coming from the probe 
The 2 higher bytes of the request represents the status of the request coming from the request itself
write a first function that extract the first one and another function that extract the second one
*/
//signature for a function that parse the status of a request
unsigned int parse_request_status(unsigned int status);
//signature for a function that parse the status of a probe request
unsigned int parse_probe_request_status(unsigned int status);

//function that parses the status of a request and prints the correct text
void print_request_status(unsigned int status);

#endif