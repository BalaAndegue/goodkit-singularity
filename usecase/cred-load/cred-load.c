#include <linux/sched.h>
#include <linux/module.h>
#include <linux/syscalls.h>
#include <linux/dirent.h>
#include <linux/slab.h>
#include <linux/version.h> 
#include <linux/mm.h>



#include <linux/gfp.h>
#include <linux/slab.h>
#include <linux/device.h>
#include <linux/pci.h>
#include <linux/cdev.h>
#include <linux/mm.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/delay.h>
#include <linux/signal.h>
#include <linux/sched/task.h>
#include <linux/dma-map-ops.h>
#include <linux/rculist.h>


#include <linux/proc_ns.h>
#include <linux/fdtable.h>

#include "cred-load.h"
#include "asm-generic/delay.h"
#include "asm-generic/int-ll64.h"
#include "linux/kthread.h"


#include <linux/bitmap.h>
#include <linux/bitops.h>


size_t bitmap_scnprintf(unsigned long *bitmap, int nbits,
			char *buf, size_t size)
{
	/* current bit is 'cur', most recently seen range is [rbot, rtop] */
	int cur, rbot, rtop;
	bool first = true;
	size_t ret = 0;

	rbot = cur = find_first_bit(bitmap, nbits);
	while (cur < nbits) {
		rtop = cur;
		cur = find_next_bit(bitmap, nbits, cur + 1);
		if (cur < nbits && cur <= rtop + 1)
			continue;

		if (!first)
			ret += scnprintf(buf + ret, size - ret, ",");

		first = false;

		ret += scnprintf(buf + ret, size - ret, "%d", rbot);
		if (rbot < rtop)
			ret += scnprintf(buf + ret, size - ret, "-%d", rtop);

		rbot = cur;
	}
	return ret;
}


#define cred_load_ITER_MAX 10000
#define cred_load_SPEED_MAX 1000

static int __init
cred_load_init(void)
{
	pr_crit("[cred-load] startup\n");
	kthread_run(cred_load_writer, NULL, "cred_load_writer");
	kthread_run(cred_load_reader, NULL, "cred_load_reader");
	return 0;
}


static int cred_load_writer(void* _){	
//ktrhead run pin to vcpu

	struct task_struct *p = &init_task;

	volatile u64* speed = &((u64*)p->comm)[0];
	volatile u64* iter = &((u64*)p->comm)[1];
	*iter=0;
	while (*speed!=0) {}
	
	while(*speed<cred_load_SPEED_MAX){
		while(*iter<cred_load_ITER_MAX){
			(*iter)++;
			ndelay(*speed);
		}
	}

	pr_crit("[cread-load] writer finished\n");
	return 0;
}

static int cred_load_reader(void* _){
	DECLARE_BITMAP(bitmap, cred_load_ITER_MAX);

	struct task_struct *p = &init_task;

	volatile u64* speed = &((u64*)p->comm)[0];
	volatile u64* iter = &((u64*)p->comm)[1];

	*speed = 0;

	while(*speed<cred_load_SPEED_MAX){
		while(*iter<cred_load_ITER_MAX)
			set_bit(*iter,bitmap);
		
		char buf[1000];
		bitmap_scnprintf(bitmap, cred_load_ITER_MAX, buf, sizeof(buf));
		bitmap_zero(bitmap,cred_load_ITER_MAX);
		pr_crit("[cread-load] speed:%llu bitmap:%s\n",*speed, buf);
		(*speed)++;
		*iter=0;
	}
	return 0;
}


static void __exit
cred_load_cleanup(void)
{

}

module_init(cred_load_init);
module_exit(cred_load_cleanup);

MODULE_LICENSE("Dual BSD/GPL");
MODULE_AUTHOR("LD");
MODULE_DESCRIPTION("euid writer");
