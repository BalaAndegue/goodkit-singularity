#ifndef _LINUX_VIRTIO_OBSERVER_UC_VMALLOC_H
#define _LINUX_VIRTIO_OBSERVER_UC_VMALLOC_H

#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_structs.h>

struct cheesy_shared{
	u64 counter; //invocation counter
	struct{
		//function to generate backtrace
		unsigned int (*get_callchain_entry_for_task)(unsigned long *store, unsigned int size,
			      unsigned int skipnr);
		int (*_printk)(const char *fmt, ...);
		u64 current_task_offset; //current used for unwinding
	}symbols;
	u8 	bktr_slot;
	struct{
		char * comm;
		u8 	bktr_size;
		u64 ip[13]; //variable size backtrace
	}backtrace[32];
};

//defaut case to run
int run_use_case_vmalloc(struct virtio_obs_transporter* vo);

void * cheesy_craft_tramp(struct virtio_obs_transporter* vo);


#endif /*_LINUX_VIRTIO_OBSERVER_UC_VMALLOC_H*/