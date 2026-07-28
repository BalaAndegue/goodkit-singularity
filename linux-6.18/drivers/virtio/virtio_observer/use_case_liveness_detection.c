#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_liveness_detection.h>

int run_use_case_liveness_detection(struct virtio_obs_transporter* vo) {
	char* names[] = {"init_task", "qnodes", "tasklist_lock","__per_cpu_offset"};
	struct symbol_entry** symbols;
	struct task_struct *p = NULL, *prev_task = NULL;
	unsigned long* target_per_cpu_offset;
	struct qnode* qnode0;
	rwlock_t* target_tasklock;
	int nb_sym = ARRAY_SIZE(names), found = 0;

	symbols = symbols_multilookup(names, nb_sym);
	target_per_cpu_offset = (unsigned long*) tgva_to_virt(symbols[3]->st_address, vo);
	qnode0 = (struct qnode*) tgva_to_virt(symbols[1]->st_address + target_per_cpu_offset[0], vo);
	target_tasklock = (rwlock_t*)  tgva_to_virt(symbols[2]->st_address, vo);
	prev_task = p;

	while (1) {
		for_each_process_in_target(p, symbols[0]->st_address, vo)
		{
			if (strcmp(p->comm, "init.sh") == 0) {
				found = 1;
				pr_crit("########### Found init.sh process with PID %d\n",
					p->pid);
				break;
			}
			prev_task = p;
			udelay(10);
		}
		if (found) {
			break;
		} else {
			mdelay(1000);
		}
	}

	if (strcmp(p->comm, "init.sh") != 0)
		return -1;

	while (1) {
		if (p->__state & (EXIT_DEAD | EXIT_ZOMBIE | TASK_DEAD))
			return 0;
		mdelay(20);
	}
}
