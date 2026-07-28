// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Virtio balloon implementation, inspired by Dor Laor and Marcelo
 * Tosatti's implementations.
 *
 *  Copyright 2008 Rusty Russell IBM Corporation
 */

#include "asm-generic/fcntl.h"
#include "asm/page_types.h"
#include "linux/io.h"
#include "linux/printk.h"
#include "linux/semaphore.h"
#include "linux/stddef.h"
#include <linux/virtio.h>
#include <linux/virtio_observer_transporter.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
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
#include <linux/module.h>
#include <linux/seq_file.h>
#include <linux/proc_fs.h>
#include <asm/qspinlock.h>
#include <asm/mcs_spinlock.h>
#include "../../fs/proc/internal.h"
#include <linux/delay.h>
//#include "../../kernel/sched/sched.h"
#include <linux/virtio_observer_uc_rootkit_rq.h>
#include <linux/virtio_observer_uc_rootkit_m.h>
#include <linux/virtio_observer_uc_rootkit_singularity.h> // by bala : header du use case Singularity
#include <linux/virtio_observer_uc_liveness_detection.h>
#include <linux/virtio_observer_uc_afinfo_operation.h>
#include <linux/virtio_observer_uc_netfilter_hijacking.h>
#include <linux/virtio_observer_uc_keyboard_sniffer.h>
#include <linux/virtio_observer_uc_open_file_list.h>
#include <linux/virtio_observer_uc_privilege_escalation.h>
#include <linux/virtio_observer_uc_process_list.h>
#include <linux/virtio_observer_uc_process_memmap.h>
#include <linux/virtio_observer_uc_tty_keylogger.h>
#include <linux/virtio_observer_uc_vfs_hook.h>
#include <linux/virtio_observer_uc_lock_unlock.h>
#include <linux/virtio_observer_uc_microbench.h>
#include <linux/virtio_observer_uc_vmalloc.h>
#include <linux/moduleparam.h>
#include <linux/minmax.h>
#define BLK_PROBE_BUFFER_LEN 65536
#define MAX_BLK_BUFFERS 20

enum virtio_obs_transporter_vq {
	VIRTIO_OBS_TRANSPORTER_VQ_REQUEST,
	VIRTIO_OBS_TRANSPORTER_VQ_STREAM,
	VIRTIO_OBS_TRANSPORTER_VQ_BLK_PROBE,
};
void* data_origp;
void* code_origp;
struct ring_buffer* rbuffer_data;
struct ring_buffer* rbuffer_code;
char* symbol_names;
__u64 nb_symbols;

struct symbol_entry* symbol_table;

/*
 * MAX_PAGE_ORDER is 10 on this kernel (4 MiB max contiguous __get_free_pages).
 * The full kallsyms dump needs ~2.7 MiB + ~4.8 MiB, so order-11 alloc WARN+fails.
 * BSS in the kernel image is physically contiguous in the guest, so virt_to_phys
 * works and Firecracker can write the tables into these backings.
 */
#define OBS_SYM_NAMES_BACKING_SZ	(4u * 1024u * 1024u)
#define OBS_SYM_TABLE_BACKING_SZ	(8u * 1024u * 1024u)
static char obs_sym_names_backing[OBS_SYM_NAMES_BACKING_SZ] __aligned(PAGE_SIZE);
static u8 obs_sym_table_backing[OBS_SYM_TABLE_BACKING_SZ] __aligned(PAGE_SIZE);
struct mm_struct* target_init_mm;
struct qnode *target_qnodes;
__u64 target_qnodes_tgva;		/* per-cpu base TGVA of qnodes symbol (before per_cpu_offset) */
unsigned long target_vmemmap_base;
unsigned long *target_per_cpu_offset;

/* PV spinlock hash table pointers (resolved from target kallsyms) */
void *target_pv_lock_hash;		/* translated pointer to target's pv_lock_hash */
unsigned int target_pv_lock_hash_bits;	/* copy of target's pv_lock_hash_bits value */
__u64 target_pv_lock_hash_tgva;	/* target virtual address of pv_lock_hash pointer */

char* target_mem_regions;
module_param(target_mem_regions, charp, 0644);


/// DOM0 ///
//need enum
int dom0_nb_client=0;
int dom0_role=0;
module_param(dom0_role, int, 0644); //POC shitty test need own module  
module_param(dom0_nb_client, int, 0644); //POC shitty test need own module  
//structure representing the observer transporter device

static const struct virtio_device_id id_table[] = {
	{ VIRTIO_ID_OBSERVER_TRANSPORTER, VIRTIO_DEV_ANY_ID },
	{ 0 },
};

static void set_can_poll_continue(struct virtio_obs_transporter *vo,
				  __u32 index)
{
    STREAM_QUEUE_LOCK(vo->stream_queue);
    // Then turn it back to one for new event
    vo->stream_queue->can_poll[index] = 1;
    STREAM_QUEUE_UNLOCK(vo->stream_queue);
	wake_up_interruptible(&vo->event_queue);
	wait_event_interruptible(vo->status_queue, ((struct stream*)vo->stream_queue->pages_ring[index])->status == STREAM_STATUS_WAITING);
}

static void set_can_poll_last(struct virtio_obs_transporter *vo, __u32 index)
{
    STREAM_QUEUE_LOCK(vo->stream_queue);
    // Then turn it back to one for new event
    vo->stream_queue->can_poll[index] = 1;
    
    STREAM_QUEUE_UNLOCK(vo->stream_queue);
	wake_up_interruptible(&vo->event_queue);
}

static void virtio_obs_transporter_cb_request(struct virtqueue *vq)
{
	struct virtio_obs_transporter *vo = vq->vdev->priv;
	struct request_queue* rq = vo->request_queue;
	REQUEST_QUEUE_UNLOCK(rq);
	//process request result here
}

/* Give a new buffer to the blk_probe to write on */
static void refill_blk_probe_vq(struct blk_probe_queue *bq) {
  char* newbuf;
    if ((newbuf = kzalloc(sizeof(char) * BLK_PROBE_BUFFER_LEN, GFP_KERNEL)) != NULL) {
      sg_init_one(&bq->sg[SG_IN], newbuf, sizeof(char) * BLK_PROBE_BUFFER_LEN);
      REQUEST_QUEUE_LOCK(bq);
      virtqueue_add_inbuf(bq->vq, &bq->sg[SG_IN], 1, newbuf, GFP_KERNEL);
      virtqueue_kick(bq->vq);
      REQUEST_QUEUE_UNLOCK(bq);
  }
}

/* Callback for the blk_probe queue - this mean the hypervisor finished
 * to write data to buffer and we need to read this data and give it a new buffer */
static void virtio_obs_transporter_cb_blk_probe(struct virtqueue *vq)
{
  struct virtio_obs_transporter *vo = vq->vdev->priv;
  struct blk_probe_queue* bq = vo->blk_probe_queue;
  int len;
  char* buf;
  // char* newbuf;

  // printk(KERN_CRIT "[BLK_PROBE_QUEUE] cb_blk_probe called !!!\n");

  REQUEST_QUEUE_LOCK(bq);
  while ((buf = virtqueue_get_buf(bq->vq, &len)) != NULL) {
    // printk(KERN_CRIT "[BLK_PROBE_QUEUE] received one buffer to read | buf len = %d\n", len);

    /* test if there is usefull data */
    if (*((u32*) buf) > sizeof(u32)) {
      /* append to the blk_probe circbuf. It's secure because the request queue
       * is still locked so only one process can append to the circbuf */
      vo->blk_probe_buf.buf[vo->blk_probe_buf.tail] = buf;
      BLK_PROBE_CIRCBUF_INC(vo->blk_probe_buf.tail);
      up(&vo->blk_probe_buf.len); // increase size to signal the new available buffer for reading
      wake_up(&vo->blk_probe_waitqueue); // wake up the poll function

      // printk(KERN_CRIT "[BLK_PROBE] one buffer has been added to read\n");
    } else {
      /* the buffer has no payload, we prefer to send it back immediatly */
      sg_init_one(&bq->sg[SG_IN], buf, sizeof(char) * BLK_PROBE_BUFFER_LEN);
      virtqueue_add_inbuf(bq->vq, &bq->sg[SG_IN], 1, buf, GFP_KERNEL);
      virtqueue_kick(bq->vq);
    }
  }
  REQUEST_QUEUE_UNLOCK(bq);
}

static int obs_blk_probe_open(struct inode* inode, struct file* filp) {
  struct virtio_obs_transporter *vo;

  filp->private_data = container_of(inode->i_cdev, struct virtio_obs_transporter, blk_probe_cdev);

  if(!filp->private_data) {
    return -ENOMEM;
  } 

  vo = (struct virtio_obs_transporter*) filp->private_data;

  // make a lock to prevent two process to open the file simultaneously
  if (atomic_cmpxchg(&vo->blk_probe_lock, 0, 1) == 1) {
    // 1 means that the file is open by another process yet, fail with EBUSY
    return -EBUSY;
  }

  return 0;
}

static ssize_t obs_blk_probe_read(struct file *filp, char __user *user_buffer, size_t size, loff_t *offset) {
  struct virtio_obs_transporter *vo;
  struct blk_probe_queue* bq;
  int copied;
  char* buf;
  u32 buf_data_len;
  loff_t off;
  size_t* head_read_offset;
  int ret;

  vo = filp->private_data;
  bq = vo->blk_probe_queue;

  //...
  if (copy_from_user(&off, offset, sizeof(off)))
	  return -EFAULT;

  if (filp->f_flags & O_NONBLOCK) {
    ret = down_trylock(&vo->blk_probe_buf.len);
  } else {
    ret = down_interruptible(&vo->blk_probe_buf.len);
  }

  if (ret == 0) {

    mutex_lock(&vo->blk_probe_buf.head_lock);
    buf = vo->blk_probe_buf.buf[vo->blk_probe_buf.head];
    buf_data_len = *((u32*) buf);
    head_read_offset = &vo->blk_probe_buf.head_read_offset;

    if (buf_data_len - *head_read_offset >= off) {
      copied = MIN(buf_data_len - *head_read_offset - off, size) - copy_to_user(user_buffer, buf + *head_read_offset + off, MIN(buf_data_len - *head_read_offset - off, size));
      *head_read_offset += copied;
      // printk(KERN_CRIT "head_read_offset = %lu | off = %Ld\n", *head_read_offset, off);
    } else {
      copied = 0;
    }

    // if the buffer has been fully consumed, increase the head
    if (buf_data_len <= *head_read_offset) {
      BLK_PROBE_CIRCBUF_INC(vo->blk_probe_buf.head);
      *head_read_offset = sizeof(u32); // first bytes of the buffer are used to store the buffer length, they must be ignored

      // printk(KERN_CRIT "buf_data_len: %d\n", buf_data_len);

      // if the buffer has been fully consumed, send it back to the probe
      REQUEST_QUEUE_LOCK(bq);
      sg_init_one(&bq->sg[SG_IN], buf, sizeof(char) * BLK_PROBE_BUFFER_LEN);
      virtqueue_add_inbuf(bq->vq, &bq->sg[SG_IN], 1, buf, GFP_KERNEL);
      virtqueue_kick(bq->vq);
      REQUEST_QUEUE_UNLOCK(bq);
    } else {
      // buffer has not been fully consume, so raise len to previous value
      up(&vo->blk_probe_buf.len);
      wake_up(&vo->blk_probe_waitqueue); // wake up the poll function
    }

    mutex_unlock(&vo->blk_probe_buf.head_lock);
    return copied;

  } else if (filp->f_flags & O_NONBLOCK) {
    return -EWOULDBLOCK;
  } else {
    return ret;
  }
}

static int obs_blk_probe_release(struct inode* inode, struct file* filp) {
  struct virtio_obs_transporter* vo= filp->private_data;

  // release the lock
  atomic_set(&vo->blk_probe_lock, 0);

  return 0;
}

static unsigned int obs_blk_probe_poll(struct file *filp, struct poll_table_struct *wait) {
  struct virtio_obs_transporter* vo= filp->private_data;
  __poll_t mask = 0;

  poll_wait(filp, &vo->blk_probe_waitqueue, wait);

  if( ! down_trylock(&vo->blk_probe_buf.len) )
  {
    up(&vo->blk_probe_buf.len);
    mask |= ( POLLIN | POLLRDNORM );
  }

  return mask;
}

static struct file_operations obs_blk_probe_fops = {
  .owner = THIS_MODULE,
  .open = obs_blk_probe_open,
  .read = obs_blk_probe_read,
  .release = obs_blk_probe_release,
  .poll = obs_blk_probe_poll,
};

