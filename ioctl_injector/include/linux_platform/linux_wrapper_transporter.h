#ifndef H_LINUX_WRAPPER_TRANSPORTER
#define H_LINUX_WRAPPER_TRANSPORTER

#include "./obs_ioctl.h"

#define PAGE_SIZE 4096
//write a structure thread_args in order to pass the arguments to the thread the arguements are :
// 1. the file descriptor of the device
// 2. the address on the device where to poll data from
// 3. the offset from where to start reading data
struct thread_args {
    int fd; //file descriptor of the device
    void* addr; //address on the device where to poll data from
    long offset; //offset from where to start reading data
    int (*callback)(void*); //callback function to process the data the callback returns 0 if ok and -1 if we should end stream polling
    int* should_end_polling; //flag to indicate if the polling should end
    struct StreamNode* stream_node; //the stream node to process
};

typedef struct linux_context {
    int fd;
    void* addr;
} linux_context_t;


//init the linux context
int initLinuxContext(Context* context);

//destroy the linux context
int destroyLinuxContext(Context* context);

// Function to open a device observer transporter
int openDevice();

// Function to close a device observer transporter
int closeDevice(int fd);

// Function to perform mmap on a device
void* mmapDevice(int fd, off_t offset, size_t length, int prot, int flags);

// Function to perform munmap on a device
int munmapDevice(void* addr, size_t length);

//perform a poll on a device
void* pollDevice(void* opaque/* int fd, struct pollfd* fds, nfds_t nfds, int timeout */);

// Function to create a thread to poll data from a device. it should take a callback function as an argument to process the data
int pollDeviceThread(Context*context, int fd, void* addr, struct stream* stream, struct request* request, int (*callback)(void*));

// write a function that transform an index to an offset. the index zero corresponds to the offset zero the index one corresponds to the second page offset so 4KB
long indexToOffset(int index);

//write a get response function that reads the response payload from the mmapped region. the response payload is in the offset 0 (the first page) of the mapped region + sizeof(struct request)
void* getResponse(void* addr);

//write a function that takes an address and return the response stream
void* getResponseStream(void* addr, unsigned int index);


int linux_send_request(void* context, struct request* req, void** response);


int linux_start_stream_request(void* context, struct stream* stream, struct request* req, int (*callback)(void*));

int linux_stop_stream_request(void* context, struct stream* stream);








#endif