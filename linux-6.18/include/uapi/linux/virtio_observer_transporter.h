#ifndef _LINUX_VIRTIO_OBSERVER_TRANSPORTER_H
#define _LINUX_VIRTIO_OBSERVER_TRANSPORTER_H
/* This header is BSD licensed so anyone can use the definitions to implement
 * compatible drivers/servers.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of IBM nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL IBM OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE. */
#include <linux/types.h>
#include <linux/virtio_types.h>
#include <linux/virtio_ids.h>
#include <linux/workqueue.h> 
#include <linux/module.h>
#include <linux/virtio_config.h>
#include <linux/gfp.h>
#include <linux/slab.h>
#include <linux/device.h>
#include <linux/pci.h>
#include <linux/cdev.h>
#include <linux/version.h>
#include <linux/mm.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/signal.h>
#include <linux/sched/task.h>
#include <linux/dma-map-ops.h>
#include <linux/rculist.h>
#include <linux/kernel.h>
#include  <linux/virtio_observer_core.h>
#include <linux/virtio_observer_structs.h>

/* The feature bitmap for virtio observer transporter */
// NOTHING TO BE NEGOCIATED AT THIS TIME
#define MAX_SIMULTANEOUS_STREAMS 255
#define STREAM_NAME_SIZE 255
#define BLK_PROBE_QUEUE_NAME "blk_probe_queue"
#define STREAM_QUEUE_NAME "stream_queue"
#define REQUEST_QUEUE_NAME "request_queue"
#define MODULE_NAME "virtio_observer_transporter"
#ifndef KBUILD_MODNAME
#define KBUILD_MODNAME "virtio_observer_transporter"
#endif
#define KBUILD_MODNAME2 "virtio_observer_target"
#define OBSERVER_TRANSPORTER_FILE_NAME "obs_transporter"
#define OBSERVER_TARGET_MEM_FILE_NAME "target_mem"
#define OBSERVER_BLK_PROBE_FILE_NAME "blk_probe"
#define BLK_PROBE_QUEUE_NAME_LEN 32
#define STREAM_QUEUE_NAME_LEN 32
#define REQUEST_QUEUE_NAME_LEN 32
#define VIRTIO_OBSERVER_TRANSPORTER_VQ_MAX 3
#define VIRTIO_OBSERVER_TARGET_VQ_MAX 1
//TODO Move it to the virtio_ids file
#define VIRTIO_ID_OBSERVER_TRANSPORTER 73 /*Virtio vm observer transport*/
#define VIRTIO_ID_OBSERVER_TARGET 74 /*Virtio vm observer transport*/
// Get the current stream description
#define CURRENT_STREAM(sq) ((sq)->stream_desc[(sq)->stream_index])
// Get the current stream index
#define CURRENT_STREAM_INDEX(sq) ((sq)->stream_index)
// Update the current stream index
#define UPDATE_STREAM_INDEX(sq) ((sq)->stream_index = ((sq)->stream_index + 1) % (sq)->total_streams)



enum {
	STREAM_STATUS_CREATED = 0,
	STREAM_STATUS_WAITING = 1,
	STREAM_STATUS_READY = 2,
	STREAM_STATUS_CLOSED = 3,
};

//TODO enhance the error system to get the error message from probe
enum request_status {
	REQUEST_STATUS_OK = 0,
	REQUEST_STATUS_ERROR_LOCATION_NOT_VMM = 1,
	REQUEST_STATUS_ERROR_LOCATION_NOT_VM = 2,
	REQUEST_STATUS_ERROR_FAILURE_FROM_PROBE = 3,
};
/*INTERFACE STRUCTURE*/
struct output_value {
	__u64 payload_address; //where the data will be get from mmap.
	__u32 payload_size; // payload size
};

typedef struct output_value stream_output;
typedef struct output_value request_output;

//IOCTL DEFINITION
#define OBSERVER_TRANSPORTER_IOCTL_MAGIC 'h'
/*Structure definition*/

// Constant definition here


// The stream structure
struct stream {
	char name[STREAM_NAME_SIZE]; // The name of the stream
	__u32 is_time; // This field tells whether it is a time related stream or not
	union {
	__u32 duration; //This is the stream duration in miliseconds
	__s32 reads; //This is the number of reads before stream ending
	};
	__u32 take; //This represents the number of elements to be gathered in one stream listening
	__u32 size; //This is the size of the elements to be gathered
	__u32 status; //This field is used to get the status of the stream : created, ready, closed
	__u32 index; //The index of the stream in the stream queue
};

struct stream_ioctl {
	char name[STREAM_NAME_SIZE]; // The name of the stream
	__u32 is_time; // This field tells whether it is a time related stream or not
	union {
	__u32 duration; //This is the stream duration in miliseconds
	__s32 reads; //This is the number of reads before stream ending
	};
	__u32 take; //This represents the number of elements to be gathered in one stream listening
	__u32 size; //This is the size of the elements to be gathered
	__u32 status; //This field is used to get the status of the stream : created, ready, closed
};