static int transporter_create_blk_probe_device(struct virtio_obs_transporter *vo) {

  int ret;

  /* initialize the circbuf */
  vo->blk_probe_buf.head = 0;
  vo->blk_probe_buf.tail = 0;
  sema_init(&vo->blk_probe_buf.len, 0);
  mutex_init(&vo->blk_probe_buf.head_lock);
  init_waitqueue_head(&vo->blk_probe_waitqueue);
  vo->blk_probe_buf.head_read_offset = sizeof(u32); // first bytes of the buffer are used to store the buffer length, they must be ignored

  /* initialize the lock of the blk_probe file */
  atomic_set(&vo->blk_probe_lock, 0);

  ret = alloc_chrdev_region(&vo->blk_probe_dev.devt,0,1,OBSERVER_BLK_PROBE_FILE_NAME);
  if(ret)
    return ret;
  if(!vo)
    return -ENOMEM;

  cdev_init(&vo->blk_probe_cdev,&obs_blk_probe_fops);
  vo->blk_probe_cdev.owner = THIS_MODULE;
  device_initialize(&vo->blk_probe_dev);
  dev_set_drvdata(&vo->blk_probe_dev,vo);
  dev_set_name(&vo->blk_probe_dev,OBSERVER_BLK_PROBE_FILE_NAME);

  ret = cdev_add(&vo->blk_probe_cdev,vo->blk_probe_dev.devt,1);
  if(ret)
    goto free_buffers;
  ret = device_add(&vo->blk_probe_dev);
  if(ret)
    goto free_cdev;
  return 0;

free_buffers:
  printk(KERN_CRIT "Error initializing blk_probe observer device");
free_cdev:
	cdev_del(&vo->blk_probe_cdev);
	put_device(&vo->blk_probe_dev);
	unregister_chrdev_region(vo->blk_probe_dev.devt, 1);
	return ret;
}

static void stream_processing(struct virtio_obs_transporter *vo,
			      __u32 stream_index, struct stream_queue *sq)
{
	if (sq->stream_desc[stream_index]->should_end) {
		stream_queue_end_stream(sq, stream_index);
		return;
	}

	//Check the nature of the stream time or take
	if (sq->stream_desc[stream_index]->stream->is_time) {
		//process time stream result here
		//check if the duration of the stream is set and different from zero
		if (sq->stream_desc[stream_index]->stream->duration > 0) {
			//check if the stream has been running for the duration
			if (DURATION_ELAPSED(
				    sq->stream_desc[stream_index]->start_time,
				    ktime_get(),
				    sq->stream_desc[stream_index]
					    ->stream->duration)) {
				//mark should end
				sq->stream_desc[stream_index]->should_end = 1;
				stream_queue_end_stream(sq, stream_index);
				return;
			}
		}
	} else {
		//check if the reads is different from -1 because -1 means that we continue
		if (sq->stream_desc[stream_index]->stream->reads != -1) {
			//check if the reads is different from zero
			if (sq->stream_desc[stream_index]->stream->reads > 0) {
				//decrement the reads
				sq->stream_desc[stream_index]->stream->reads--;
				//check if the reads is zero
				if (sq->stream_desc[stream_index]
					    ->stream->reads == 0) {
					//mark should end
					sq->stream_desc[stream_index]
						->should_end = 1;
					stream_queue_end_stream(sq,
								stream_index);
					return;
				}
			} else {
				//mark should end
				sq->stream_desc[stream_index]->should_end = 1;
				stream_queue_end_stream(sq, stream_index);
				return;
			}
		}
	}
	STREAM_QUEUE_LOCK(sq);
	((struct stream *)sq->pages_ring[stream_index])->status =
		STREAM_STATUS_READY;
	(sq->stream_desc[stream_index])->stream->status = STREAM_STATUS_READY;
	STREAM_QUEUE_UNLOCK(sq);

	//signal the event queue becase data is ready
	set_can_poll_continue(vo, stream_index);
	//TODO we should handle the modulo PAGE_SIZE somehow in the future
	stream_queue_refill_stream(
		sq, stream_index,
		sq->stream_desc[stream_index]->stream->size *
			sq->stream_desc[stream_index]->stream->take);
}

static void stream_worker(struct work_struct *wstruct)
{
	struct stream_workqueue *swork =
		container_of(wstruct, struct stream_workqueue, work);
	struct virtio_obs_transporter *vo = swork->sq->vq->vdev->priv;
	stream_processing(vo, swork->stream_index, swork->sq);
}

static void virtio_obs_transporter_cb_stream(struct virtqueue *vq)
{
  struct virtio_obs_transporter *vo = vq->vdev->priv;
  struct stream_queue* sq = vo->stream_queue;
  unsigned int len = 0;
  bool ret = 0;
  //get the stream_index_from_vmm from the virtqueue
  __u32* stream_index_from_vmm = kzalloc(sizeof(__u32), GFP_KERNEL);
  if(!stream_index_from_vmm) {
    return;
  }
  *stream_index_from_vmm = 43;
  virtqueue_get_buf(vq, &len);
  virtqueue_get_buf(vq, &len);
  stream_index_from_vmm = (__u32*) virtqueue_get_buf(vq, &len);

  if(sq->stream_desc[*stream_index_from_vmm] == NULL) {
    return;	
  }
  ret = queue_work(sq->wq[*stream_index_from_vmm].queue, &sq->wq[*stream_index_from_vmm].work);	
  return;
}

static int init_vqs(struct virtio_obs_transporter *vo)
{
  struct virtqueue *vqs[VIRTIO_OBSERVER_TRANSPORTER_VQ_MAX];
  struct virtqueue_info vqs_info[VIRTIO_OBSERVER_TRANSPORTER_VQ_MAX] = {};
  int err;


	vqs_info[VIRTIO_OBS_TRANSPORTER_VQ_REQUEST].callback = virtio_obs_transporter_cb_request;
	vqs_info[VIRTIO_OBS_TRANSPORTER_VQ_REQUEST].name = REQUEST_QUEUE_NAME;


	vqs_info[VIRTIO_OBS_TRANSPORTER_VQ_STREAM].callback = virtio_obs_transporter_cb_stream;
	vqs_info[VIRTIO_OBS_TRANSPORTER_VQ_STREAM].name = STREAM_QUEUE_NAME;

	vqs_info[VIRTIO_OBS_TRANSPORTER_VQ_BLK_PROBE].callback = virtio_obs_transporter_cb_blk_probe;
	vqs_info[VIRTIO_OBS_TRANSPORTER_VQ_BLK_PROBE].name = BLK_PROBE_QUEUE_NAME;

  //No need to check features for the moment

  err = virtio_find_vqs(vo->vdev, VIRTIO_OBSERVER_TRANSPORTER_VQ_MAX,
 					 vqs, vqs_info,NULL);
  if (err)
    return err;

  //setup request queue
  request_queue_init(vo->request_queue, vqs[VIRTIO_OBS_TRANSPORTER_VQ_REQUEST], REQUEST_QUEUE_NAME);
  //setup stream queue
  stream_queue_init(vo->stream_queue, vqs[VIRTIO_OBS_TRANSPORTER_VQ_STREAM], STREAM_QUEUE_NAME);
  //setup blk_probe queue
  blk_probe_queue_init(vo->blk_probe_queue, vqs[VIRTIO_OBS_TRANSPORTER_VQ_BLK_PROBE], BLK_PROBE_QUEUE_NAME);
  return 0;
}

void request_queue_init(struct request_queue *rq, struct virtqueue *vq, char *name)
{
  rq->vq = vq;
  REQUEST_QUEUE_MUTEX_INIT(rq);
  strcpy(rq->name, name);
}


void stream_queue_init(struct stream_queue *sq, struct virtqueue *vq, char *name)
{
  int i = 0;
  sq->vq = vq;
  sq->nb_streams = 0;
  sq->stream_index = 0;
  sq->total_streams = 0;
  for (i = 0; i<MAX_SIMULTANEOUS_STREAMS; i++) {
    sq->can_poll[i] = 0;
  }
  STREAM_QUEUE_MUTEX_INIT(sq);
  strcpy(sq->name, name);
}

void blk_probe_queue_init(struct blk_probe_queue *bq, struct virtqueue *vq, char *name)
{
  bq->vq = vq;
  REQUEST_QUEUE_MUTEX_INIT(bq);
  strcpy(bq->name, name);
}

void request_queue_destroy(struct request_queue *rq)
{
  mutex_destroy(&rq->mutex);
  kfree(rq);
  rq = NULL;
}

void stream_queue_destroy(struct stream_queue *sq)
{
  int i = 0;
  //free the pages in sq
  for (i = 0; i < sq->total_streams; i++)
  {
    if (sq->sg[i]){
      kfree(sq->sg[i]);
      sq->sg[i] = NULL;
    }


    if(sq->stream_desc[i]) {
      kfree(sq->stream_desc[i]->stream);
      kfree(sq->stream_desc[i]->request);
      kfree(sq->stream_desc[i]);
      sq->stream_desc[i] = NULL;
    }
    if(sq->pages_ring[i]){
      kfree(sq->pages_ring[i]);
      sq->pages_ring[i] = NULL;
    }
  }
  STREAM_QUEUE_MUTEX_DESTROY(sq);
  kfree(sq);
  sq = NULL;
}

void blk_probe_queue_destroy(struct blk_probe_queue *bq)
{
  mutex_destroy(&bq->mutex);
  kfree(bq);
  bq = NULL;
}


void stream_queue_start_stream(struct stream_queue *sq, __u32 stream_index)
{
  //set the status of the stream to waiting for data
  //print starting stream with index stream_index
  //WOKE UP INTERRUPTIBLE
  sq->stream_desc[stream_index]->request->response_address = virt_to_phys(sq->pages_ring[stream_index] + sizeof(struct stream_ioctl));
  STREAM_QUEUE_LOCK(sq);
  ((struct stream*)sq->pages_ring[stream_index])->status = STREAM_STATUS_WAITING;
  sq->stream_desc[stream_index]->stream->status = STREAM_STATUS_WAITING;
  //INCREMENT_NB_STREAMS(sq);
  STREAM_QUEUE_UNLOCK(sq);
  stream_queue_refill_stream(sq, stream_index,0);
}

//a stream consists of many requests so we should refill the virtqueue with the next request
void stream_queue_refill_stream(struct stream_queue *sq, __u32 stream_index, __u32 read_offset)
{
  //print that we are refilling the stream
  // get the stream descriptor 
  struct stream_request* stream_request = sq->stream_desc[stream_index];
  struct scatterlist request,stream; //out scatter_list
  struct scatterlist response_index; //in scatter_list
  char* stream_data_new_addr;
  __u64 stream_data_off;
  __u32* stream_index_from_vmm; 
  stream_data_new_addr = phys_to_virt(stream_request->request->response_address) + read_offset;
  stream_data_off = sq->pages_ring[stream_index] + PAGE_SIZE - stream_data_new_addr;
  //check if we have reached the stream data size limit
  if (stream_data_off < read_offset) {
    //We have reached the end of the stream data region and we loop
    stream_request->request->response_address = virt_to_phys(sq->pages_ring[stream_index] + sizeof(struct stream_ioctl));
  } else {
    stream_request->request->response_address = virt_to_phys(stream_data_new_addr);
  }
  stream_index_from_vmm = (__u32*) kzalloc(sizeof(__u32), GFP_KERNEL);
  //init the stream scatterlist and the request scatterlist
  sg_init_one(&stream, stream_request->stream, sizeof(struct stream));
  sg_init_one(&request, stream_request->request, sizeof(struct request));
  sg_init_one(&response_index, stream_index_from_vmm, sizeof(__u32));
  //add the stream to the virtqueue

  virtqueue_add_outbuf(sq->vq, &stream, 1, stream_request->stream, GFP_KERNEL);
  //add the request to the virtqueue
  virtqueue_add_outbuf(sq->vq, &request, 1, stream_request->request, GFP_KERNEL);
  //add the response index to the virtqueue
  virtqueue_add_inbuf(sq->vq, &response_index, 1, stream_index_from_vmm, GFP_KERNEL);

  //kick the virtqueue
  virtqueue_kick(sq->vq);
  //print that we are done refilling the stream
}

//This function is called when the should end flag is set. it shall be ended at the next iteration.
void stream_queue_end_stream(struct stream_queue *sq, __u32 stream_index)
{

  //TODO end the stream 
  //clean the stream descriptor and the associated info in stream queue

  STREAM_QUEUE_LOCK(sq);
  ((struct stream*)sq->pages_ring[stream_index])->status = STREAM_STATUS_CLOSED;
  kfree(sq->stream_desc[stream_index]->stream);
  kfree(sq->stream_desc[stream_index]->request);
  kfree(sq->stream_desc[stream_index]);
  //destroy the worqueue
  //destroy_workqueue(sq->wq[stream_index].queue);
  sq->stream_desc[stream_index] = NULL;
  DECREMENT_NB_STREAMS(sq);
  STREAM_QUEUE_UNLOCK(sq);	
  //signal the event queue becase data is ready
  set_can_poll_last(sq->vq->vdev->priv, stream_index);
}

//This function is called from the ioctl handler to end the stream. it shall be ended at the next iteration.
static long __maybe_unused should_end_stream(struct stream_queue *sq,
					     __u32 stream_index)
{
  STREAM_QUEUE_LOCK(sq);
  //set the status of the stream in the page ring to closed
  ((struct stream*)sq->pages_ring[stream_index])->status = STREAM_STATUS_CLOSED;
  sq->stream_desc[stream_index]->should_end = 1;
  STREAM_QUEUE_UNLOCK(sq);
  return 0;
}

static long handle_should_end_stream(struct stream_queue *sq, unsigned long arg)
{

  /*the argument is a char[255] which is the name of a stream defined in virtio_observer_transporter.h. 
    check if the stream exists and set the should_end flag to 1*/
  __u32 i = 0;
  char stream_name[STREAM_NAME_SIZE];
  //copy the stream name from userspace
  if(copy_from_user(stream_name, (char*)arg, STREAM_NAME_SIZE))
    return -1;
  for(i = 0; i < sq->total_streams; i++) {
    if(strcmp(sq->stream_desc[i]->stream->name, stream_name) == 0) {
      STREAM_QUEUE_LOCK(sq);
      sq->stream_desc[i]->should_end = 1;
      STREAM_QUEUE_UNLOCK(sq);
      return 0;
    }
  }
  STREAM_QUEUE_UNLOCK(sq);
  return -1;
}

