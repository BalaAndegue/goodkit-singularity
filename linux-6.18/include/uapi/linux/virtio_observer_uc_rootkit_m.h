#ifndef _LINUX_VIRTIO_OBSERVER_UC_ROOTKIT_MODULE_H
#define _LINUX_VIRTIO_OBSERVER_UC_ROOTKIT_MODULE_H

#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_structs.h>

//replaced module_layout by module_memory see commit ac3b43283923440900b4f36ca5f9f0b1ca43b70e 

static __always_inline unsigned long __mod_tree_val_obs(struct latch_tree_node *n)
{
	struct module_memory *layout = container_of(n, struct module_memory, mtn.node);

	return (unsigned long)layout->base;
}

static __always_inline unsigned long __mod_tree_size_obs(struct latch_tree_node *n)
{
	struct module_memory *layout = container_of(n, struct module_memory, mtn.node);

	return (unsigned long)layout->size;
}

static __always_inline struct module_memory * __mod_tree_layout_obs(struct latch_tree_node *n)
{
	return container_of(n, struct module_memory, mtn.node);
}


static __always_inline bool
mod_tree_less_obs(struct latch_tree_node *a, struct latch_tree_node *b)
{
	return __mod_tree_val_obs(a) < __mod_tree_val_obs(b);
}

static __always_inline int
mod_tree_comp_obs(void *key, struct latch_tree_node *n)
{
	unsigned long val = (unsigned long)key;
	unsigned long start, end;
	start = __mod_tree_val_obs(n);
	//printk(KERN_CRIT "%s val : %lx\n",__func__, val);
	//printk(KERN_CRIT "%s start : %lx\n",__func__, start);
	if (val < start)
		return -1;

	end = start + __mod_tree_size_obs(n);
	//printk(KERN_CRIT "%s end : %lx\n",__func__, end);

	if (val >= end)
		return 1;

	return 0;
}


struct module *mod_find_observer(unsigned long addr, unsigned long mod_tree_taddr, struct virtio_obs_transporter *vo);
void list_all_modules(struct mod_tree_root *mod_tree_taddr, struct virtio_obs_transporter *vo);



int run_use_case_monitoring_modules(struct virtio_obs_transporter* vo,int loop);













#endif /*_LINUX_VIRTIO_OBSERVER_UC_ROOTKIT_MODULE_H*/