// The request structure
struct request {
	__u32 req_type; // Represents the request type
	__u32 req_id; // This is the request index for single identification
	__u8* phys_addr; // The payload of the request if any
	__u32 payload_size; // The size of the payload. this field is ignored when no payload is specified
	__u64 response_address; // The address of the response buffer
};

// The request structure
struct request_ioctl {
	__u32 req_type; // Represents the request type
	__u32 req_id; // This is the request index for single identification
	__u64 phys_addr; // The payload of the request if any
	__u32 payload_size; // The size of the payload. this field is ignored when no payload is specified
};

// The response structure
struct response {
	__u32 req_type; // Represents the request type
	__u32 req_id; // This is the request index for single identification
	__u8* phys_addr; // The payload of the request if any
	__u32 payload_size; // The size of the payload. this field is ignored when no payload is specified
	__u32 status; // This field is used to get the status of the response : created, ready, closed
};

// The stream request structure describing the stream
struct stream_request {
	struct stream *stream; //stream object containing stream information
	struct request *request; // the request that is sent to the observer backend
	__u32 start_index; // The start index in the page ring element corresponding to this stream in the stream queue
	__u32 end_index; // The end index in the page ring element corresponding to this stream in the stream queue
	__u32 element_size; // The size of the elements in the stream (the object is unknown but we know it's size so we can create an array of the corresponding number of elements of that size)
	__u32 should_end; // This field is used to end the stream processing. It is set to 1 when the stream is done
	__u32 stream_index; // The index of the stream in the stream queue
	ktime_t start_time; // The start time of the stream
};

//create a struct that contains the stream and the request and will be get by ioctl from userspace
struct stream_request_ioctl {
	struct stream_ioctl* stream;
	struct request_ioctl* request;
};

//convert stream_ioctl to stream
#define STREAM_IOCTL_TO_STREAM(stream_ioctl, stream) \
	(stream)->is_time = (stream_ioctl)->is_time; \
	(stream)->duration = (stream_ioctl)->duration; \
	(stream)->reads = (stream_ioctl)->reads; \
	(stream)->take = (stream_ioctl)->take; \
	(stream)->size = (stream_ioctl)->size; \
	(stream)->status = (stream_ioctl)->status; \
	(stream)->index = -1; \
	strcpy((stream)->name, (stream_ioctl)->name);

//convert request_ioctl to request
#define REQUEST_IOCTL_TO_REQUEST(request_ioctl, request) \
	(request)->req_type = (request_ioctl)->req_type; \
	(request)->req_id = (request_ioctl)->req_id; \
	(request)->phys_addr = (__u8 *)(request_ioctl)->phys_addr; \
	(request)->payload_size = (request_ioctl)->payload_size; \
	(request)->response_address = 0; 
//write a function that takes two ktime_t compute the difference and compare to a duration in ms
#define DURATION_ELAPSED(start, end, duration) ktime_to_ms(ktime_sub(end, start)) > duration

struct process_info_observer {
	__u64 addr_init;
	__u64 addr_task;
	__u32 target_pid;
};