//write handle_set_stream_status; the argument is such that the 2 lower bytes represent the stream status and the 2 higher bytes represent the idnex
static long handle_set_stream_status(struct virtio_obs_transporter *vo,
				     __u32 arg)
{
  /*the argument is a char[255] which is the name of a stream defined in virtio_observer_transporter.h. 
    check if the stream exists and set the should_end flag to 1*/
  __u32  status = arg & 0x0000FFFF;
  __u32 stream_index  = (arg & 0xFFFF0000) >> 16;
  //print the status and the stream index
  STREAM_QUEUE_LOCK(vo->stream_queue);
  ((struct stream*)vo->stream_queue->pages_ring[stream_index])->status = status;
  (vo->stream_queue->stream_desc[stream_index])->stream->status = status;
  STREAM_QUEUE_UNLOCK(vo->stream_queue);
  if (status == STREAM_STATUS_WAITING) {
    wake_up_interruptible(&vo->status_queue);
  } 
  //print that we are done with the stream status
  return 0;
}


/*write a function that copies a request from userspace build the request object
  it takes as parameter the userspace pointer of the request. the request contains another pointer to a payload named
  phys_addr we also need to get it from userspace. so once we get the long corresponding to the paylaod, we need to
  convert it to a pointer and then copy the payload from userspace to the kernel space and set it in the request object
  */
static int copy_request_from_userspace(struct request *request,
				       unsigned long arg)
{
	//print something here
	//copy the request from userspace
	struct request_ioctl *request_ioctl = NULL;
	__u8 *payload;
	//allocate request_ioctl
	request_ioctl = (struct request_ioctl *)kzalloc(
		sizeof(struct request_ioctl), GFP_KERNEL);
	if (!request_ioctl)
		return -ENOMEM;
	if (copy_from_user(request_ioctl, (struct request_ioctl *)arg,
			   sizeof(struct request_ioctl)))
		return -1;
	//print something here
	//allocate request and convert request_ioctl to request

	REQUEST_IOCTL_TO_REQUEST(request_ioctl, request);

	kfree(request_ioctl);
	request_ioctl = NULL;

	//print something here
	//allocate the payload in kernel space
	payload = (__u8 *)kmalloc(request->payload_size, GFP_KERNEL);
	if (!payload)
		return -ENOMEM;
	//get request->payload pointer from userspace. it is a pointer to the payload of the request
	if (request->phys_addr == 0 ||
	    copy_from_user(payload, (__u8 *)request->phys_addr,
			   request->payload_size))
		return -1;
	//we need the physical address of the payload to be able to send it to the virtqueue
	request->phys_addr = payload;
	//print something here
	return 0;
}

static int copy_stream_from_userspace(struct stream *stream, unsigned long arg)
{
	//print something here
	//copy the request from userspace
	struct stream_ioctl *stream_ioctl = NULL;
	//allocate request_ioctl
	stream_ioctl = (struct stream_ioctl *)kzalloc(
		sizeof(struct stream_ioctl), GFP_KERNEL);
	if (!stream_ioctl)
		return -ENOMEM;
	if (copy_from_user(stream_ioctl, (struct stream_ioctl *)arg,
			   sizeof(struct stream_ioctl)))
		return -1;
	//print something here
	//allocate request and convert request_ioctl to request

	STREAM_IOCTL_TO_STREAM(stream_ioctl, stream);

	kfree(stream_ioctl);
	stream_ioctl = NULL;

	return 0;
}

//This requests will lead to add these mappings to the vCPUs of the target VM for it to build the EPT list
static long __maybe_unused build_observation_ept(struct request_queue *rq,
						 struct rbuffer_addr addr_code,
						 struct rbuffer_addr addr_data)
{
	struct request *request = NULL;
	__u32 *stat;
	struct rbuffer_addr *arrays;
	__u32 out;
	//struct response* response = NULL;
	__u32 *status = kzalloc(sizeof(__u32), GFP_KERNEL);
	//__u8* payload;
	__u32 len = 0;
	//setting the payload :
	arrays = (struct rbuffer_addr *)kzalloc(sizeof(struct rbuffer_addr) * 2,
						GFP_KERNEL);
	arrays[0] = addr_code;
	arrays[1] = addr_data;
	request = (struct request *)kzalloc(sizeof(struct request), GFP_KERNEL);
	request->payload_size = sizeof(struct rbuffer_addr) * 2;
	request->phys_addr = (__u8 *)(unsigned long)virt_to_phys(arrays);
	request->req_type = REQ_SETUP_SECOND_EPT;
	sg_init_one(&rq->sg[SG_OUT], request, sizeof(struct request));
	sg_init_one(&rq->sg[SG_IN], status, sizeof(__u32));
	virtqueue_add_outbuf(rq->vq, &rq->sg[SG_OUT], 1, request, GFP_KERNEL);
	virtqueue_add_inbuf(rq->vq, &rq->sg[SG_IN], 1, status, GFP_KERNEL);
	REQUEST_QUEUE_LOCK(rq);
	virtqueue_kick(rq->vq);
	REQUEST_QUEUE_LOCK(rq);
	REQUEST_QUEUE_UNLOCK(rq);
	virtqueue_get_buf(rq->vq, &len);
	stat = (__u32 *)virtqueue_get_buf(rq->vq, &len);
	out = *stat;
	kfree(arrays);
	kfree(status);
	kfree(request);
	return out;
}

//This should be called in ioctl to process request
static long handle_process_request(struct request_queue *rq, unsigned long arg)
{
	/*get ther equest from the userspace and send it to the virtqueue
    the request is a structure defined in virtio_observer_transporter.h*/
	//print that we are in a request ioctl
	struct request *request = NULL;
	__u32 *stat;
	__u32 len;
	__u32 out;
	__u32 *status = kzalloc(sizeof(__u32), GFP_KERNEL);
	//__u32 status = 0;
	__u8 *payload;

	len = 0;
	//print the status
	request = (struct request *)kzalloc(sizeof(struct request), GFP_KERNEL);
	//print request address alpha
	//copy the request from userspace
	if (copy_request_from_userspace(request, arg))
		return -1;

	request->response_address =
		virt_to_phys(rq->payload + sizeof(struct request_ioctl));
	//copy that request in the request_queue page
	memcpy(rq->payload, request, sizeof(struct request_ioctl));

	//add request to the request queue payload by making the payload pointing to it
	//in the rq->payload, we will read the response object, and the paayload that shall be sent to userspace
	//convert request payload address to physical address
	payload = request->phys_addr;
	request->phys_addr = (__u8 *)virt_to_phys(request->phys_addr);
	sg_init_one(&rq->sg[SG_OUT], request, sizeof(struct request));
	sg_init_one(&rq->sg[SG_IN], status, sizeof(__u32));
	//add buffers in virtqueues add the outbuff first and the inbuf next
	virtqueue_add_outbuf(rq->vq, &rq->sg[SG_OUT], 1, request, GFP_KERNEL);
	virtqueue_add_inbuf(rq->vq, &rq->sg[SG_IN], 1, status, GFP_KERNEL);

	//lock the request_vq_mutex and kick it
	REQUEST_QUEUE_LOCK(rq);
	virtqueue_kick(rq->vq);
	//lock the mutex and wait for the response

	REQUEST_QUEUE_LOCK(rq);
	//unlock the mutex
	REQUEST_QUEUE_UNLOCK(rq);

	virtqueue_get_buf(rq->vq, &len);
	stat = (__u32 *)virtqueue_get_buf(rq->vq, &len);
	out = *stat;
	kfree(status);
	kfree(payload);
	kfree(request);

	return out;
}

static long handle_process_stream(struct stream_queue *sq, unsigned long arg)
{
	struct stream_request_ioctl *stream_request_ioctl = NULL;
	//struct stream_ioctl* stream_ioctl = NULL;
	struct stream *stream = NULL;
	struct request *request = NULL;
	//struct response* response = NULL;
	struct stream_request *stream_request = NULL;
	int ret = 0;
	//allocate pointers
	stream_request_ioctl = (struct stream_request_ioctl *)kzalloc(
		sizeof(struct stream_request_ioctl), GFP_KERNEL);
	//stream_ioctl = (struct stream_ioctl*) kzalloc(sizeof(struct stream_ioctl), GFP_KERNEL);
	stream = (struct stream *)kzalloc(sizeof(struct stream), GFP_KERNEL);
	request = (struct request *)kzalloc(sizeof(struct request), GFP_KERNEL);
	if (!stream_request_ioctl || /* !stream_ioctl  ||*/ !stream || !request)
		return -ENOMEM;

	if (copy_from_user(stream_request_ioctl,
			   (struct stream_request_ioctl *)arg,
			   sizeof(struct stream_request_ioctl)))
		return -1;

	if (copy_stream_from_userspace(
		    stream, (unsigned long)stream_request_ioctl->stream))
		return -1;

	if (copy_request_from_userspace(
		    request, (unsigned long)stream_request_ioctl->request))
		return -1;

	ret = stream_queue_add_stream(sq, stream, request);
	if (ret < 0)
		return -1;

	//get the corresponding stream_request from the stream queue
	stream_request = sq->stream_desc[ret];
	//start the stream
	stream_queue_start_stream(sq, stream->index);

	return ret * SZ_4K + SZ_4K;
}

//This function is called from the handle_process_stream function to start a stream. it adds stream to the stream queue.
__s32 stream_queue_add_stream(struct stream_queue *sq, struct stream *stream, struct request *request)
{
  //struct virtio_obs_transporter *vo = sq->vq->vdev->priv;
  __s32 index;

  STREAM_QUEUE_LOCK(sq);
  if(GET_NB_STREAMS(sq) >= sq->total_streams) {
    STREAM_QUEUE_UNLOCK(sq);
    printk(KERN_CRIT "virtio-observer-transporter: stream queue is full\n");
    return -1;
  }

  //get the next free index
  index = CURRENT_STREAM_INDEX(sq);
  while(sq->stream_desc[index] != NULL) {
    UPDATE_STREAM_INDEX(sq);
    index = CURRENT_STREAM_INDEX(sq);
  }
  UPDATE_STREAM_INDEX(sq);

  //add the stream to the stream queue
  sq->stream_desc[index] = (struct stream_request*)kzalloc(sizeof(struct stream_request), GFP_KERNEL);
  sq->wq[index].stream_index = index;
  sq->wq[index].sq = sq;
  INIT_WORK(&sq->wq[index].work, stream_worker);

  if(!sq->stream_desc[index]) {
    STREAM_QUEUE_UNLOCK(sq);
    return -ENOMEM;
  }
  sq->stream_desc[index]->stream = stream;
  sq->stream_desc[index]->request = request;
  sq->stream_desc[index]->should_end = 0;
  sq->stream_desc[index]->stream_index = index;
  sq->stream_desc[index]->stream->index = index;
  sq->stream_desc[index]->start_time = ktime_get();
  //sq->stream_index = index;
  //write the stream object to the page ring at offset zero; this is safe because page_ring is already allocated
  memcpy(sq->pages_ring[index], stream, sizeof(struct stream_ioctl));
  //SET the stream status to created in page ring
  ((struct stream*)sq->pages_ring[index])->status = STREAM_STATUS_CREATED;

  INCREMENT_NB_STREAMS(sq);
  STREAM_QUEUE_UNLOCK(sq);
  //print that we have added stream number
  return index;
}

static int obs_transporter_open(struct inode* inode, struct file* filp) {
  //TODO fill this function by looking at the corresponding function in the vpim one
  //set file private data to the virtio_obs_transporter 
  filp->private_data = container_of(inode->i_cdev, struct virtio_obs_transporter, cdev);
  if(!filp->private_data) {
    return -ENOMEM;
  } 

  return 0;
}
static int obs_transporter_release(struct inode* inode, struct file* filp) {
  struct virtio_obs_transporter* vo= filp->private_data;
  int i = 0;
  filp->private_data = container_of(inode->i_cdev, struct virtio_obs_transporter, cdev);
  if(!filp->private_data) {
    return -ENOMEM;
  } 

  for(i = 0; i < vo->stream_queue->total_streams; i++) {
    if(vo->stream_queue->pages_ring[i]) {
      kfree(vo->stream_queue->pages_ring[i]);
      vo->stream_queue->pages_ring[i] = NULL;
    }	
    destroy_workqueue(vo->stream_queue->wq[i].queue);
  }
  vo->stream_queue->total_streams = 0;
  if(vo->request_queue->payload) {
    kfree(vo->request_queue->payload);
    vo->request_queue->payload = NULL;
  }
  return 0;
}

static int virtio_transporter_req(struct request_queue *rq,
				  struct request *request)
{
	__u32 len = 0;
	__u32 *status = NULL;
	int ret;

	status = kzalloc(sizeof(__u32), GFP_KERNEL);
	if (!status)
		goto err_malloc_status;

