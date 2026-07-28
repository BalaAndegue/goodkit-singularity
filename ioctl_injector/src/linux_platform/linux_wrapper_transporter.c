#include "../../include/linux_platform/linux_wrapper_transporter.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/poll.h>
#include <pthread.h>
pthread_key_t   key;
int openDevice() {
    int fd = open(OBSERVER_TRANSPORTER_DEVICE_FILE, O_RDWR);
    if (fd < 0) {
        perror("open");
        return -1;
    }
    return fd;
}

int closeDevice(int fd) {
    return close(fd);
}

void* mmapDevice(int fd, off_t offset, size_t length, int prot, int flags) {
    return mmap(NULL, length, prot, flags, fd, offset);
}

int munmapDevice(void* addr, size_t length) {
    return munmap(addr, length);
}

// Function to create a thread to poll data from a device. it should take a callback function as an argument to process the data
/* int pollDeviceThread(Context* context, int fd, void* addr, struct stream* stream, struct request* request, int (*callback)(void*)) {
    //printf("[USERSPACE] pollDeviceThread\n");
    pthread_t thread;
    struct thread_args* args = malloc(sizeof(struct thread_args));
    args->fd = fd;
    args->addr = addr;
    args->offset = 0;
    args->callback = callback;
    args->should_end_polling = NULL;
    int ret = pthread_create(&thread, NULL, pollDevice, args);
    if (ret < 0) {
        perror("pthread_create");
        return -1;
    }
    ret = send_stream_request(fd, stream, request);
    if (ret < 0) {
        perror("send_stream_request");
        return -1;
    }
    args->offset = ret;
    //printf("[USERSPACE] STREAM OFFSET %d \n",ret);
    //print that sending the stream request succeeded
    //printf("[USERSPACE] send_stream_request succeeded\n");

    ret = pthread_join(thread, NULL);
    printf("[USERSPACE] pollDeviceThread joined\n");
    if (ret < 0) {
        perror("pthread_join");
        return -1;
    }
    free(args);
    //delete stream from the list
    delete_stream_node(context->streams, stream);
    printf("[USERSPACE] pollDeviceThread end\n");
    return 0;
}
 */

void* handle_data(void* opaque) {
    //printf("[USERSPACE] handle_data 1\n");
    struct thread_args* args = (struct thread_args*) opaque;
    //int ret;
    //int fd = args->fd;
    void* addr = args->addr;
    unsigned int offset = 0;
    unsigned int offset_stream = 0;
    int (*callback)(void*) = args->callback;
    struct StreamNode* stream_node = args->stream_node;
    struct stream* stream;

    while(!args->offset) {
        usleep(10);
    }
    offset = args->offset;
    stream = (struct stream*) (addr+offset);
    //process data as long as the stream is not closed and data chunk is different from zero. 
    //printf("[USERSPACE] handle_data 2\n");
    //print the stream node with %p to see if it is not null do the same for the stream
    //printf("[USERSPACE] handle Stream node %p\n", stream_node);
    //printf("[USERSPACE] handle Stream %p\n", stream);

        // Tant qu'il y a des données disponibles ou que la lecture n'est pas terminée
        pthread_mutex_lock(&stream_node->mutex);
        while (stream_node->data_chunks > 0 || !stream_node->data_finished) {
            pthread_mutex_unlock(&stream_node->mutex);


            // Si data_chunk est supérieur à 0, traiter les données disponibles
            if (stream_node->data_chunks > 0) {
                if (callback(addr + offset + offset_stream + sizeof(struct stream))){
                    //printf("[USERSPACE] Stream number %d is closed due to error\n", offset/4096);
                    return NULL;
                }
                
                offset_stream += stream->size * stream->take;
                if((PAGE_SIZE - sizeof(struct stream)) - offset_stream < stream->size * stream->take) {
                    offset_stream = 0;
                }

                //offset_stream = offset_stream % (PAGE_SIZE - sizeof(struct stream));

                //printf("[USERSPACE] offset_stream %d\n", offset_stream);
                printf("[USERSPACE] Stream number %d is processed\n", offset/4096);
            // Acquérir le verrou (uniquement avant de modifier les variables partagées)
                pthread_mutex_lock(&stream_node->mutex);
                stream_node->data_chunks--;
                pthread_mutex_unlock(&stream_node->mutex);
            }

            // Si data_chunk est à 0, vérifier si la lecture est terminée (pas besoin de verrou)
            if (stream_node->data_chunks == 0) {
            // Si la lecture est terminée, sortir de la boucle
                if (stream_node->data_finished) {
                    break;
                }
            }
            pthread_mutex_lock(&stream_node->mutex);
        }
        pthread_mutex_unlock(&stream_node->mutex);

        return NULL;

    /* while (1) {
        pthread_mutex_lock(&stream_node->mutex);
        if (stream_node->data_chunks > 0) {
            printf("[USERSPACE] handle_data 3\n");

            stream_node->data_chunks--;
        pthread_mutex_unlock(&stream_node->mutex);
            if (callback(addr + offset + offset_stream + sizeof(struct stream))){
                printf("[USERSPACE] Stream number %d is closed due to error\n", offset/4096);
                return NULL;
            }
            offset_stream += stream->size * stream->take;
            offset_stream = offset_stream % PAGE_SIZE;

            printf("[USERSPACE] Stream number %d is processed\n", offset/4096);

        } else {
        pthread_mutex_unlock(&stream_node->mutex);

            if (stream && stream->status == STREAM_STATUS_CLOSED) {
                printf("[USERSPACE] handle Stream number %d is closed\n", offset/4096);
                return NULL;
            }
           
        }
       
    } */
    
}

