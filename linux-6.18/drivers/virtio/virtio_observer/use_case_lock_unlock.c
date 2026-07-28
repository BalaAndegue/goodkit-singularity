#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_lock_unlock.h>
#include <linux/timekeeping.h>




int run_use_case_lock_unlock(struct virtio_obs_transporter* vo) {
	//TODO put the comm of the process to be monitored as argument of this function
	char* names[] = {"qnodes", "tasklist_lock","__per_cpu_offset"};
	rwlock_t* target_tasklock;
	unsigned long* target_per_cpu_offset;
	struct qnode* qnode0;
	struct symbol_entry** symbols;
	int nb_sym = ARRAY_SIZE(names);
	int index;

	u64 start_time, end_time;
	/*find process related symbols */
	
	symbols = symbols_multilookup(names, nb_sym);
	for (index = 0; index < nb_sym; index++) {
		if (symbols[index]) {
			print_symbol(symbols[index]);
		} else {
			printk(KERN_CRIT "############ symbol %s not found\n", names[index]);
		}
	}

	start_time = ktime_get_ns();

	target_per_cpu_offset = (unsigned long*) tgva_to_virt(symbols[2]->st_address, vo);
	qnode0 = (struct qnode*) tgva_to_virt(symbols[0]->st_address + target_per_cpu_offset[0], vo);
	target_tasklock = (rwlock_t*)  tgva_to_virt(symbols[1]->st_address, vo);

	obs_qrspin_lock(vo, target_tasklock, qnode0);
	obs_qrspin_unlock(vo, target_tasklock);
	/*for(index = 0; index < max; index++) {
		obs_qrspin_lock(vo, target_tasklock, qnode0);
		obs_qrspin_unlock(vo, target_tasklock);
		cpu_relax(); // To avoid busy waiting
	}*/
	end_time = ktime_get_ns();
	pr_crit("#USECASE:LOCK_UNLOCK,%llu\n",
		(unsigned long long)(end_time - start_time));

	return -1;
}