	sg_init_one(&rq->sg[SG_OUT], request, sizeof(struct request));
	sg_init_one(&rq->sg[SG_IN], status, sizeof(__u32));
	REQUEST_QUEUE_LOCK(rq);
	virtqueue_add_outbuf(rq->vq, &rq->sg[SG_OUT], 1, request, GFP_KERNEL);
	virtqueue_add_inbuf(rq->vq, &rq->sg[SG_IN], 1, status, GFP_KERNEL);
	virtqueue_kick(rq->vq);
	REQUEST_QUEUE_LOCK(rq);
	while (virtqueue_get_buf(rq->vq, &len) == NULL) {
	}
	while (virtqueue_get_buf(rq->vq, &len) == NULL) {
	}
	REQUEST_QUEUE_UNLOCK(rq);

	ret = *status;
	kfree(status);
	return ret;

err_malloc_status:
  return -ENOMEM;
}

struct dummy_probe_req {
  char* buf;
  int buflen;
};

#define MAX_DUMMY_PROBE_STR_LENGTH 100

static int handle_dummy_probe_test(struct virtio_obs_transporter *vo,
				   struct dummy_probe_req *arg)
{
	struct request *request = NULL;
	char *out;

	out = (char *)kcalloc(MAX_DUMMY_PROBE_STR_LENGTH, sizeof(char),
			      GFP_KERNEL);
	if (!out)
		goto err_malloc_out;

	request = (struct request *)kzalloc(sizeof(struct request), GFP_KERNEL);
	if (!request)
		goto err_malloc_request;

	request->response_address = virt_to_phys(out);
	request->payload_size = 0;
	request->phys_addr = NULL;
	request->req_type = REQUEST_GET_DUMMY_CONTENT;

	if (!virtio_transporter_req(vo->request_queue, request)) {
		/* if the virtio transfert was a success */
		struct dummy_probe_req karg;
		int n, s_len;

		if (copy_from_user(&karg, arg, sizeof(karg)))
			return -EFAULT;
		n = 0;
		s_len = strlen(out);

		if (s_len + 1 <= karg.buflen) {
			if (copy_to_user(karg.buf, out, s_len + 1))
				return -EFAULT;
			n = s_len + 1;
		}
	}

	kfree(request);
	kfree(out);
	return 0;

err_malloc_request:
  kfree(out);
err_malloc_out:
  return -ENOMEM;
}

static int handle_blk_probe_flush(struct virtio_obs_transporter *vo)
{
	int ret;
	struct request *request = NULL;

	request = (struct request *)kzalloc(sizeof(struct request), GFP_KERNEL);
	if (!request)
		goto err_malloc_request;

	request->response_address = 0;
	request->payload_size = 0;
	request->phys_addr = NULL;
	request->req_type = REQUEST_FLUSH_BLK;

	if ((ret = virtio_transporter_req(vo->request_queue, request)) != 0) {
		return ret;
	}

	/* to be sure the blk_probe_queue has been read before the end of this call */
	virtio_obs_transporter_cb_blk_probe(vo->blk_probe_queue->vq);

	// printk(KERN_CRIT "ioctl end !!\n");

	kfree(request);
	return 0;

err_malloc_request:
  return -ENOMEM;
}

struct __attribute__((packed)) virtio_blk_probe_response {
  u32 type;
  u64 sector;
  u32 size;
  u32 disk_id;
};

static int handle_blk_probe_pop_request(struct virtio_obs_transporter *vo,
					struct virtio_blk_probe_response *arg)
{
	struct request *request = NULL;
	struct virtio_blk_probe_response *out = NULL;
	int ret;

	out = kzalloc(sizeof(*out), GFP_KERNEL);
	if (!out)
		goto err_malloc_out;

	request = kzalloc(sizeof(*request), GFP_KERNEL);
	if (!request)
		goto err_malloc_request;

	request->response_address = virt_to_phys(out);
	request->payload_size = 0;
	request->phys_addr = NULL;
	request->req_type = REQUEST_POP_BLK_REQ_QUEUE;

	ret = virtio_transporter_req(vo->request_queue, request);
	if (!ret) {
		/* if the virtio transfert was a success */
		if (copy_to_user(arg, out, sizeof(*arg)))
			return -EFAULT;
	}

	kfree(request);
	kfree(out);
	return ret;

err_malloc_request:
  kfree(out);
err_malloc_out:
  return -ENOMEM;
}

static long obs_transporter_ioctl(struct file* filp, __u32 cmd, unsigned long arg) {
  struct virtio_obs_transporter* vo= filp->private_data;
  long result = -EINVAL;
  if(!vo) return result;
  switch (cmd)
  {
    case OBSERVER_TRANSPORTER_IOCTL_REQUEST:
      /* code */
      result = handle_process_request(vo->request_queue, arg);
      break;
    case OBSERVER_TRANSPORTER_IOCTL_START_STREAM:
      /* code */
      result = handle_process_stream(vo->stream_queue, arg);
      break;
    case OBSERVER_TRANSPORTER_IOCTL_END_STREAM:
      result = handle_should_end_stream(vo->stream_queue,arg);
      break;
    case OBSERVER_TRANSPORTER_IOCTL_SET_STATUS:
      result = handle_set_stream_status(vo,(__u32)arg);
      break;
      //TODO add ioctls for the use cases  each use case has an ioctl
    case OBSERVER_TEST_IOCTL_DUMMY_PROBE:
      result = handle_dummy_probe_test(vo, (struct dummy_probe_req*) arg);
      break;
    case OBSERVER_BLK_IOCTL_FLUSH:
      result = handle_blk_probe_flush(vo);
      break;
    case OBSERVER_BLK_IOCTL_POP_REQUEST:
      result = handle_blk_probe_pop_request(vo, (struct virtio_blk_probe_response*) arg);
      break;
    default:
      break;
  }
  return result;
}

/*write the function open_mmapping_buffer that takes a vma and just prints that a mapping has been done */
static void __maybe_unused open_mmapping_buffer(struct vm_area_struct *vma)
{
}

/*write the function close_mmapping_buffer that takes a vma 
  gets the private_data which is virtio_obs_transporter and then
  free the pages in the stream_queue and the request_queue and then and sets the private data to null
  */
static void __maybe_unused close_mmapping_buffer(struct vm_area_struct *vma)
{
	//print that we are closing the mmap
}
//create the vm_operations_struct with the close option set to null and the open to null

static int obs_transporter_mmap(struct file* filp, struct vm_area_struct* vma) {
  /* the mmapped regioun consists only in a region where data can be accessed. we work here by using
     Only an offset. we have data for all the streams that we are using.
     We have seen that the mmaped region cannot exceed 1MB for the moment for we have thought about 
     255 pages for 255 different simultanoeus streams
     and one page for a request. 
     in a given page, we have structure representing what we want to read for example in the stream we have 
     the structure stream with the status that tells the userspace that the stream can be read. 
     The requst information is to be defined.
     */
  //print that we are stating a mmap
  /*struct virtio_obs_transporter* vo;
  unsigned long size;
  unsigned long pfn;
  unsigned long index_start = vma->vm_start;
  char work_name[12];
  __u32 index;
  vma->vm_private_data = vo = filp->private_data;
  index = 0;
  size = vma->vm_end - vma->vm_start;
  vo->stream_queue->total_streams = 0;

  if(!filp->private_data) {
    return -ENOMEM;
  }

  //start at offset zero
  if (vma->vm_pgoff != 0) {
    return -EINVAL;
  }
  //check that the address is accessible from userspace
  if(!access_ok(vma->vm_start,size ))
    return -EFAULT;
  //check that the size is 4K aligned
  if(size < SZ_4K || size % SZ_4K != 0)
    return -ENOMEM;

  if(!vo) {
    return -ENOMEM;
  }
  if(!vo->request_queue) {
    return -ENOMEM;
  }

  vo->request_queue->payload = (__u8*) kmalloc(SZ_4K, GFP_KERNEL);

  //check if request_queue_payload is null and print with ########### that it's null and return -ENOMEM
  if(!vo->request_queue->payload) {
    return -ENOMEM;
  }
  //we first map the address of the request page then the addresses of the stream pages
  pfn = virt_to_phys(vo->request_queue->payload) >> PAGE_SHIFT;

  if(remap_pfn_range(vma,index_start,pfn,SZ_4K,vma->vm_page_prot)) 
    return -EAGAIN;
  size -= SZ_4K;
  //print new size

  while(size >= SZ_4K && index < MAX_SIMULTANEOUS_STREAMS) {
    index_start += SZ_4K;
    //allocate the page in the page_ring and remap the address in userspace
    vo->stream_queue->pages_ring[index] = (char*) kmalloc(SZ_4K, GFP_KERNEL);
    if(!vo->stream_queue->pages_ring[index])
      return -EACCES;
    pfn = virt_to_phys(vo->stream_queue->pages_ring[index]) >> PAGE_SHIFT;
    if(remap_pfn_range(vma,index_start,pfn,SZ_4K,vma->vm_page_prot)) 
      return -EAGAIN;
    size -= SZ_4K;
    //allocate workqueue for the stream
    sprintf(work_name, "work_%d", index);
    vo->stream_queue->wq[index].queue = create_workqueue(work_name);
    ++index;
    ++vo->stream_queue->total_streams;


  }*/
  return 0;
}

static unsigned int obs_transporter_poll(struct file *file, struct poll_table_struct *wait)
{
  __poll_t mask = 0;
  __u32 i = 0;
  __u32 can_poll = -1;
  struct virtio_obs_transporter *vo = file->private_data;
  //print that we are polling
  for (i = 0; i < vo->stream_queue->total_streams; i++) {
    STREAM_QUEUE_LOCK(vo->stream_queue);
    can_poll = vo->stream_queue->can_poll[i];
    STREAM_QUEUE_UNLOCK(vo->stream_queue);
    if (can_poll == 1) {
      break;
    }
  }

  poll_wait(file, &vo->event_queue, wait);
  //print that we are polling

  if (can_poll == 1) {
    STREAM_QUEUE_LOCK(vo->stream_queue);
    vo->stream_queue->can_poll[i] = 0;
    STREAM_QUEUE_UNLOCK(vo->stream_queue);
    mask |= POLLIN | POLLRDNORM;
  }

  return mask;
}
static struct file_operations obs_transporter_fops = {
  .owner = THIS_MODULE,
  .open = obs_transporter_open,
  .release = obs_transporter_release,
  .unlocked_ioctl = obs_transporter_ioctl,
  .mmap = obs_transporter_mmap,
  .poll = obs_transporter_poll,
};


/*end of vmalloc handling */




static int obs_target_mem_open(struct inode* inode, struct file* filp) {
  //TODO fill this function by looking at the corresponding function in the vpim one
  //set file private data to the virtio_obs_transporter 
  filp->private_data = container_of(inode->i_cdev, struct virtio_obs_transporter, target_mem_cdev);
  //check if the private data is null and print with ########### that it's null and return -ENOMEM
  if(!filp->private_data) {
    //printk(KERN_CRIT "########### file private data is null open\n");
    return -ENOMEM;
  } 

  return 0;
}

static int obs_target_mem_release(struct inode* inode, struct file* filp) {
	/* struct virtio_obs_transporter* vo= filp->private_data; */
	/* int i = 0; */
	filp->private_data = container_of(
		inode->i_cdev, struct virtio_obs_transporter, target_mem_cdev);
	if (!filp->private_data) {
		return -ENOMEM;
	}
  //unmap pages there
  return 0;
}
static long handle_process_target_mem_size(struct virtio_obs_transporter *vo,
					   unsigned long arg)
{
	__u64 size;
	long ret;
	//size = 8589934592;
	size = compute_total_regions_size(vo);
	ret = copy_to_user((__u64 *)arg, &size, sizeof(__u64));
	printk(KERN_CRIT "####### Here is the size %llu", size);
	//return size;
	return ret == 0 ? 0 : -1;
}

// MODULE HANDLING

static int __maybe_unused send_log_for_terminal(
	struct virtio_obs_transporter *vo, struct observer_log_unit *olu)
{
	struct request *request = NULL;
	struct request_queue *rq = vo->request_queue;
	__u32 *stat;
	__u32 len;
	__u32 out = 0;
	__u32 *status = kzalloc(sizeof(__u32), GFP_KERNEL);
	/* __u8* payload; */

	len = 0;
	request = (struct request *)kzalloc(sizeof(struct request), GFP_KERNEL);

	if (!request) {
		return -ENOMEM;
	}

	request->response_address = virt_to_phys(&out);
	request->payload_size = sizeof(struct observer_log_unit);
	request->phys_addr = (__u8 *)virt_to_phys(olu);
	request->req_type = REQUEST_LOG_IN_VMM_TERMINAL;
	sg_init_one(&rq->sg[SG_OUT], request, sizeof(struct request));
	sg_init_one(&rq->sg[SG_IN], status, sizeof(__u32));
	virtqueue_add_outbuf(rq->vq, &rq->sg[SG_OUT], 1, request, GFP_KERNEL);
	virtqueue_add_inbuf(rq->vq, &rq->sg[SG_IN], 1, status, GFP_KERNEL);
	REQUEST_QUEUE_LOCK(rq);
	virtqueue_kick(rq->vq);
	REQUEST_QUEUE_LOCK(rq);
	REQUEST_QUEUE_UNLOCK(rq);
	virtqueue_get_buf(rq->vq, &len);
	stat = (__u32 *)virtqueue_get_buf(rq->vq, &len);
	out = *stat;

