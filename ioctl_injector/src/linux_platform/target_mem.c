#include "../../include/linux_platform/target_mem.h"
#include <stdio.h>

int open_mem_device() {
    int fd = open(TARGET_MEMORY_DEVICE_FILE, O_RDWR);
    if (fd < 0) {
        perror("open");
        return -1;
    }
    return fd;
}
void* map_memory(int fd, unsigned long size) {
    //implement the memory mapping here and perform a memory lock on the mapped memory
    printf("Mapping memory with size %ld and fd : %d\n", size, fd);
    void* addr = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (addr == MAP_FAILED) {
        perror("mmap");
        return NULL;
    }
    printf("Memory has been mapped successfully at address %p\n", addr);
    //perform a mlock on the mapped memory
    if (mlock(addr, size) < 0) {
        perror("mlock");
        return NULL;
    }
    printf("Memory has been locked successfully at address %p\n", addr);
    return addr;
}

long get_target_memsize(int fd) {
    long size = 0;
    int ret = 0;
    printf("Getting target memory size\n");
    ret = ioctl(fd, OBSERVER_TRANSPORTER_GET_TARGET_MEMORY_SIZE, &size) ;
    if (ret < 0) {
        perror("ioctl");
        return -1;
    }
    if(size == 0) {
        printf("Target memory size is 0\n");
        return -1;
    }
    printf("Target memory size is %ld\n", size);
    return size;
}

int unmap_memory(void* addr, unsigned long  size) {
    //perform a munlock on the mapped memory
    if (munlock(addr, size) < 0) {
        perror("munlock");
        return -1;
    }
    printf("Memory has been unlocked successfully\n");
    //perform a munmap on the mapped memory
    if (munmap(addr, size) < 0) {
        perror("munmap");
        return -1;
    }
    printf("Memory has been unmapped successfully\n");
    return 0;
}

int read_memory(int fd, unsigned int offset, void* buffer, unsigned int size) {
    //perform a lseek on the file descriptor to the given offset
    if (lseek(fd, offset, SEEK_SET) < 0) {
        perror("lseek");
        return -1;
    }

    //perform a read on the file descriptor to the given buffer
    if (read(fd, buffer, size) < 0) {
        perror("read");
        return -1;
    }
    printf("Memory has been read successfully\n");
    return 0;
}

int write_memory(int fd, unsigned int offset, void* buffer, unsigned int size) {
    //perform a lseek on the file descriptor to the given offset
    if (lseek(fd, offset, SEEK_SET) < 0) {
        perror("lseek");
        return -1;
    }
    //perform a write on the file descriptor to the given buffer
    if (write(fd, buffer, size) < 0) {
        perror("write");
        return -1;
    }
    printf("Memory has been written successfully\n");
    return 0;
}

void* init_target_mem_device(unsigned long* size, int* fd1) {
    int fd = open_mem_device();
    printf("Opening target memory device %d\n", fd);
    if (fd < 0) {
        return NULL;
    }
    *size = get_target_memsize(fd);
    printf("Target memory size is %ld\n", *size);
    void* addr = map_memory(fd, *size);
    if (addr == NULL) {
        return NULL;
    }
    *fd1 = fd;
    printf("Target memory has been initialized successfully\n");
    return addr;
}

void initialize_target_access_structs(int fd, struct process_info_observer* process_info) {
    int ret = ioctl(fd, OBSERVER_TARGET_MEM_IOCTL_GET_TASK_STRUCT, process_info);
    if (ret < 0) {
        perror("ioctl");
    }
}