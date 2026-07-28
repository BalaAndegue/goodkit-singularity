#ifndef TARGET_MEM_H
#define TARGET_MEM_H

#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <stdint.h>


#define TARGET_MEMORY_DEVICE_FILE "/dev/target_mem"
#define OBSERVER_TRANSPORTER_TARGET_MEMORY_IOCTL_MAGIC 'h'
#define OBSERVER_TRANSPORTER_GET_TARGET_MEMORY_SIZE _IOR(OBSERVER_TRANSPORTER_TARGET_MEMORY_IOCTL_MAGIC, 4, long*)

struct process_info_observer {
	uint64_t phys_addr_init;
	uint64_t phys_addr_task;
	uint32_t target_pid;
};
#define OBSERVER_TARGET_MEM_IOCTL_GET_TASK_STRUCT _IOWR(OBSERVER_TRANSPORTER_TARGET_MEMORY_IOCTL_MAGIC, 5, struct process_info_observer*)


//Signature of the function that will perform a memory mapping on that memory file of a given size set as input
void* map_memory(int fd, unsigned long size);

//signature of the function that will get the target memsize
long get_target_memsize(int fd);

//Signature of the function that will perform a memory unmapping on that memory file
int unmap_memory(void* addr, unsigned long size);

//Signature of the function that will perform a memory read at the given offset
int read_memory(int fd, unsigned int offset, void* buffer, unsigned int size);

//Signature of the function that will perform a memory write at the given offset
int write_memory(int fd, unsigned int offset, void* buffer, unsigned int size);

void* init_target_mem_device(unsigned long* size, int* fd1);

void initialize_target_access_structs(int fd, struct process_info_observer* process_info);

#endif // TARGET_MEM_H