	// ALLOCATE THE MEMORY FOR THE SYMBOL TABLE AND THE STRING TABLES using __get_free_pages(GFP_KERNEL|__GFP_ZERO, order)
	kfree(status);
	kfree(request);
	return 0;
}

/* int search_for_target_address(struct virtio_obs_transporter* vo) {
   return find_address_in_memory(0, MMIO_MEM_START, TARGET_ADDR, vo);
   }
   */

//END OF MODULE HANDLING
static int handle_init_memory_page_tables(struct virtio_obs_transporter* vo) {
	//This is used to initialize things. the page tables, the caches etc.
	char *names[] = {
		"init_mm",	"page_offset_base", "vmalloc_base",
		"vmemmap_base", "qnodes",	    "__per_cpu_offset"
	};
	struct symbol_entry **symbols;
	int nb_sym = ARRAY_SIZE(names);
	int index;
	/*find process related symbols */
	symbols = symbols_multilookup(names, nb_sym);
	for (index = 0; index < nb_sym; index++) {
		if (symbols[index]) {
			print_symbol(symbols[index]);
		} else {
			printk(KERN_CRIT "############ symbol %s not found\n", names[index]);
			return -1;
		}
	}

  target_init_mm = (struct mm_struct*)(tgva_to_virt(symbols[0]->st_address,vo));
  target_per_cpu_offset =
	  (unsigned long *)tgva_to_virt(symbols[5]->st_address, vo);
  target_qnodes_tgva = symbols[4]->st_address;	/* per-cpu base TGVA (before offset) */
  target_qnodes = (struct qnode *)tgva_to_virt(
	  symbols[4]->st_address + target_per_cpu_offset[0], vo);
  struct page **vmemmap_ptr =
	  (struct page **)tgva_to_virt(symbols[3]->st_address, vo);
  target_vmemmap_base = (unsigned long)(*vmemmap_ptr);
  pr_crit("############ target_init_mm at %px\n", target_init_mm);
  pr_crit("############ target_per_cpu_offset at %px\n", target_per_cpu_offset);
  pr_crit("############ target_qnodes at %px\n", target_qnodes);
  pr_crit("############ target_vmemmap_base at %lx\n", target_vmemmap_base);

  /* Resolve PV spinlock hash table from target kallsyms.
   * pv_lock_hash is a static pointer and pv_lock_hash_bits is a static uint,
   * but they appear in kallsyms as local symbols (type 'd'/'b').
   * If not found, PV unlock handling will fall back to simple store_release.
   */
  {
	struct symbol_entry *sym_hash, *sym_bits;

	sym_hash = find_symbol_by_name("pv_lock_hash");
	sym_bits = find_symbol_by_name("pv_lock_hash_bits");
	if (sym_hash && sym_bits) {
		/* pv_lock_hash is a pointer variable in the target.
		 * sym_hash->st_address is the TGVA of the pointer itself.
		 * We must dereference it to get the actual hash table address.
		 */
		void *hash_ptr_loc = tgva_to_virt(sym_hash->st_address, vo);
		void *bits_loc = tgva_to_virt(sym_bits->st_address, vo);
		if (hash_ptr_loc && bits_loc) {
			target_pv_lock_hash_tgva = *((__u64 *)hash_ptr_loc);
			target_pv_lock_hash_bits = *((unsigned int *)bits_loc);
			target_pv_lock_hash = tgva_to_virt(
				target_pv_lock_hash_tgva, vo);
			pr_crit("############ target_pv_lock_hash at %px (tgva=0x%llx, bits=%u)\n",
				target_pv_lock_hash,
				target_pv_lock_hash_tgva,
				target_pv_lock_hash_bits);
		} else {
			pr_crit("############ PV hash: translation failed\n");
			target_pv_lock_hash = NULL;
		}
	} else {
		pr_crit("############ PV spinlock symbols not found (non-PV target?)\n");
		target_pv_lock_hash = NULL;
		target_pv_lock_hash_bits = 0;
	}
  }

  return 0;

}


static int send_reboot_request(struct virtio_obs_transporter* vo) {
	struct request* request = NULL;
	struct request_queue* rq = vo->request_queue;
	__u32* stat ;
	__u32 len;
	__u32* out = kzalloc(sizeof(__u32), GFP_KERNEL);
	__u32* status = kzalloc(sizeof(__u32), GFP_KERNEL);
	/* __u8* payload; */

	len  = 0;
	request = (struct request*) kzalloc(sizeof(struct request), GFP_KERNEL);

	if(!request) {
		return -ENOMEM;
	}
	
	request->response_address = virt_to_phys(out);
	request->payload_size = 0;
	request->phys_addr = NULL;
	request->req_type = REQUEST_TARGET_REBOOT;
	sg_init_one(&rq->sg[SG_OUT], request, sizeof(struct request));
	sg_init_one(&rq->sg[SG_IN], status, sizeof(__u32));
	virtqueue_add_outbuf(rq->vq, &rq->sg[SG_OUT], 1, request, GFP_KERNEL);
	virtqueue_add_inbuf(rq->vq, &rq->sg[SG_IN], 1, status, GFP_KERNEL);
	REQUEST_QUEUE_LOCK(rq);
	virtqueue_kick(rq->vq);
	REQUEST_QUEUE_LOCK(rq);
	REQUEST_QUEUE_UNLOCK(rq);
	virtqueue_get_buf(rq->vq, &len);
	stat = (__u32*) virtqueue_get_buf(rq->vq, &len);	
	 
	// ALLOCATE THE MEMORY FOR THE SYMBOL TABLE AND THE STRING TABLES using __get_free_pages(GFP_KERNEL|__GFP_ZERO, order) 
	kfree(status);
	kfree(request);
	return 0;
}
static long obs_target_mem_ioctl(struct file* filp, __u32 cmd, unsigned long arg) {
	printk(KERN_CRIT "########### ioctl starting on %ud\n",cmd);
	struct virtio_obs_transporter* vo = filp->private_data;
	long result = -EINVAL;
	if(!vo) {
		printk(KERN_CRIT "########### file private data is null ioctl\n");
		return result;
	}
	printk(KERN_CRIT "an observer ioctl");
	switch (cmd)
	{
	case OBSERVER_TARGET_MEM_IOCTL_GET_SIZE:
		printk(KERN_CRIT "############ observer target mem ioctl get size with arg: %lu\n", arg);
		result = handle_process_target_mem_size(vo, arg);
		break;
	case OBSERVER_TARGET_MEM_IOCTL_GET_TASK_STRUCT: 
		printk(KERN_CRIT "############ observer target mem ioctl get task struct\n");
		result = 0;
		break;
	case OBSERVER_UC_IOCTL_ROOTKIT_RUNQUEUES:
		pr_crit("############ Running use case runqueues");
		result = run_use_case_monitoring_runqueue(vo);
		break;
	case OBSERVER_UC_IOCTL_ROOTKIT_SYSCALLS_MODULES:
		pr_crit("############ Running use case monitoring modules");
		result = run_use_case_monitoring_modules(vo,arg);
		break;
	case OBSERVER_UC_IOCTL_ROOTKIT_SINGULARITY: // nouveau use case Singularity
		pr_crit("############ Running use case Singularity"); // journalisation du use case Singularity
		{
			struct observer_use_case_args args;
			if (copy_from_user(&args, (void __user *) arg, sizeof(args))) {
				result = -EFAULT;
				break;
			}
			result = run_use_case_monitoring_singularity(vo, &args); // exécution avec structure d'arguments
		}
		break;
	case OBSERVER_UC_IOCTL_LIVENESS_DETECTION:
		pr_crit("############ Running use case liveness detection");
		result = run_use_case_liveness_detection(vo);
		if (result == 0) {
			send_reboot_request(vo);
			printk(KERN_CRIT "############ sending reboot request\n");
		}
		break;
	case OBSERVER_UC_IOCTL_AFINFO:
		pr_crit("############ Running use case afinfo");
		result = run_use_case_afinfo_operation(vo);
		break;
	case OBSERVER_UC_IOCTL_KEYBOARD_SNIFFER:
		pr_crit("############ Running use case keyboard sniffer");
		result = run_use_case_keyboard_sniffer(vo);
		break;
	case OBSERVER_UC_IOCTL_NETFILTER_HIJACKING:
		pr_crit("############ Running use case netfilter hijacking");
		result = run_use_case_netfilter_hijacking(vo);
		break;
	case OBSERVER_UC_IOCTL_OPEN_FILE_LIST:
		pr_crit("############ Running use case open file list");
		result = run_use_case_open_file_list(vo);
		break;
	case OBSERVER_UC_IOCTL_PRIVILEGE_ESCALATION:
		pr_crit("############ Running use case privilege escalation");
		result = run_use_case_privilege_escalation(vo,arg);
		break;
	case OBSERVER_UC_IOCTL_PROCESS_LIST:
		pr_crit("############ Running use case process list");
		result = run_use_case_process_list(vo,arg);
		break;
	case OBSERVER_UC_IOCTL_PROCESS_MEMMAP:
		pr_crit("############ Running use case process memmap");
		result = run_use_case_process_memmap(vo);
		break;
	case OBSERVER_UC_IOCTL_TTY_KEYLOGGER:
		pr_crit("############ Running use case tty keylogger");
		result = run_use_case_tty_keylogger(vo,arg);
		break;
	case OBSERVER_UC_IOCTL_VFS_HOOK:
		pr_crit("############ Running use case vfs hook");
		result = run_use_case_vfs_hook(vo,arg);
		break;
	case OBSERVER_UC_IOCTL_LOCK_UNLOCK:
		pr_crit("############ Running use case lock unlock");
		result = run_use_case_lock_unlock(vo);
		break;
	case OBSERVER_UC_IOCTL_MICROBENCH:
		pr_crit("############ Running use case microbench");
		result = run_use_case_microbench(vo);
		break;
	case OBSERVER_UC_IOCTL_ALLOC_PAGES:
		pr_crit("############ Running use case alloc pages");
		result = run_use_case_vmalloc(vo);
		break;
	default:
		printk(KERN_CRIT "Wrong usecase number\n");
		break;
	}
	return result;
}

static int __maybe_unused setup_addreses_for_target_ring_buffers(
	struct virtio_obs_transporter *vo, struct rbuffer_addr *rinb_buffer_duo)
{
	//we have two rbuffer_addr that contains the addresses of the ring buffers in the target memory setup the addresses if rbuffer_code and rbuffer_data by translating these
	rbuffer_code = (struct ring_buffer *)tgpa_to_virt(
		rinb_buffer_duo[0].ring_struct_addr, vo);
	rbuffer_code->data =
		(char *)tgpa_to_virt(rinb_buffer_duo[0].data_array_addr, vo);
	rbuffer_data = (struct ring_buffer *)tgpa_to_virt(
		rinb_buffer_duo[1].ring_struct_addr, vo);
	rbuffer_data->data =
		(char *)tgpa_to_virt(rinb_buffer_duo[1].data_array_addr, vo);
	printk(KERN_CRIT
	       "############ setting up addresses for target ring buffers number of buffers in code rbuffer %d\n",
	       rbuffer_code->data[0]);
	printk(KERN_CRIT
	       "############ setting up addresses for target ring buffers number of buffers in data rbuffer %d\n",
	       rbuffer_data->data[0]);
	printk(KERN_CRIT
	       "############ setting up addresses for target ring buffers code end %llu\n",
	       rbuffer_code->end);
	printk(KERN_CRIT
	       "############ setting up addresses for target ring buffers data end %llu\n",
	       rbuffer_data->end);
	return 0;
}

/* static int send_target_mem_request(struct virtio_obs_transporter* vo, struct target_memory_region* target_mem_region) {
   printk(KERN_CRIT "############ sending target memory request\n");
   struct request* request = NULL;
   struct rbuffer_addr* rbuffers_array_duo; 
   struct request_queue* rq = vo->request_queue;
   __u32* stat ;
   __u32 len;
   __u32 out ;
   __u32* status = kzalloc(sizeof(__u32), GFP_KERNEL);
   __u8* payload;

   len  = 0;
   request = (struct request*) kzalloc(sizeof(struct request), GFP_KERNEL);
   rbuffers_array_duo = (struct rbuffer_addr*) kzalloc(sizeof(struct rbuffer_addr)*2,GFP_KERNEL);
   if(!request || !rbuffers_array_duo) {
   return -ENOMEM;
   }
   request->response_address = virt_to_phys(rbuffers_array_duo);
   request->payload_size = sizeof(struct target_memory_region);
   request->phys_addr = (__u8 *)virt_to_phys(target_mem_region);
   request->req_type = REQ_SETUP_TARGET_MEM;
   sg_init_one(&rq->sg[SG_OUT], request, sizeof(struct request));
   sg_init_one(&rq->sg[SG_IN], status, sizeof(__u32));
   virtqueue_add_outbuf(rq->vq, &rq->sg[SG_OUT], 1, request, GFP_KERNEL);
   virtqueue_add_inbuf(rq->vq, &rq->sg[SG_IN], 1, status, GFP_KERNEL);
   REQUEST_QUEUE_LOCK(rq);
   virtqueue_kick(rq->vq);
   REQUEST_QUEUE_LOCK(rq);
   REQUEST_QUEUE_UNLOCK(rq);
   virtqueue_get_buf(rq->vq, &len);
   stat = (__u32*) virtqueue_get_buf(rq->vq, &len);
   printk(KERN_CRIT "############ received rbuffers array duo %lu,%lu,%lu,%lu,%lu,%lu \n",
   rbuffers_array_duo[0].ring_struct_addr, rbuffers_array_duo[0].data_array_addr, rbuffers_array_duo[0].nb_data_pages,
   rbuffers_array_duo[1].ring_struct_addr, rbuffers_array_duo[1].data_array_addr, rbuffers_array_duo[1].nb_data_pages);
   out =	*stat;
   setup_addreses_for_target_ring_buffers(vo, rbuffers_array_duo);
   kfree(status);
   kfree(request);
   printk(KERN_CRIT "############ target memory request done\n");
   return 0;
   } */