int pollDeviceThread(Context* context, int fd, void* addr, struct stream* stream, struct request* request, int (*callback)(void*)) {
    //printf("[USERSPACE] pollDeviceThread\n");
   
    pthread_t thread_read;
    pthread_t thread_handle;
    struct StreamNode* stream_node;
    struct thread_args* args = malloc(sizeof(struct thread_args));
    args->fd = fd;
    args->addr = addr;
    args->offset = 0;
    args->callback = callback;
    args->should_end_polling = NULL;
    stream_node = get_stream_node(context->streams, stream);
    if(stream_node == NULL) {
        printf("[USERSPACE] Stream node is null\n");
        return -1;
    }
    stream_node->data_finished = 0;
    args->stream_node = stream_node;
    //args->queue = get_stream_chunk_queue_by_stream(context->stream_chunk_queue, stream);
    //printf("[USERSPACE] pollDeviceThread start\n");
    int ret = pthread_create(&thread_read, NULL, pollDevice, args);
    ret = pthread_create(&thread_handle, NULL, handle_data, args);
    //printf("[USERSPACE] pollDeviceThread thread launched\n");
    
    if (ret < 0) {
        perror("pthread_create");
        return -1;
    }
    ret = send_stream_request(fd, stream, request);
    //printf("[USERSPACE] pollDeviceThread send stream done\n");

    if (ret < 0) {
        perror("send_stream_request");
        return -1;
    }
    args->offset = ret;
    //printf("[USERSPACE] STREAM OFFSET %d \n",ret);
    //print that sending the stream request succeeded
    //printf("[USERSPACE] send_stream_request succeeded\n");

    ret = pthread_join(thread_read, NULL);
    ret = pthread_join(thread_handle, NULL);
    printf("[USERSPACE] pollDeviceThread joined\n");
    if (ret < 0) {
        perror("pthread_join");
        return -1;
    }
    free(args);
    //delete stream from the list
    delete_stream_node(context, stream);
    printf("[USERSPACE] pollDeviceThread end\n");
    return 0;
}


long indexToOffset(int index) {
    return index * 4096;
}


/* 
//TODO sometimes this function works fine, sometimes the pollin does not give the right stream status so fix it 
void* pollDevice(void* opaque) {
    struct thread_args* args = (struct thread_args*) opaque;
    int ret;
    int fd = args->fd;
    void* addr = args->addr;
    unsigned int offset = 0;
    int (*callback)(void*) = args->callback;
    //int* should_end = args->should_end_polling;
    struct stream* stream;
    //create a poll object and initialize it
    struct pollfd poll_fd;
    poll_fd.fd = fd;
    poll_fd.events = POLLIN;
    poll_fd.revents = 0;

    while(!args->offset) {
        usleep(10);
    }
    offset = args->offset;
    
    //polling started print
    //printf("[USERSPACE] Polling started\n");
    //while loop on the should_end argument
    while (1) {
        //poll the file descriptor
        ret = poll(&poll_fd, 1, -1);
        
        //event occured
        if (ret > 0) {

            //check if the event is a POLLIN event
            if (poll_fd.revents & POLLIN) {
                printf("[USERSPACE] POLLIN event\n");
                //the offset represents the page corresponding to the stream that we are reading from
                //get the stream from offset zero at the given page
                stream = (struct stream*) (addr+offset);
                //print the name of the stream
                printf("[USERSPACE] poll on Stream name: %s\nStatus : %d\n", stream->name, stream->status);
                //check if the stream is ready
                if (stream && stream->status == STREAM_STATUS_READY) {
                    
                    //call the callback function with the address of the stream
                    //print data read from stream number offset /4KB
                    //printf("[USERSPACE] Data read from stream number %ld\n", offset/4096);
                    if (callback(addr+offset+sizeof(struct stream))){
                        return NULL;
                    }
                    set_stream_status(fd, (offset/4096)-1, STREAM_STATUS_WAITING);
                    //wait until we are sure that the status is set to waiting

                    //print that the stream is waiting
                    printf("[USERSPACE] Stream number %d is waiting\n", offset/4096);
                   // stream->status = STREAM_STATUS_WAITING;
                } else if (stream && stream->status == STREAM_STATUS_CLOSED) {
                    //print that the stream is closed
                   printf("[USERSPACE] Stream number %d is closed 1\n", offset/4096);
                    //set the should_end flag to 1
                    // *should_end = 1;
                   printf("[USERSPACE] Stream number %d is closed 2\n", offset/4096);

                    if (callback(addr+offset+sizeof(struct stream))){
                    printf("[USERSPACE] Stream number %d is closed 3\n", offset/4096);

                        return NULL;
                    }
                    //this is the last data to be read from the stream so we can close
                    return NULL;
                } else {
                    //print that the stream is not ready
                    //printf("[USERSPACE] ELSE Stream number %d status\n", stream->status);
                    return NULL;
                }
            } 
        } else if (ret < 0) {
            perror("poll");
            return NULL;
        }
    }
    return opaque;
} */