/* Generic arguments structure for observer use-cases */
struct observer_use_case_args {
	__u32 use_case_id; /* identifier for the use case */
	__u32 mode;        /* mode flags (e.g., analysis vs activation) */
	__u32 target_pid;  /* optional: PID to target, 0 = none */
	__u32 flags;       /* reserved flags */
};
//IOCTLD
//create OBSERVER_TRANSPORTER_IOCTL_REQUEST that takes a request from userspace as an argument
#define OBSERVER_TRANSPORTER_IOCTL_REQUEST _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 0, struct request_ioctl*)
//create OBSERVER_TRANSPORTER_IOCTL_STREAM that takes a stream and a request from userspace as an argument
#define OBSERVER_TRANSPORTER_IOCTL_START_STREAM _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 1, struct stream_request_ioctl*)
//create an ioctl that will end a stream
#define OBSERVER_TRANSPORTER_IOCTL_END_STREAM _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 2, char*)
//set the stream status
#define OBSERVER_TRANSPORTER_IOCTL_SET_STATUS _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 3, __u32)
// call the dummy probe test
#define OBSERVER_TEST_IOCTL_DUMMY_PROBE _IOR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 100, __u32)
// read the blk probe counter
#define OBSERVER_BLK_IOCTL_FLUSH _IO(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 200)
// pop a virtio request from the blk probe request_queue
#define OBSERVER_BLK_IOCTL_POP_REQUEST _IOR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 201, __u32)
//Get the size of the guest
#define OBSERVER_TARGET_MEM_IOCTL_GET_SIZE _IOR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 4, __u64*)
//Get task_struct information in target kernel
#define OBSERVER_TARGET_MEM_IOCTL_GET_TASK_STRUCT _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 5, struct process_info_observer*)
//Use case: ROOTKIT_RUNQUEUES OBSERVATION
#define OBSERVER_UC_IOCTL_ROOTKIT_RUNQUEUES _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC,6,__u32)
//Use case: ROOTKIT SYSCALL TABLE AND MODULES
#define OBSERVER_UC_IOCTL_ROOTKIT_SYSCALLS_MODULES _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC,7,__u32)
//Use case: SINGULARITY DETECTION
#define OBSERVER_UC_IOCTL_ROOTKIT_SINGULARITY _IOW(OBSERVER_TRANSPORTER_IOCTL_MAGIC,21,struct observer_use_case_args) // IOCTL pour Singularity (structure d'arguments)
//Use case: LIVENESS DETECTION
#define OBSERVER_UC_IOCTL_LIVENESS_DETECTION _IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC,8,__u32)
// Use case : AFINFO
#define OBSERVER_UC_IOCTL_AFINFO                                               \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 19, __u32)
//Use case : Keyboard sniffer
#define OBSERVER_UC_IOCTL_KEYBOARD_SNIFFER                                     \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 10, __u32)
// netfilter hijacking
#define OBSERVER_UC_IOCTL_NETFILTER_HIJACKING                                  \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 11, __u32)
// open file list
#define OBSERVER_UC_IOCTL_OPEN_FILE_LIST                                       \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 12, __u32)
//privilege escalation
#define OBSERVER_UC_IOCTL_PRIVILEGE_ESCALATION                                 \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 13, __u32)
//process list
#define OBSERVER_UC_IOCTL_PROCESS_LIST                                         \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 14, __u32)
//process emmap
#define OBSERVER_UC_IOCTL_PROCESS_MEMMAP                                       \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 15, __u32)
//tty keylogger
#define OBSERVER_UC_IOCTL_TTY_KEYLOGGER                                        \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 16, __u32)
//vfs hook
#define OBSERVER_UC_IOCTL_VFS_HOOK                                             \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 17, __u32)
//Lock only
#define OBSERVER_UC_IOCTL_LOCK_UNLOCK                                          \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 18, __u32)
//Microbench all lock
#define OBSERVER_UC_IOCTL_MICROBENCH                                           \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 9, __u32)

#define OBSERVER_UC_IOCTL_ALLOC_PAGES \
	_IOWR(OBSERVER_TRANSPORTER_IOCTL_MAGIC, 20, __u32)
struct target_memory_region {
	__u64 start;
	__u64 start2;
	__u64 size;
};




struct observer_log_unit {
	__u64 start_addr;
	__u64 size;
	__u64 capacity;
};


//write a test macro to check if the stream is time related
#define IS_TIME_STREAM(stream) ((stream)->is_time)

//write a test macro to test is the stream should end
#define SHOULD_END(stream_request) ((stream_request)->should_end)

struct stream_workqueue {
	struct work_struct work;
	struct workqueue_struct *queue;
	struct stream_queue *sq;
	__u32 stream_index;
};

struct request_workqueue {
	struct work_struct work;
	struct workqueue_struct *queue;
	struct virtqueue* vq;
	//TODO add data here if needed maybe entries of rings
	__u32 index;
};

/* internal representation of a blk_probe queue */
struct blk_probe_queue {
	//virtuqueue associated with this request queue
	struct virtqueue *vq;
	//scatterlist for the request queue it will be used to store the request to be sent directly out, in
	struct scatterlist sg[2];
	//name of the queue
	char name[BLK_PROBE_QUEUE_NAME_LEN];
	//synchronize queue accesses
	struct mutex mutex;
};
/* Internal representation of a stream virtqueue */
struct stream_queue {
	/* Virtqueue associated with this receive_queue */
	struct virtqueue *vq;

	/* Stream data are stored here. each index corresponds to the stream. 
	Data are stored in result frrom index zero this address is exposed via mmap and the address to access is returned to the ioctl that has started the stream */
	char* pages_ring[MAX_SIMULTANEOUS_STREAMS];

	//total number of streams to be used
	__u32 total_streams;
	/*Current stream index. This will only go forward to emulate a ring buffer. */
	__s32 stream_index;

	/* All stream requests start from a descriptor containing the request. 
		Then the descriptors that shall contain data */
	struct scatterlist* sg[MAX_SIMULTANEOUS_STREAMS];

	/*an array of requests for all the running streams */
	struct stream_request* stream_desc[MAX_SIMULTANEOUS_STREAMS];
	//workqueues for the stream queue
	struct stream_workqueue wq[MAX_SIMULTANEOUS_STREAMS];
	/*the variable used to signal that we can poll data from userspace i need each stream to have its own can_poll bit */
	__u8 can_poll[MAX_SIMULTANEOUS_STREAMS];
	/*synchronize stream queue accesses*/
	struct mutex mutex;
	/* Name of this stream queue */
	char name[STREAM_QUEUE_NAME_LEN];