/*  UTILS FOR THE SYMBOLS TABLE */



/*end of utils for symbols table*/
static int request_symbol_table(struct virtio_obs_transporter* vo, struct symbol_sizes* sym_sizes) {
  struct request* request = NULL;
  struct request_queue* rq = vo->request_queue;
  __u32* stat ;
  __u32 len;
  __u32* out ;
  /* __u32 index=0; */
  __u32* status = kzalloc(sizeof(__u32), GFP_KERNEL);
  /* __u8* payload; */
  struct symbol_addrs* symbol_table_addrs;
  /*tests*/
  /* char* names[] = {"init_task", "__per_cpu_offset", "runqueues", "nr_cpu_ids", "__num_online_cpus", "dummy_symbol"};
     struct symbol_entry** symbols; */
  /*end of tests*/
  len  = 0;
  out = kzalloc(sizeof(__u32), GFP_KERNEL);
  request = (struct request*) kzalloc(sizeof(struct request), GFP_KERNEL);
  symbol_table_addrs = (struct symbol_addrs*) kzalloc(sizeof(struct symbol_addrs), GFP_KERNEL);


  pr_crit("###########try alloc %lld and %lld (bss backing %u/%u, max_order=%d)\n",
	  sym_sizes->symbol_names_size, sym_sizes->symbol_table_size,
	  OBS_SYM_NAMES_BACKING_SZ, OBS_SYM_TABLE_BACKING_SZ, MAX_PAGE_ORDER);

  if (!request || !symbol_table_addrs || !out)
    return -ENOMEM;

  if (sym_sizes->symbol_names_size > OBS_SYM_NAMES_BACKING_SZ ||
      sym_sizes->symbol_table_size > OBS_SYM_TABLE_BACKING_SZ) {
    pr_crit("########### symbol tables too large for BSS backing\n");
    return -E2BIG;
  }

  memset(obs_sym_names_backing, 0, sym_sizes->symbol_names_size);
  memset(obs_sym_table_backing, 0, sym_sizes->symbol_table_size);
  symbol_names = obs_sym_names_backing;
  symbol_table = (struct symbol_entry *)obs_sym_table_backing;

  symbol_table_addrs->symbol_names_addr = virt_to_phys(symbol_names);
  symbol_table_addrs->symbol_table_addr = virt_to_phys(symbol_table);

  printk(KERN_CRIT "############ symbol table entry allocated\n");
  request->response_address = virt_to_phys(out);
  request->payload_size = sizeof(struct symbol_addrs);
  request->phys_addr = (__u8 *)virt_to_phys(symbol_table_addrs);
  request->req_type = REQUEST_SYMBOL_TABLE;
  sg_init_one(&rq->sg[SG_OUT], request, sizeof(struct request));
  sg_init_one(&rq->sg[SG_IN], status, sizeof(__u32));
  virtqueue_add_outbuf(rq->vq, &rq->sg[SG_OUT], 1, request, GFP_KERNEL);
  virtqueue_add_inbuf(rq->vq, &rq->sg[SG_IN], 1, status, GFP_KERNEL);
  REQUEST_QUEUE_LOCK(rq);
  virtqueue_kick(rq->vq);
  REQUEST_QUEUE_LOCK(rq);
  REQUEST_QUEUE_UNLOCK(rq);
  virtqueue_get_buf(rq->vq, &len);
  stat = (__u32 *)virtqueue_get_buf(rq->vq, &len);
  nb_symbols = sym_sizes->symbol_table_size / sizeof(struct symbol_entry);

  // ALLOCATE THE MEMORY FOR THE SYMBOL TABLE AND THE STRING TABLES using __get_free_pages(GFP_KERNEL|__GFP_ZERO, order)
  kfree(status);
  kfree(request);
  kfree(out);
  return 0;
}

/// DOM0 need move out file ///
// dom0 test connectivitydrivers/virtio/virtio_observer/virtio_observer_transporter.c
static int configure_dom0(struct virtio_obs_transporter* vo) {
  if (dom0_role == 0) {
	  pr_crit("[MUTUALIZATION] Mutualizer not set, exiting\n");
	  return 0;
  }else if (dom0_role == 2){
    //we want a allocation of 2 page
    dom0_nb_client=1;
  }

  printk(KERN_CRIT
	 "[MUTUALIZATION] dom0_role is=%d (1dom0, 2client) numberclient=%d\n",
	 dom0_role, dom0_nb_client);

  // should be guess from end memory or end transporter
  void *start_addr = (void *)0x26a000000;


  // map the kvm slot to direct maping
  void* mapped_region = memremap((u64)start_addr, PAGE_SIZE*(dom0_nb_client+1), MEMREMAP_WT);

  if (!mapped_region) {
	  printk(KERN_CRIT
		 "Failed to remap memory region at %p with size 0x%lx\n",
		 start_addr, PAGE_SIZE * (dom0_nb_client + 1));
	  return -ENOMEM;
  }
  
  atomic_t *sleep_page=mapped_region;

  printk(KERN_CRIT "[MUTUALIZATION] Mutualizer: memremap=%px\n", mapped_region);

  //server
  if (dom0_role == 1) {
    u64 c_id;
    bool sync = false;

    //sync sleep page zone
    // *sleep_page=;
    atomic_set(sleep_page,0x621);
    printk(KERN_CRIT "[Dom0] Dom0: writing value sleep page %px<---%d\n",
	   sleep_page, atomic_read(sleep_page));

    printk(KERN_CRIT "[Dom0] wait sync ring zone\n");
    while(sync==false){
      sync = true;
      for (c_id = 0; c_id < dom0_nb_client; c_id++) {
	      atomic_t *syncro_sleep_page = mapped_region + PAGE_SIZE +
					    (c_id * PAGE_SIZE) + PAGE_SIZE - 8;
	      if (atomic_read(syncro_sleep_page) != 0x926) {
		      sync = false;
	      }
      }
    }
    printk(KERN_CRIT "[Dom0] dom0_server\n");
    dom0_server(vo,mapped_region);
  }
  
  //client
  else {
    printk(KERN_CRIT "[Dom0] wait sync sleep page\n");
    do{}while(atomic_read(sleep_page)!=0x621);
    printk(KERN_CRIT "[Dom0] Client: sleep page %px=>%d\n", sleep_page,
	   atomic_read(sleep_page));
    atomic_t * syncro_ring = mapped_region+PAGE_SIZE+PAGE_SIZE-8;

    // *(u64*)(mapped_region+PAGE_SIZE+PAGE_SIZE-8)=0x926;
    atomic_set(syncro_ring, 0x926);

    printk(KERN_CRIT "[Dom0] dom0_client\n");
    dom0_client(mapped_region);
  }
  return 0;
}


// init structure needed by the observer lock
u64 dom0_server_find_PID_init(struct virtio_obs_transporter* vo,
  rwlock_t **target_tasklock,
  struct qnode **qnode0)
  {
  // get task
  struct task_struct * target_init;
  unsigned long* target_per_cpu_offset;
  char *names[] = { "init_task", "qnodes", "tasklist_lock",
		    "__per_cpu_offset" };

  struct symbol_entry** symbols;
  int nb_sym = ARRAY_SIZE(names);
  int index;

  /*find process related symbols */
  symbols = symbols_multilookup(names, nb_sym);
  for (index = 0; index < nb_sym; index++) {
    if (symbols[index]) {
      print_symbol(symbols[index]);
    } else {
      printk(KERN_CRIT "[Dom0] ############ symbol %s not found\n", names[index]);
    }
  }

  target_init = (struct task_struct*)(tgva_to_virt(symbols[0]->st_address, vo));
  target_per_cpu_offset =
	(unsigned long *)tgva_to_virt(symbols[3]->st_address, vo);
  *qnode0 = (struct qnode *)tgva_to_virt(
	  symbols[1]->st_address + target_per_cpu_offset[0], vo);
  *target_tasklock = (rwlock_t *)tgva_to_virt(symbols[2]->st_address, vo);
  return symbols[0]->st_address;
}


//client
void dom0_client(void * start_addr){
  struct Dom0_page_ring * ring;
  struct Dom0_ring * request,*answer;
  int req_pid;
  int a;
  ring = start_addr+PAGE_SIZE;
  request = &ring->request;
  answer =  &ring->answer;

  request->buffer[request->w] = req_pid= 3;//start at the third task
  request->w++;

  //bench part
  {

    //todo metre en ioctl ?
    while(1){
      u64 time;
      u64 start_time, end_time;
      int loop = 0;
      start_time = ktime_get_ns();
      while(1){
        int r;
        for (r=0; r< 100000; r++) {
          
          //make request
          // printk(KERN_CRIT "[Dom0] N°%d request pid=%lld r%d w%d\n",r,request->buffer[request->w],request->r,request->w);
          
          while((request->w+1)%128 == request->r){}
          request->buffer[(request->w+1)%128]=++req_pid;
          request->w=(request->w+1)%128; //-1 ?
          
          
          
          //wait answer
          while(answer->r == answer->w){}
          answer->r=(answer->r+1)%128;
          
          
          // printk(KERN_CRIT "[Dom0] N°%d answer pid=%lld r%d w%d\n",r,answer->buffer[answer->r],answer->r,answer->w);        
        
          loop++;
        }
        
        
        end_time = ktime_get_ns();
          // printk(KERN_CRIT "AA#USECASE:PROCESS_LIST_DOM0,%lld,loop%d\n",(end_time - start_time),loop);
        
        if((end_time - start_time)/1000000000>1){
          time = (loop*1000000000ULL)/((end_time - start_time));
          printk(KERN_CRIT "#USECASE:PROCESS_LIST_DOM0,%lld\n",time);
          break;
        }


      }
    }

  }

  // msleep(((u64)(request)%3)*100);
  for( a=2; a<20;a++){
    // msleep((u64)(request)%50); //entre 0 et 300ms (donc 3 tour) avec +0-50ms lattency
    request->buffer[request->w]=++req_pid;
    request->w++;
  }


  while(1){
    if (answer->r >= answer->w){
      continue;
    } 
    answer->r++;

    printk(KERN_CRIT "[Dom0] answer PID:%d Task:%llx\n",task_pid_nr((struct task_struct*) answer->buffer[answer->r]),answer->buffer[answer->r]);

    //new request next pid
    // request->buffer[request->w]=++req_pid;
    // request->w++;
    // if (answer->w >= 128){
    //   printk(KERN_CRIT "128 task scanned \n");
    //   break;
    // }
  }
  
}
 
// take 
// this dumb implementation find pid of the first request of all client fifo befor increase the ring
// a intersting optimisation is to zeroize the done request and swap to place it at the begining
// stupid implentation without using a internal buffer because need to check if full so basicaly having a 3 ring buffer internaly
// + good way to do batch maybe hash map
// for this stupid retard version we assume that we have a client that have only valide request
void dom0_server(struct virtio_obs_transporter* vo,void * start_addr){
  struct Dom0_page_ring * clients_rings;
  struct task_struct *task;
  rwlock_t *target_tasklock;
  struct qnode *qnode0;
  u64 targuet_init_task;
  int index;
  // client
  //Ring buffer of request

  clients_rings = start_addr + PAGE_SIZE;//we skip first page because it's sleep page

  //init structure 
  targuet_init_task = dom0_server_find_PID_init(vo,&target_tasklock,&qnode0);

  //bench part
  {
    printk(KERN_CRIT "[Dom0] Server bench started\n");
    do{
      obs_qwspin_lock(vo, target_tasklock, qnode0);
      for_each_process_in_target(task, targuet_init_task, vo) {}
          
      // request + answering
      for(index=0; index<dom0_nb_client; index++){
        struct Dom0_ring *client_req = &clients_rings[index].request;
        struct Dom0_ring *client_answ = &clients_rings[index].answer;
        
        
        // bypass if no request
        //check qu'on peut lire est qu'on peut ecrire requette
        if (client_req->r == client_req->w || (client_answ->w+1)%128==client_answ->r){
          continue;
        }        
        
        u64 request = client_req->buffer[client_req->r];
        // printk(KERN_CRIT "[Dom0] client_%d request pid=%lld r%d w%d\n",index,request,client_req->r,client_req->w);
        

        client_req->r=(client_req->r+1)%128; //on a trouver donc on peut augmenetr

        
        // avec la task struct ces au client de savoir ces quoi le pid demander
        client_answ->buffer[(client_answ->w+1)%128] = (u64) request;
        client_answ->w=(client_answ->w+1)%128;
        
        
        // printk(KERN_CRIT "[Dom0] client_%d anwser pid=%lld r%d w%d\n",index,client_answ->buffer[client_answ->w],client_answ->r,client_answ->w);

        }
      obs_qwspin_unlock(vo, target_tasklock);
      udelay(19);
    }while(1);
  }

  //demo
  int rage_quit,nb_lock_unlock;
  rage_quit = nb_lock_unlock = 0;
  do{
    
    obs_qrspin_lock(vo, target_tasklock, qnode0);
    for_each_process_in_target(task, targuet_init_task, vo) {
      
      
      pid_t pid = task_pid_nr(task);
      printk(KERN_CRIT "[Dom0] Task  pid=%d addr=%px %s\n",pid, task, task->comm);

      for(index=0; index<dom0_nb_client; index++){
        struct Dom0_ring *client_req = &clients_rings[index].request;
        
        
        // bypass if no request
        printk(KERN_CRIT "[Dom0] client_%d request pid=%lld read %d write %d\n",index,client_req->buffer[client_req->r],client_req->r,client_req->w);
        if (client_req->r >= client_req->w){
          continue;
        }        

        

        if(client_req->buffer[client_req->r] == pid){
          client_req->r++; //on a trouver donc on peut augmenetr

          struct Dom0_ring *client_answ = &clients_rings[index].answer;
          
          // avec la task struct ces au client de savoir ces quoi le pid demander
          client_answ->buffer[client_answ->w+1] = (u64) task;
          client_answ->w++;
          printk(KERN_CRIT "[Dom0] FOUND ! writing %px at %d\n",task,client_answ->w);
          rage_quit=0;// find somthing so reset idle counter
        }
      }

    }
    obs_qrspin_unlock(vo, target_tasklock);
    
    // data info colection
    printk(KERN_CRIT "[Dom0] LOCK/UNLOCK end search pass=%d rq=%d\n",nb_lock_unlock,rage_quit);
    nb_lock_unlock++;
    rage_quit++;
    if(rage_quit==3){
      nb_lock_unlock-=3;
      printk(KERN_CRIT "[Dom0] needed lock: %d\n",nb_lock_unlock);
      break;
    }
  }while(1);
}