//TODO sometimes this function works fine, sometimes the pollin does not give the right stream status so fix it 
void* pollDevice(void* opaque) {
    //printf("[USERSPACE] pollDevice 1\n");
    struct thread_args* args = (struct thread_args*) opaque;
    int ret;
    int fd = args->fd;
    void* addr = args->addr;
    unsigned int offset = 0;
    //int (*callback)(void*) = args->callback;
    struct StreamNode* stream_node = args->stream_node;
    //int* should_end = args->should_end_polling;
    struct stream* stream;
    //create a poll object and initialize it
    struct pollfd poll_fd;
    poll_fd.fd = fd;
    poll_fd.events = POLLIN;
    poll_fd.revents = 0;

    while(!args->offset) {
        usleep(10);
    }
    offset = args->offset;
    //printf("[USERSPACE] pollDevice 2\n");
    
    //polling started print
    //printf("[USERSPACE] Polling started\n");
    //while loop on the should_end argument
    while (1) {
        //poll the file descriptor
        ret = poll(&poll_fd, 1, -1);
        //printf("[USERSPACE] pollDevice 49.3\n");
        
        //event occured
        if (ret > 0) {

            //check if the event is a POLLIN event
            if (poll_fd.revents & POLLIN) {
                printf("[USERSPACE] POLLIN event\n");
                //the offset represents the page corresponding to the stream that we are reading from
                //get the stream from offset zero at the given page
                stream = (struct stream*) (addr+offset);
                //print the name of the stream
                printf("[USERSPACE] poll on Stream name: %s; Status : %d\n", stream->name, stream->status);
                //check if the stream is ready
                if (stream && stream->status == STREAM_STATUS_READY) {
                    
                    //call the callback function with the address of the stream
                    //print data read from stream number offset /4KB
                    //printf("[USERSPACE] Data read from stream number %ld\n", offset/4096);
                    //printf("[USERSPACE] poll Stream node %p\n", stream_node);
                    //printf("[USERSPACE] poll Stream %p\n", stream);
                    pthread_mutex_lock(&stream_node->mutex);
                    stream_node->data_chunks++; //TODO put a mutex here
                    pthread_mutex_unlock(&stream_node->mutex);
                    /* if (callback(addr+offset+sizeof(struct stream))){
                        return NULL;
                    } */
                    set_stream_status(fd, (offset/4096)-1, STREAM_STATUS_WAITING);
                    //wait until we are sure that the status is set to waiting
                    /* while (stream->status != STREAM_STATUS_WAITING) {
                        usleep(1000);
                    } */
                    //print that the stream is waiting
                    //printf("[USERSPACE] Stream number %d is waiting\n", offset/4096);
                   // stream->status = STREAM_STATUS_WAITING;
                } else if (stream && stream->status == STREAM_STATUS_CLOSED) {
                    //print that the stream is closed
                   //printf("[USERSPACE] Stream number %d is closed 1\n", offset/4096);
                    //set the should_end flag to 1
                    //*should_end = 1;
                    pthread_mutex_lock(&stream_node->mutex);
                    stream_node->data_chunks++; 
                    stream_node->data_finished = 1; 
                    pthread_mutex_unlock(&stream_node->mutex);
                   //printf("[USERSPACE] Stream number %d is closed 2\n", offset/4096);

                    /* if (callback(addr+offset+sizeof(struct stream))){
                    printf("[USERSPACE] Stream number %d is closed 3\n", offset/4096);

                        return NULL;
                    } */
                    //this is the last data to be read from the stream so we can close
                    return NULL;
                } else {
                    //printf("[USERSPACE] Error : Stream number %d is not ready\n", offset/4096);
                    pthread_mutex_lock(&stream_node->mutex);
                    stream_node->data_finished = 1; 
                    pthread_mutex_unlock(&stream_node->mutex);
                    //print that the stream is not ready
                    //printf("[USERSPACE] ELSE Stream number %d status\n", stream->status);
                    return NULL;
                }
            } else {
                //printf("[USERSPACE] POLLIN event not detected\n");
            }
        } else if (ret < 0) {
            perror("poll");
            return NULL;
        }
    }
    return opaque;
}

