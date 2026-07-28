#ifndef _LINUX_VIRTIO_OBSERVER_CORE_H
#define _LINUX_VIRTIO_OBSERVER_CORE_H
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
#include "linux/semaphore.h"
#include <linux/types.h>
#include <linux/list.h>
#include <linux/rculist.h>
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



/*defines related to the observer configuration probe*/
#define REQUEST_LOCATION_VMM 0x10000
#define OBSCONF_PROBE 0x0
#define DUMMY_PROBE 0x1
#define BLK_PROBE 0x2
#define PROBE_TYPE_SHIFT 8
#define OBS_CONF_REQ_TYPE 0x1
#define TARGET_MEM_TYPE 0x2
#define REQ_SYMBOLS_TYPE 0x3
#define REQ_LOG_TERMINAL 0x41
#define REQ_LOG_EXTERNAL 0x42
#define REQ_TARGET_REBOOT 0x5
#define REQ_VMM_ALLOWED_FUNCTION 0x6
#define DUMMY_GET_DUMMY_CONTENT 0x3
#define BLK_FLUSH 0x3
#define BLK_POP_REQ_QUEUE 0x4
#define REQ_SETUP_SECOND_EPT REQUEST_LOCATION_VMM | (OBSCONF_PROBE << PROBE_TYPE_SHIFT) | OBS_CONF_REQ_TYPE
#define REQ_SETUP_TARGET_MEM REQUEST_LOCATION_VMM | (OBSCONF_PROBE << PROBE_TYPE_SHIFT) | TARGET_MEM_TYPE
#define REQUEST_SYMBOL_TABLE REQUEST_LOCATION_VMM | (OBSCONF_PROBE << PROBE_TYPE_SHIFT) | REQ_SYMBOLS_TYPE
#define REQUEST_LOG_IN_VMM_TERMINAL REQUEST_LOCATION_VMM | (OBSCONF_PROBE << PROBE_TYPE_SHIFT) | REQ_LOG_TERMINAL
#define REQUEST_LOG_TO_EXTERNAL_DESTINATION REQUEST_LOCATION_VMM | (OBSCONF_PROBE << PROBE_TYPE_SHIFT) | REQ_LOG_EXTERNAL
#define REQUEST_ALLOWED_FUNCTION REQUEST_LOCATION_VMM | (OBSCONF_PROBE << PROBE_TYPE_SHIFT) | REQ_VMM_ALLOWED_FUNCTION
#define REQUEST_TARGET_REBOOT REQUEST_LOCATION_VMM | (OBSCONF_PROBE << PROBE_TYPE_SHIFT) | REQ_TARGET_REBOOT
#define REQUEST_GET_DUMMY_CONTENT                                              \
	REQUEST_LOCATION_VMM | (DUMMY_PROBE << PROBE_TYPE_SHIFT) |             \
		DUMMY_GET_DUMMY_CONTENT
#define REQUEST_POP_BLK_REQ_QUEUE                                              \
	REQUEST_LOCATION_VMM | (BLK_PROBE << PROBE_TYPE_SHIFT) |               \
		BLK_POP_REQ_QUEUE
#define REQUEST_FLUSH_BLK REQUEST_LOCATION_VMM | (BLK_PROBE << PROBE_TYPE_SHIFT) | BLK_FLUSH
//sglist out
#define SG_OUT 0
//sglist in
#define SG_IN 1

typedef struct target_region {
	__u64 target_start; //Physical start address in target
	__u64 target_end; //Physical end address in target
	__u64 size; //Size of the target region
	__u64 phys_start; //Physical start address in observer
	__u64 phys_end; //Physical end address in observer
	__u64 start; // Virtual start in observer
	__u64 end; //Virtual end in observer
	struct list_head list; //list of target regions
} target_region_t;
/* Circular buffer max len */
#define BLK_PROBE_QUEUE_LEN 10

/* use this macro to increase head or tail */
#define BLK_PROBE_CIRCBUF_INC(x) x = (x + 1) % BLK_PROBE_QUEUE_LEN