/// END dom0 ///


// retreive the ACL policy for function and symbol
static int configure_security(struct virtio_obs_transporter* vo) {
	printk(KERN_CRIT "############ Security sending request\n");
	struct request* request = NULL;
	struct request_queue* rq = vo->request_queue;
	struct funcwhitelist* white_list;
	__u32* stat ;
	__u32 len, ret;
	__u32  *out ;
	__u32* status = kzalloc(sizeof(__u32), GFP_KERNEL);

  int arr_size = 8192; 

	ret = len  = 0;
	request = (struct request*) kzalloc(sizeof(struct request), GFP_KERNEL);
	white_list = (struct funcwhitelist*) kzalloc(sizeof(struct funcwhitelist), GFP_KERNEL);

  void * white_list_virt_addr = (void*)__get_free_pages(GFP_KERNEL|__GFP_ZERO, get_order(arr_size));
  white_list->addr = virt_to_phys( white_list_virt_addr);//
  white_list->size = arr_size;

	printk(KERN_CRIT "Security: white_list %px nb of pg alloc %d  \n",white_list, get_order(arr_size));

  
	if(!request) {
		return -ENOMEM;
	}
	
  out = kzalloc(sizeof(__u32), GFP_KERNEL);
	request->response_address = virt_to_phys(out);
	request->payload_size = sizeof(struct funcwhitelist);
	request->phys_addr = (__u8 *)virt_to_phys(white_list);
	request->req_type = REQUEST_ALLOWED_FUNCTION;
	sg_init_one(&rq->sg[SG_OUT], request, sizeof(struct request));
	sg_init_one(&rq->sg[SG_IN], status, sizeof(__u32));
	virtqueue_add_outbuf(rq->vq, &rq->sg[SG_OUT], 1, request, GFP_KERNEL);
	virtqueue_add_inbuf(rq->vq, &rq->sg[SG_IN], 1, status, GFP_KERNEL);
	REQUEST_QUEUE_LOCK(rq); 
	virtqueue_kick(rq->vq);
	REQUEST_QUEUE_LOCK(rq); // we wait handler kick to continue
	REQUEST_QUEUE_UNLOCK(rq); //what ? nested ?
	virtqueue_get_buf(rq->vq, &len); //why
	stat = (__u32*) virtqueue_get_buf(rq->vq, &len);
	printk(KERN_CRIT "Security: White list %px STRING SIZE %lld \n", white_list_virt_addr, white_list->size);
	
  
	kfree(status);
	kfree(out);
	kfree(request);
	kfree(white_list);

  //init vo
  vo->arr_size = arr_size;
  vo->allowed_func = white_list_virt_addr;


	printk(KERN_CRIT "############ Security: setup done\n");
	
	return ret;
}


static int configure_target_mem_access(struct virtio_obs_transporter* vo) {
	printk(KERN_CRIT "############ sending symbol table memory request\n");
	struct request* request = NULL;
	struct request_queue* rq = vo->request_queue;
	struct symbol_sizes* sym_sizes;
	__u32* stat ;
	__u32 len, ret;
	__u32 out ;
	__u32* status = kzalloc(sizeof(__u32), GFP_KERNEL);
	/* __u8* payload; */

	ret = len  = 0;
	request = (struct request*) kzalloc(sizeof(struct request), GFP_KERNEL);
	sym_sizes = (struct symbol_sizes*) kzalloc(sizeof(struct symbol_sizes), GFP_KERNEL);

	if(!request) {
		return -ENOMEM;
	}
	request->response_address = virt_to_phys(sym_sizes);
	request->payload_size = 0;
	request->phys_addr = NULL;
	request->req_type = REQ_SETUP_TARGET_MEM;
	sg_init_one(&rq->sg[SG_OUT], request, sizeof(struct request));
	sg_init_one(&rq->sg[SG_IN], status, sizeof(__u32));
	virtqueue_add_outbuf(rq->vq, &rq->sg[SG_OUT], 1, request, GFP_KERNEL);
	virtqueue_add_inbuf(rq->vq, &rq->sg[SG_IN], 1, status, GFP_KERNEL);
	REQUEST_QUEUE_LOCK(rq); 
	virtqueue_kick(rq->vq);
  REQUEST_QUEUE_LOCK(rq);
	REQUEST_QUEUE_UNLOCK(rq); 
	virtqueue_get_buf(rq->vq, &len);
	stat = (__u32*) virtqueue_get_buf(rq->vq, &len);
	printk(KERN_CRIT
	       "HERE IS THE TOTAL SYMBOL SIZE %lld STRING SIZE %lld \n",
	       sym_sizes->symbol_table_size, sym_sizes->symbol_names_size);

	out =	*stat;
	
	// ALLOCATE THE MEMORY FOR THE SYMBOL TABLE AND THE STRING TABLES using __get_free_pages(GFP_KERNEL|__GFP_ZERO, order) 
	kfree(status);
	kfree(request);
	ret = request_symbol_table(vo,sym_sizes);
	if (ret) {
		printk(KERN_CRIT "############ request_symbol_table failed with error %d\n", ret);
		return ret;
	}
	kfree(sym_sizes);
	ret = handle_init_memory_page_tables(vo);
	
  printk(KERN_CRIT "############ SEND target memory request done\n");
	return ret;
}

/* static int obs_target_mem_mmap(struct file* filp, struct vm_area_struct* vma) {
	printk(KERN_CRIT "############ mmaping buffer for a request\n");
	struct virtio_obs_transporter* vo;
	struct target_memory_region *target_mem_region;
	struct page* start_page;
	unsigned long size;
	unsigned long pfn;
	void*  hva;
	int ret;
	
	if(!vma) {
		return -ENOMEM;
	}
	unsigned long index_start = vma->vm_start;

  if(!vma) {
    return -ENOMEM;
  }
  unsigned long index_start = vma->vm_start;

  //vma->vm_ops = &obs_transporter_vm_ops;
  vma->vm_private_data = vo = filp->private_data;
  if(!vo) {
    printk(KERN_CRIT "########### file private data is null\n");
    return -EAGAIN;
  }
  printk(KERN_CRIT "############ mmaping buffer for a request 1.5\n");

  if (vo->target_mem_start_addr != 0) {
    printk(KERN_CRIT "############ target already created\n");
    return 0;
  }
  printk(KERN_CRIT "############ mmaping buffer for a request 1.6\n");

  size = vma->vm_end - vma->vm_start;
  printk(KERN_CRIT "############ mmaping buffer for a request 1 size %lu\n",size);
  target_mem_region = (struct target_memory_region *) kmalloc(sizeof(struct target_memory_region), GFP_KERNEL);
  if(!target_mem_region) {
    return -ENOMEM;
  }
  printk(KERN_CRIT "############ mmaping buffer for a request 2\n");
  //perform a get_free_pages to get a contiguous memory region of size 'size' and map it to the process vma. and perform a mlock on it

  //target_mem_region->start = __get_free_pages(GFP_KERNEL|__GFP_ZERO, order);
  start_page = dma_alloc_from_contiguous(&vo->target_mem_dev, (size/4096) + 3, 0, 0);
  if(start_page == NULL) {
    printk(KERN_CRIT "############ target memory start page is null\n");
    return -ENOMEM;
  }
  hva = page_address(start_page);
  printk(KERN_CRIT "############ target memory start addr  %lu\n",hva);
  if(!hva) {
    return -ENOMEM;
  }
  target_mem_region->size = size;
  vo->target_mem_size = size;
  printk(KERN_CRIT "############ target memory size %lu\n",target_mem_region->size);
  target_mem_region->start = virt_to_phys(hva) + 4096;
  vo->target_mem_start_addr = target_mem_region->start;
  if (size > MMIO_MEM_START) {
    target_mem_region->start2 = virt_to_phys(hva) + 2*4096 + MMIO_MEM_START; // this means that we skip the first guard and the first region and then the second guard
    vo->target_mem_guard_page_one = virt_to_phys(hva);
    vo->target_mem_guard_page_two = virt_to_phys(hva) + 4096 + MMIO_MEM_START;
    vo->target_mem_guard_page_three = virt_to_phys(hva) + 2*4096 + size - MMIO_MEM_START;
  } else {
    target_mem_region->start2 = 0;
    vo->target_mem_guard_page_one = virt_to_phys(hva);
    vo->target_mem_guard_page_two = virt_to_phys(hva) + 4096 + size;
    vo->target_mem_guard_page_three = 0;
  }



free_buffers:
	kfree(target_mem_region);
	return 0;
} */

static int obs_target_mem_mmap(struct file* filp, struct vm_area_struct* vma) {
    struct virtio_obs_transporter* vo = filp->private_data;
    target_region_t* region;
    /* unsigned long size = vma->vm_end - vma->vm_start; */
    unsigned long user_addr = vma->vm_start;
    /* unsigned long region_offset = 0; */
    unsigned long pfn;
    unsigned long region_size;

    if (!vo) {
        printk(KERN_CRIT "#### Error: File private data is NULL\n");
        return -EINVAL;
    }

    // Iterate through the target memory regions
    list_for_each_entry(region, &vo->target_mem_regions_list, list) {
        region_size = region->size; // Updated to use region->size

            // Calculate the physical frame number (PFN) for the region
            pfn = region->phys_start >> PAGE_SHIFT;

            // Perform the mapping
            if (remap_pfn_range(vma, user_addr, pfn, region_size, vma->vm_page_prot)) {
                printk(KERN_CRIT "#### Error: Failed to map region to userspace\n");
                return -EAGAIN;
	    }

	    printk(KERN_CRIT
		   "#### Successfully mapped region: target_start=0x%llx, size=0x%llx\n",
		   region->target_start, region->size);
	    user_addr += region_size;
    }

    return 0;
}

static struct file_operations obs_target_mem_fops = {
	.owner = THIS_MODULE,
	.open = obs_target_mem_open,
	.release = obs_target_mem_release,
	.unlocked_ioctl = obs_target_mem_ioctl,
	.mmap = obs_target_mem_mmap
};