void* getResponse(void* addr) {
    //print the offset of the response
    //printf("offset of the response %ld\n", sizeof(struct request));
    return addr + sizeof(struct request);
}

void* getResponseStream(void* addr, unsigned int index) {
    //print the offset of the response
    //printf("offset of the response stream %ld\n", sizeof(struct stream));
    return addr+ indexToOffset(index) + sizeof(struct stream);
}

int linux_send_request(void* context, struct request *req, void **response)
{
    Context *context_1 = (Context *)context;
    int fd = ((linux_context_t *)context_1->platform_data)->fd;
    void *addr = ((linux_context_t *)context_1->platform_data)->addr;

    int ret = send_request(fd, req);
    if (ret != 0)
    {
        *response = NULL;
        perror("send_request");
        return -1;
    }

    void *resp = getResponse(addr);
    *response = resp;
    if (resp == NULL)
    {
        perror("getResponse");
        return -1;
    }

    return 0;
}

//TODO dans le polldevicethread retirer le thread_join et retourner ce qu'il faut pour permettre join plus tard.
int linux_start_stream_request(void* context_1, struct stream* stream, struct request* req, int (*callback)(void*)) {
    Context *context = (Context *)context_1;
    //int stream_index = 0;
    //void* response_address;
    int fd = ((linux_context_t*)context->platform_data)->fd;
    void* addr = ((linux_context_t*)context->platform_data)->addr;
    int ret = 0;
    //insert_stream_node(context->streams, stream);
    //stream_index = get_stream_index(context->streams, stream);
    //response_address = getResponseStream(addr, stream_index);
    ret =  pollDeviceThread(context, fd, addr, stream, req, callback);
    return ret;
}

int linux_stop_stream_request(void* context, struct stream* stream) {
    Context* context_1 = (Context*) context;
    char* stream_name = stream->name;
    int fd = ((linux_context_t*)context_1->platform_data)->fd;
    return send_end_stream_request(fd, stream_name);
}

int initLinuxContext(Context* context){
    linux_context_t* linux_context = (linux_context_t*) calloc(1,sizeof(linux_context_t));
    linux_context->fd = openDevice();
    if (linux_context->fd < 0) {
        perror("openDevice");
        free(linux_context);
        return -1;
    }
    
    linux_context->addr = mmapDevice(linux_context->fd, 0, PAGE_SIZE + (context->total_streams*PAGE_SIZE), PROT_READ | PROT_WRITE, MAP_SHARED);
    if (linux_context->addr == MAP_FAILED) {
        perror("mmap FAILED on observer transporter");
        free(linux_context);
        return -1;
    }
    context->platform_data = linux_context;  

    //set the three callbacks to the context
    printf("[USERSPACE] send request before %p\n", context->send_request);
    context->send_request = linux_send_request;
    printf("[USERSPACE] send request after %p\n", context->send_request);
    context->start_stream_request = linux_start_stream_request;
    context->stop_stream_request = linux_stop_stream_request;
    printf("[USERSPACE] Linux context initialized with memory size : %d\n", PAGE_SIZE + (context->total_streams*PAGE_SIZE));
    return 0;
}

int destroyLinuxContext(Context* context) {
    linux_context_t* linux_context = (linux_context_t*) context->platform_data;
    int ret = munmapDevice(linux_context->addr, PAGE_SIZE + (context->total_streams*PAGE_SIZE));
    if (ret < 0) {
        perror("memory unmap failed");
        return -1;
    }
    ret = closeDevice(linux_context->fd);
    if (ret < 0) {
        perror("closing device failed");
        return -1;
    }
    free(linux_context);
    printf("[USERSPACE] Linux context destroyed with size %d\n", PAGE_SIZE + (context->total_streams*PAGE_SIZE));
    return 0;
}