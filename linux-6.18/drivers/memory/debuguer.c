// SPDX-License-Identifier: GPL-2.0
/* deguguer.c */
// #include "asm-generic/int-ll64.h"
#include "linux/delay.h"
#include "linux/device/devres.h"
#include "linux/gfp.h"
#include "linux/gfp_types.h"
#include "linux/mmzone.h"
#include "linux/printk.h"
// #include "linux/wait.h"
#include "linux/slab.h"
#include "linux/stddef.h"
#include "vdso/page.h"
#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>

#include<linux/kthread.h>    // included for threading related functions
#include<linux/sched.h>      // included to create tesk_struct
#include <linux/vmalloc.h>


#include <linux/virtio_observer_debuger.h>


struct mm_debuguer vmmobs_debug_shared;
EXPORT_SYMBOL(vmmobs_debug_shared);

void answer(struct mm_debuguer * mem){
	u64* array;
	if(mem->state == done)
		return;

	switch (mem->command_id) {
		case nop:
			//do nothing used for sync
			break;
		case walk_virt_to_phys:
				mem->reponse = slow_virt_to_phys(mem->question);
			break;
		case read:
				mem->reponse = *(u64*)mem->question;
			break;
		case write:
				*(u64*)mem->question = mem->reponse;
			break;
		case iopressure:
			//question is in MB need to be writen 
			array = (u64*) vmalloc(((u64)mem->question*64)<< 4); //genre 750 page pour 3go 
			// pr_err("array is %px\n",array);
			for(int index =0; index< (u64)mem->question<<4;index++){
				array[index] = __get_free_pages(GFP_KERNEL,4);
				// pr_err("array[index] is %llx at %d\n",array[index],index);

				if(!array[index])
					break;

				mem->reponse = index;

				//force writing on the page
				memset((void*)array[index],index,PAGE_SIZE << 4);
			}
			for(int index = 0; index< mem->reponse;index++){
				free_pages(array[index],4);
			}
			break;		
	}
	mem->state = done;
}

static struct task_struct * kth;

int event_listener(void* idx);
int event_listener(void* idx) {
	pr_alert("debuguer: thread listener started\n");

	vmmobs_debug_shared.state = request; 
	vmmobs_debug_shared.command_id= nop; 
	while(num_online_cpus() ==  1){ // Must match number of cpu's 
    	answer(&vmmobs_debug_shared);
	//pr_alert("debuguer: [answer] fucking spinning\n");
	msleep(10);
	// schedule(); //besoin mais crash peut être si 2 schedule en meme temps ou tout much
	};

	return 0;
}

int zero =0;
char namme[] = "debuguer_vmmobs";

static int __init debuguer_init(void)
{
	pr_alert("debuguer: vmmobs_debug_shared at 0x%px\n",&vmmobs_debug_shared);
	kth = kthread_create(event_listener, &zero, namme);
	if(kth){
		pr_alert("debuguer: wake up process\n");
		wake_up_process(kth);
	}else {
		pr_alert("debuguer: cannot create process\n");
		return -1;
	}
	return 0;
}

static void __exit debuguer_exit(void)
{
	//on s'en fout de le kill
}

module_init(debuguer_init);
module_exit(debuguer_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Guest Debuguer");
MODULE_AUTHOR("Louis Duval");