/* Circular buffer of ready virtio_buf */
struct blk_probe_circbuf {
  char* buf[BLK_PROBE_QUEUE_LEN];
  size_t head;
  size_t tail;
  struct mutex head_lock;
  // atomic_t tail_lock; -- not needed because we append to the circbuf during the lock of the virtqueue
  struct semaphore len; // used to block until there is a virtio buffer to read
  size_t head_read_offset; // offset to continue to read the head
};

struct virtio_obs_transporter {
	//base virtio device
	struct virtio_device *vdev;

	//blk_probe queue
	struct blk_probe_queue *blk_probe_queue;
	//stream queue
	struct stream_queue *stream_queue;
	//request queue
	struct request_queue *request_queue;

	/* Synchronize access/update to this struct elements*/
	struct mutex transporter_lock;
	//character device associated to this device
	struct cdev cdev;
	//device
	struct device dev;

	// character device to read blk_probe stream
	struct cdev blk_probe_cdev;
	// device to read blk_probe stream
	struct device blk_probe_dev;
	// access control : make sure only one process open the file
	atomic_t blk_probe_lock;
	// circular buffer of ready virtio_buf
	struct blk_probe_circbuf blk_probe_buf;
	// waitqueue for the poll function
	struct wait_queue_head blk_probe_waitqueue;

	//cdev for target memory
	struct cdev target_mem_cdev;
	//device for target memory
	struct device target_mem_dev;
	//target_mem start_page
	struct page *target_mem_start_page;
	//target physical start address
	__u64 target_mem_start_addr;
	//target guard page one 
	__u64 target_mem_guard_page_one;
	//target guard page two
	__u64 target_mem_guard_page_two;
	//target guard page three
	__u64 target_mem_guard_page_three;
	//target memory regions
	struct list_head target_mem_regions_list; 
	//access to target memory regions list
	__u32 access_target_mem;
	//target_mem size
	unsigned long target_mem_size;
	//queue for events in userspace
	wait_queue_head_t event_queue;
	//queue for event waiting status
	wait_queue_head_t status_queue;

	/* Security */
	// allowed function
	char* allowed_func;
	// memory region allocated
	size_t arr_size;
	// allowed symbol
};

extern void* code_origp;
extern struct ring_buffer* rbuffer_data;
extern void* data_origp;
extern struct ring_buffer* rbuffer_code;
extern char* symbol_names;
extern __u64 nb_symbols;

extern struct symbol_entry* symbol_table;
extern struct mm_struct* target_init_mm;
extern struct qnode *target_qnodes;
extern __u64 target_qnodes_tgva;
extern unsigned long target_vmemmap_base;
extern unsigned long *target_per_cpu_offset;
extern char* target_mem_regions;
extern int dom0_nb_client;
extern int dom0_role;

struct funcwhitelist{
	__u64 addr;
	__u64 size;
};

struct symbol_sizes {
	__u64 symbol_names_size;
	__u64 symbol_table_size;
};

struct symbol_addrs {
	__u64 symbol_names_addr;
	__u64 symbol_table_addr;
};

//The target symbol table entry
struct symbol_entry {
	__u32 name_offset; // offset name of the symbol
	__u64 st_address; //address of the symbol
	__u64 st_size; // size of the symbol
	__u8  st_type; // type of the symbol
};

//consts for address translation

#define TARGET_MODULES_VADDR 0xffffffffa0000000UL
#define TARGET_MODULES_END 0xfffffffffeffffffUL
#define TARGET_VMALLOC_START 0xffffc90000000000UL
#define TARGET_VMALLOC_END 0xffffe8ffffffffffUL


//For Mutexes
/* Linux mutex structures */
#define MUTEX_FLAG_WAITERS	0x01
#define MUTEX_FLAG_HANDOFF	0x02
#define MUTEX_FLAG_PICKUP	0x04

#define MUTEX_FLAGS		0x07
#define _RET_IP_		(unsigned long)__builtin_return_address(0)
#endif /* _LINUX_VIRTIO_OBSERVER_TRANSPORTER_H */