/* static int transporter_create_device(struct virtio_obs_transporter *vo) {


   int ret;
   ret = alloc_chrdev_region(&vo->dev.devt,0,1,OBSERVER_TRANSPORTER_FILE_NAME);
   if (ret)
   return ret;
//class creation
vo->dev.class = class_create(THIS_MODULE, OBSERVER_TRANSPORTER_FILE_NAME);
//device creation
device_create(vo->dev.class, &vo->vdev->dev, vo->vdev->dev.devt, vo, OBSERVER_TRANSPORTER_FILE_NAME);

cdev_init(&vo->cdev,&obs_transporter_fops);
vo->cdev.owner = THIS_MODULE;
//dev_set_drvdata(&vo->vdev->dev,vo);
//dev_set_name(&vo->vdev->dev,OBSERVER_TRANSPORTER_FILE_NAME);
ret = cdev_add(&vo->cdev,vo->dev.devt,1);
if(ret)
goto free_buffers;
printk(KERN_CRIT "################ virtio-observer-transporter: device creation\n");
//ret = device_add(&vo->vdev->dev);

printk(KERN_CRIT "################ virtio-observer-transporter: device creation done\n");
return 0;
free_buffers:
printk(KERN_CRIT "Error initializing observer device");
stream_queue_destroy(vo->stream_queue);
request_queue_destroy(vo->request_queue);
free_cdev:
cdev_del(&vo->cdev);
put_device(&vo->vdev->dev);
unregister_chrdev_region(vo->vdev->dev.devt,1);
free_dev:
device_destroy(vo->dev.class,vo->vdev->dev.devt);
class_destroy(vo->dev.class);
return ret;
} */
static int
transporter_create_target_mem_device(struct virtio_obs_transporter *vo)
{
	int ret;
	ret = alloc_chrdev_region(&vo->target_mem_dev.devt, 0, 1,
				  OBSERVER_TARGET_MEM_FILE_NAME);
	if (ret)
		return ret;
	if (!vo)
		return -ENOMEM;
	else
		printk(KERN_CRIT
		       "########### vo is not null and the device is %p\n",
		       vo);
	cdev_init(&vo->target_mem_cdev, &obs_target_mem_fops);
	vo->target_mem_cdev.owner = THIS_MODULE;
	device_initialize(&vo->target_mem_dev);
	dev_set_drvdata(&vo->target_mem_dev, vo);
	dev_set_name(&vo->target_mem_dev, OBSERVER_TARGET_MEM_FILE_NAME);
	ret = cdev_add(&vo->target_mem_cdev, vo->target_mem_dev.devt, 1);
	if (ret)
		goto free_buffers;
	ret = device_add(&vo->target_mem_dev);
	if (ret)
		goto free_cdev;
	printk(KERN_CRIT
	       "virtio-observer-transporter: mem device creation done\n");
	return 0;
free_buffers:
	printk(KERN_CRIT "Error initializing observer device");
free_cdev:
	cdev_del(&vo->target_mem_cdev);
	put_device(&vo->target_mem_dev);
	unregister_chrdev_region(vo->target_mem_dev.devt, 1);
	return ret;
}

static void
transporter_target_mem_release_device(struct virtio_obs_transporter *vo)
{
	printk(KERN_CRIT "Releasing observer device");
	dma_release_from_contiguous(&vo->target_mem_dev,
				    vo->target_mem_start_page,
				    vo->target_mem_size / 4096);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 10, 0)
	cdev_device_del(&vo->target_mem_cdev, &vo->target_mem_dev);
#else
	device_del(&vo->target_mem_dev);
	cdev_del(&vo->target_mem_cdev);
#endif
	printk(KERN_CRIT "Error initializing observer device");
	cdev_del(&vo->target_mem_cdev);
	put_device(&vo->target_mem_dev);
	unregister_chrdev_region(vo->target_mem_dev.devt, 1);
}

static int transporter_create_device(struct virtio_obs_transporter *vo)
{
	int ret;
	ret = alloc_chrdev_region(&vo->dev.devt, 0, 1,
				  OBSERVER_TRANSPORTER_FILE_NAME);
	if (ret)
		return ret;
	//class creation
	//vo->dev.class = class_create(THIS_MODULE, OBSERVER_TRANSPORTER_FILE_NAME);
	//device creation
	//device_create(vo->dev.class, &vo->vdev->dev, vo->vdev->dev.devt, vo, OBSERVER_TRANSPORTER_FILE_NAME);
	//check if vo is null and print with ########### that it's null and return -ENOMEM if it's not null then print vo
	if (!vo) {
		//printk(KERN_CRIT "########### vo is null\n");
		return -ENOMEM;
	} else {
		printk(KERN_CRIT
		       "########### vo is not null and the device is %p\n",
		       vo);
	}
	cdev_init(&vo->cdev, &obs_transporter_fops);
	vo->cdev.owner = THIS_MODULE;
	device_initialize(&vo->dev);
	dev_set_drvdata(&vo->dev, vo);
	//print vo->dev.driver_data and vo address in order to see if they are the same.
	//printk(KERN_CRIT "########### vo->dev.driver_data %lx and vo %lx\n",dev_get_drvdata(&vo->dev),vo);
	dev_set_name(&vo->dev, OBSERVER_TRANSPORTER_FILE_NAME);
	ret = cdev_add(&vo->cdev, vo->dev.devt, 1);
	if (ret)
		goto free_buffers;

	//printk(KERN_CRIT "################ virtio-observer-transporter: device creation\n");
	ret = device_add(&vo->dev);
	if (ret)
		goto free_cdev;
	printk(KERN_CRIT "virtio-observer-transporter: device creation done\n");
	return 0;
free_buffers:
	printk(KERN_CRIT "Error initializing observer device");
	stream_queue_destroy(vo->stream_queue);
	request_queue_destroy(vo->request_queue);
	blk_probe_queue_destroy(vo->blk_probe_queue);
free_cdev:
	cdev_del(&vo->cdev);
	put_device(&vo->dev);
	unregister_chrdev_region(vo->vdev->dev.devt, 1);
	return ret;
}

static void transporter_release_device(struct virtio_obs_transporter *vo)
{
	printk(KERN_CRIT "Releasing observer device");
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 10, 0)
	cdev_device_del(&vo->cdev, &vo->vdev->dev);
#else
	device_del(&vo->vdev->dev);
	cdev_del(&vo->cdev);
#endif
	printk(KERN_CRIT "Error initializing observer device");
	stream_queue_destroy(vo->stream_queue);
	request_queue_destroy(vo->request_queue);
	blk_probe_queue_destroy(vo->blk_probe_queue);
	cdev_del(&vo->cdev);
	put_device(&vo->vdev->dev);
	unregister_chrdev_region(vo->vdev->dev.devt, 1);
}

static int setup_target_memory_regions(struct virtio_obs_transporter *vo)
{
	target_region_t *target_mem_region;
	int index = 0;
	char *region_str, *token, *size_str, *start_addr_str,
		*target_region_start_str;
	__u64 size, start_addr, target_region_start;
	void *mapped_region;

	if (!target_mem_regions) {
		printk(KERN_CRIT
		       "The observer does not need to access target memory \n");
		return 0;
	}

	// Initialize the target memory regions list
	INIT_LIST_HEAD(&vo->target_mem_regions_list);

	// Parse the target_mem_regions string
	region_str = kstrdup(target_mem_regions, GFP_KERNEL);
	if (!region_str) {
		printk(KERN_CRIT
		       "Failed to duplicate target_mem_regions string\n");
		return -ENOMEM;
	}

	token = strsep(&region_str, ",");
	while (token) {
		// Split the token into size, start address, and target region start
		size_str = strsep(&token, "$");
		start_addr_str = strsep(&token, "$");
		target_region_start_str = token;

		if (!size_str || !start_addr_str || !target_region_start_str) {
			printk(KERN_CRIT
			       "Invalid format in target_mem_regions\n");
			kfree(region_str);
			return -EINVAL;
		}

		// Convert size, start address, and target region start to integers
		if (kstrtoull(size_str, 16, &size) ||
		    kstrtoull(start_addr_str, 16, &start_addr) ||
		    kstrtoull(target_region_start_str, 16,
			      &target_region_start)) {
			printk(KERN_CRIT
			       "Failed to parse size, start address, or target region start\n");
			kfree(region_str);
			return -EINVAL;
		}

		printk(KERN_CRIT
		       "Processing region: size=0x%llx, start_addr=0x%llx, target_region_start=0x%llx\n",
		       size, start_addr, target_region_start);

		mapped_region = memremap(start_addr, size, MEMREMAP_WC);
		if (!mapped_region) {
			printk(KERN_CRIT
			       "Failed to remap memory region at 0x%llx with size 0x%llx\n",
			       start_addr, size);
			kfree(region_str);
			return -ENOMEM;
		}

		// Allocate memory for the target memory region structure
		target_mem_region =
			kzalloc(sizeof(target_region_t), GFP_KERNEL);
		if (!target_mem_region) {
			printk(KERN_CRIT
			       "Failed to allocate memory for target memory region\n");
			memunmap(mapped_region);
			kfree(region_str);
			return -ENOMEM;
		}

		// Fill the target_region_t structure
		target_mem_region->phys_start = start_addr;
		target_mem_region->phys_end = start_addr + size;
		target_mem_region->size = size;
		target_mem_region->start = (__u64)(unsigned long)mapped_region;
		target_mem_region->end =
			(__u64)(unsigned long)(mapped_region + size);
		target_mem_region->target_start = target_region_start;
		target_mem_region->target_end = target_region_start + size;

		// Add the region to the list
		list_add_tail(&target_mem_region->list,
			      &vo->target_mem_regions_list);

		// Get the next token
		token = strsep(&region_str, ",");
	}

	// Iterate through the list of target memory regions and print their details
	printk(KERN_CRIT "Allocated Target Memory Regions:\n");
	list_for_each_entry(target_mem_region, &vo->target_mem_regions_list, list) {
		printk(KERN_CRIT "Target Memory Region: %d\n", index++);
		printk(KERN_CRIT
		       "  physical region:       [mem 0x%llx-0x%llx]\n",
		       target_mem_region->phys_start,
		       target_mem_region->phys_end);
		printk(KERN_CRIT
		       "  Virtual Memory Region: [virt 0x%llx-0x%llx]\n",
		       target_mem_region->start, target_mem_region->end);
		printk(KERN_CRIT
		       "  In Target Region:      [mem 0x%llx-0x%llx]\n",
		       target_mem_region->target_start,
		       target_mem_region->target_end);
		printk(KERN_CRIT "  Size: 0x%llx\n", target_mem_region->size);
	}

    kfree(region_str);
    return 0;
}

static int virtobs_transporter_probe(struct virtio_device *vdev)
{
  struct virtio_obs_transporter *vo;
  int err;
  int i = 0;
  printk(KERN_CRIT "##################### Here is the virtual address of the observer's init process in TARGET %p",&init_task);
  printk(KERN_CRIT "##################### Here is the physical address of the observer's init process in TARGET %Lu",virt_to_phys(&init_task));

  if (!vdev->config->get) { 
    dev_err(&vdev->dev, "%s failure: config access disabled\n",
	__func__);
    return -EINVAL;
  }

  vdev->priv = vo = kzalloc(sizeof(struct virtio_obs_transporter), GFP_KERNEL);
  if (!vo) {
    err = -ENOMEM;
    goto out;
  }
  printk(KERN_CRIT "[VIRTOBS_TRANSPORTER_PROBE] address of vo = %p\n", vo);

  mutex_init(&vo->transporter_lock);
  vo->vdev = vdev;
  vo->request_queue = (struct request_queue*) kzalloc(sizeof(struct request_queue), GFP_KERNEL);
  vo->stream_queue = (struct stream_queue*) kzalloc(sizeof(struct stream_queue), GFP_KERNEL);
  vo->blk_probe_queue = (struct blk_probe_queue*) kzalloc(sizeof(struct blk_probe_queue), GFP_KERNEL);

  for (i = 0; i < MAX_SIMULTANEOUS_STREAMS; i++) {
    vo->stream_queue->pages_ring[i] = NULL;
    vo->stream_queue->stream_desc[i] = NULL;
  }

  //init event queue
  init_waitqueue_head(&vo->event_queue);
  init_waitqueue_head(&vo->status_queue);
  if (!vo->request_queue || !vo->stream_queue || !vo->blk_probe_queue) {
    err = -ENOMEM;
    goto out_free_vo;
  }

  if (setup_target_memory_regions(vo)) {
	  printk(KERN_CRIT "Failed to setup target memory regions\n");
	  err = -ENOMEM;
	  goto out_free_vo;
  }

  err = init_vqs(vo);
  //create the device and expose it to userspace
  if (err)
    goto out_free_vo;
  err = transporter_create_device(vo);
  if (err)
    goto out_free_vo;
  err = transporter_create_target_mem_device(vo);
  if (err)
    goto out_free_vo;
  err = transporter_create_blk_probe_device(vo);
  if (err)
    goto out_free_vo;
  virtio_device_ready(vdev);
  configure_target_mem_access(vo);

  // security acl
  configure_security(vo);

  // dom0
  configure_dom0(vo);


  /* init the blk_probe queue with MAX_BLK_BUFFERS*/
  for (i = 0; i < MAX_BLK_BUFFERS; i++) {
	  refill_blk_probe_vq(vo->blk_probe_queue);
  }

  return 0;

  /* out_free_buffers:
     destroy_observation_buffers(); */

out_free_vo:
  printk(KERN_CRIT "virtio-observer-transporter: probe failed out free vo\n");
  vdev->config->del_vqs(vdev);
  kfree(vo);
  vo = NULL;
out:
  return err;
}



static void virtobs_transporter_remove(struct virtio_device *vdev)
{
  struct virtio_obs_transporter *vo = vdev->priv;
  transporter_release_device(vo);
  transporter_target_mem_release_device(vo);
  vdev->config->del_vqs(vdev);
  kfree(vo);
  vo = NULL;
}


static int virtobs_transporter_validate(struct virtio_device *vdev)
{
  //This function is used to ensure the driver compatibility to the device

  return 0;
}

static __u32 features[] = {};



static struct virtio_driver virtio_obs_transporter_driver = {
  .feature_table = features,
  .driver.name =	KBUILD_MODNAME,
  .feature_table_size = ARRAY_SIZE(features),
  .driver.owner =	THIS_MODULE,
  .id_table =	id_table,
  .validate =	virtobs_transporter_validate,
  .probe =	virtobs_transporter_probe,
  .remove =	virtobs_transporter_remove,
};

module_virtio_driver(virtio_obs_transporter_driver);
MODULE_DEVICE_TABLE(virtio, id_table);
MODULE_DESCRIPTION("Virtio observer transporter driver");
MODULE_LICENSE("GPL");
