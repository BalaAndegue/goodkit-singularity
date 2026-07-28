#ifndef _LINUX_VIRTIO_OBSERVER_TARGET_H
#define _LINUX_VIRTIO_OBSERVER_TARGET_H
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

/* The feature bitmap for virtio observer transporter */
// NOTHING TO BE NEGOCIATED AT THIS TIME
#define MAX_SIMULTANEOUS_STREAMS 255
#define STREAM_NAME_SIZE 255
#define STREAM_QUEUE_NAME "stream_queue"
#define REQUEST_QUEUE_NAME "request_queue"
#define MODULE_NAME "virtio_observer_transporter"
//#define KBUILD_MODNAME "virtio_observer_transporter"
#define KBUILD_MODNAME2 "virtio_observer_target"
#define OBSERVER_TARGET_FILE_NAME "obs_target"
#define STREAM_QUEUE_NAME_LEN 32
#define REQUEST_QUEUE_NAME_LEN 32
#define VIRTIO_OBSERVER_TRANSPORTER_VQ_MAX 2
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
//sglist out
#define SG_OUT 0
//sglist in
#define SG_IN 1

/*defines related to the observer configuration probe*/
#define REQUEST_LOCATION_VMM 0x10000
#define OBSCONF_PROBE 0x0
#define PROBE_TYPE_SHIFT 8
#define OBS_CONF_REQ_TYPE 0x1
#define REQ_SETUP_SECOND_EPT REQUEST_LOCATION_VMM | (OBSCONF_PROBE << PROBE_TYPE_SHIFT) | OBS_CONF_REQ_TYPE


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

struct process_info {
	__u64 virt_addr_init;
	__u64 phys_addr_init;
	__u64 virt_addr_task;
	__u64 phys_addr_task;
	__u32 target_pid;
};

//IOCTL DEFINITION
#define OBSERVER_TARGET_IOCTL_MAGIC 'g'

#define REQ_SEND_PROCESS_INFO          1
#define REQ_NOTIFY_RING_BUFFERS        2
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

//IOCTLD

#define OBSERVER_TARGET_IOCTL_WATCH_PID _IOWR(OBSERVER_TARGET_IOCTL_MAGIC,4, __u32)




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

//init the stream queue mutex
#define STREAM_QUEUE_MUTEX_INIT(sq) mutex_init(&((sq)->mutex))
//lock the stream queue
#define STREAM_QUEUE_LOCK(sq) mutex_lock(&((sq)->mutex))
//unlock the stream queue
#define STREAM_QUEUE_UNLOCK(sq) mutex_unlock(&((sq)->mutex))
/// destroy mutex
#define STREAM_QUEUE_MUTEX_DESTROY(sq) mutex_destroy(&((sq)->mutex))

//init the request queue mutex
#define REQUEST_QUEUE_MUTEX_INIT(rq) mutex_init(&((rq)->target_lock))
//lock the request queue
#define REQUEST_QUEUE_LOCK(rq) mutex_lock(&((rq)->target_lock))
//unlock the request queue
#define REQUEST_QUEUE_UNLOCK(rq) mutex_unlock(&((rq)->target_lock))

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


/*GESTION DE BITMAP*/

#include <linux/types.h>
#include <linux/bitops.h>


typedef unsigned long word_t;
enum { BITS_PER_WORD = sizeof(word_t) * 8 };

#define WORD_OFFSET(b) ((b) / BITS_PER_WORD)
#define BIT_OFFSET(b)  ((b) % BITS_PER_WORD)

static inline void rset_bit_target(word_t *words, int n) {
    set_bit(BIT_OFFSET(n), words + WORD_OFFSET(n));
}

static inline void rclear_bit_target(word_t *words, int n) {
    clear_bit(BIT_OFFSET(n), words + WORD_OFFSET(n));
}

static inline int rget_bit_target(word_t *words, int n) {
    return test_bit(BIT_OFFSET(n), words + WORD_OFFSET(n));
}


//Structure that refers to a data stored in an observer ring buffer. data are always start at a  page offset

#define MAX_DATA_IN_RING_BUFFER 128
struct ring_entry {
	__u64 spage; //The starting page of the data refered by this entry.
	__u64 epage; //The ending page of the data referred by this entry. 
	__u64 size; //The size of the data referred by this entry.
};
typedef struct ring_entry rentry;

//structure to represent a ring buffer
struct ring_buffer {
	__u64 start; //represent the start of the buffer. Start == end means that the list is empty. Also, end +1 = start means that the ring is full.
	__u64 end; //the end of the buffer. Start == end means that the list is empty. Also, end +1 = start means that the ring is full.
	struct ring_entry entries[MAX_DATA_IN_RING_BUFFER]; //List of entries in ring buffer
	word_t bitmap[MAX_DATA_IN_RING_BUFFER/(sizeof(word_t)*8)];// Bitmap containing the number of pages to be accessed
	__u8 padding[984]; //The padding to ensure a 1 page fitting of the first part of the struct. the lenght epends on the max data in ring buffer.
	__u8* data; //pages that shall contain data
};

struct rbuffer_addr {
	__u64 ring_struct_addr; //Address of the ring buffer
	__u64 data_array_addr; //Starting address of the data array
	__u64 nb_data_pages; // The number of data pages
};

//TODO add _target at the name of these functions and in target.c and then compile 
//And then send the hypercall in build_ept function
//Test whether or not there are new data in the ring
int is_new_ring_data_target(struct ring_buffer* ring);
int is_buffer_full_target(struct ring_buffer*ring);
// This writes in the bitmap that a given page has been used for data
int get_space_in_bitmap_target(struct ring_buffer*ring, struct ring_entry* entry, __u32 size);
// Build an entry struct of the ring 
int build_ring_entry_target(struct ring_buffer*entry);
// Write data in the ring buffer
int rbuffer_write_target(struct ring_buffer* ring, void* data, __u32 size);
// Read data from the ring buffer
int rbuffer_read_target(struct ring_buffer* ring, void* data, __u32* size);
// Reset entry in bitmap to specify that the space is free again. 
int reset_entry_in_bitmap_target(struct ring_buffer* ring, struct ring_entry* entry);
// Initialize ring buffer.
int init_ring_buffer_target(struct ring_buffer** ring/* , void** orig */);
// Destroy the ring buffer.
int destroy_ring_buffer_target(struct ring_buffer*ring, void* orig);


//DIAMORPHINE
struct linux_dirent {
        unsigned long   d_ino;
        unsigned long   d_off;
        unsigned short  d_reclen;
        char            d_name[1];
};

#define MAGIC_PREFIX "diamorphine_secret"

#define PF_INVISIBLE 0x10000000

#ifndef MODULE_NAME
#define MODULE_NAME "diamorphine"
#endif

enum {
	SIGINVIS = 31,
	SIGSUPER = 64,
	SIGMODINVIS = 63,
};

#ifndef IS_ENABLED
#define IS_ENABLED(option) \
(defined(__enabled_ ## option) || defined(__enabled_ ## option ## _MODULE))
#endif

#define KPROBE_LOOKUP 1
#include <linux/kprobes.h>
static struct kprobe kp = {
	    .symbol_name = "kallsyms_lookup_name"
};



//END 
#endif /* _LINUX_VIRTIO_OBSERVER_TARGET_H */