	/* The number of streams that are currently being processed */
	__u32 nb_streams;
};
//internal representation of a request queue
struct request_queue {
	//virtuqueue associated with this request queue
	struct virtqueue *vq;
	//scatterlist for the request queue it will be used to store the request to be sent directly out, in
	struct scatterlist sg[2];
	//name of the queue
	char name[REQUEST_QUEUE_NAME_LEN];
	//page of the request queue to get the result. this contains the buffer for the response
	__u8* payload;
	//synchronize request queue accesses
	struct mutex mutex;
};

//function to initialize the request queue
void request_queue_init(struct request_queue *rq, struct virtqueue *vq, char *name);

//function to destroy the request queue
void request_queue_destroy(struct request_queue *rq);

//function to initialize the blk_probe queue
void blk_probe_queue_init(struct blk_probe_queue *bq, struct virtqueue *vq, char *name);

//function to destroy the blk_probe queue
void blk_probe_queue_destroy(struct blk_probe_queue *bq);

//init the stream queue mutex
#define STREAM_QUEUE_MUTEX_INIT(sq) mutex_init(&((sq)->mutex))
//lock the stream queue
#define STREAM_QUEUE_LOCK(sq) mutex_lock(&((sq)->mutex))
//unlock the stream queue
#define STREAM_QUEUE_UNLOCK(sq) mutex_unlock(&((sq)->mutex))
/// destroy mutex
#define STREAM_QUEUE_MUTEX_DESTROY(sq) mutex_destroy(&((sq)->mutex))

//init the request queue mutex
#define REQUEST_QUEUE_MUTEX_INIT(rq) mutex_init(&((rq)->mutex))
//lock the request queue
#define REQUEST_QUEUE_LOCK(rq) mutex_lock(&((rq)->mutex))
//unlock the request queue
#define REQUEST_QUEUE_UNLOCK(rq) mutex_unlock(&((rq)->mutex))

//increment the number of streams running
#define INCREMENT_NB_STREAMS(sq) ((sq)->nb_streams++)
//decrement the number of streams running
#define DECREMENT_NB_STREAMS(sq) ((sq)->nb_streams--)
//get the number of streams running
#define GET_NB_STREAMS(sq) ((sq)->nb_streams)

//function to initialize the stream queue
void stream_queue_init(struct stream_queue *sq, struct virtqueue *vq, char *name);
//function to destroy the stream queue
void stream_queue_destroy(struct stream_queue *sq);
//function to add a stream to the stream queue
__s32 stream_queue_add_stream(struct stream_queue *sq, struct stream *stream, struct request *request);

//function to start a stream
void stream_queue_start_stream(struct stream_queue *sq, __u32 stream_index);
//function to end a stream and decrease the number of streams running
void stream_queue_end_stream(struct stream_queue *sq, __u32 stream_index);
//refill the stream 
void stream_queue_refill_stream(struct stream_queue *sq, __u32 stream_index,__u32 read_offset);


/*
 * This is the control structure for tasks blocked on mutex,
 * which resides on the blocked task's kernel stack:
 */
/* struct mutex_waiter {
	struct list_head	list;
	struct task_struct	*task;
	struct ww_acquire_ctx	*ww_ctx;
#ifdef CONFIG_DEBUG_MUTEXES
	void			*magic;
#endif
};

struct mutex {
	atomic_long_t		owner;
	spinlock_t		wait_lock;
#ifdef CONFIG_MUTEX_SPIN_ON_OWNER
	struct optimistic_spin_queue osq;
#endif
	struct list_head	wait_list;
#ifdef CONFIG_DEBUG_MUTEXES
	void			*magic;
#endif
#ifdef CONFIG_DEBUG_LOCK_ALLOC
	struct lockdep_map	dep_map;
#endif
}; */
/* End of linux mutex structures */


// Dom0 things
struct Dom0_ring{
  volatile u64 buffer[128]; //pid is u32
  volatile u8 r;
  volatile u8 w;
};

struct Dom0_page_ring{
	union{
		struct{
			struct Dom0_ring request;
			struct Dom0_ring answer;
			u64 test_bit;
		};
		u8 page[PAGE_SIZE];
	};
};
u64 dom0_server_find_PID_init(struct virtio_obs_transporter* vo,
  rwlock_t **target_tasklock,
  struct qnode **qnode0);

void dom0_client(void * start_addr);
void dom0_server(struct virtio_obs_transporter* vo,void * start_addr);

#endif /* _LINUX_VIRTIO_OBSERVER_TRANSPORTER_H */
