#include "linux/delay.h"
#include "linux/printk.h"
#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_process_list.h>


//want to bench a write of a 4K buffer to the target memory
static void __maybe_unused
run_obs_bench_write(struct virtio_obs_transporter *vo, u64 target_addr)
{
	u64 start_time, end_time;
	const size_t buf_size = 4096;
	static char buffer[4096], read_buffer[4096];
	long iterations = 100000;
	long i;
	void *target_virt_addr = (void *)tgpa_to_virt(target_addr, vo);
	memset(buffer, 'A', buf_size);

	start_time = ktime_get_ns();
	for (i = 0; i < iterations; i++) {
		memcpy(target_virt_addr, buffer, buf_size);
		memcpy(read_buffer, target_virt_addr, buf_size);
		if (memcmp(buffer, read_buffer, buf_size) != 0) {
			printk(KERN_CRIT
			       "############ obs_bench_write: data verification failed at iteration %ld\n",
			       i);
		}
	}
	end_time = ktime_get_ns();

	pr_crit("#USECASE:BENCH_WRITE,%llu\n",
		(unsigned long long)((end_time - start_time) / iterations));
}

int run_use_case_process_list(struct virtio_obs_transporter *vo, u64 loop)
{
	struct task_struct *p;
	char *names[] = { "init_task", "qnodes", "tasklist_lock",
			  "__per_cpu_offset", "nr_cpu_ids" };
	struct symbol_entry **symbols;
	unsigned long *target_per_cpu_offset;
	rwlock_t *target_tasklock;
	struct qnode *qnode0;
	unsigned int nr_cpu_ids;
	int nb_sym = ARRAY_SIZE(names), iter, batch_size = 10;
	int i;

	symbols = symbols_multilookup(names, nb_sym);
	if (!symbols) {
		pr_crit("#### Error: symbols_multilookup failed\n");
		return -ENOMEM;
	}
	for (i = 0; i < nb_sym; i++) {
		pr_crit("#### Debug: Symbol '%s' found at address 0x%llx\n",
			names[i], symbols[i] ? symbols[i]->st_address : 0);
	}
	pr_crit("#### Info: Symbols lookup completed\n");
	/* Verify that all symbols have been found */
	for (i = 0; i < nb_sym; i++) {
		if (!symbols[i]) {
			pr_crit("#### Error: Symbol '%s' not found!\n",
				names[i]);
			kfree(symbols);
			return -EINVAL;
		}
	}

	nr_cpu_ids =
		*((unsigned int *)tgva_to_virt(symbols[4]->st_address, vo));
	pr_crit("#### Info: Target nr_cpu_ids = %u\n", nr_cpu_ids);
	/* Verify init_task translation */
	p = tgva_to_virt(symbols[0]->st_address, vo);
	if (!p) {
		pr_crit("#### Error: Failed to translate init_task (addr=0x%llx)\n",
			symbols[0]->st_address);
		kfree(symbols);
		return -EFAULT;
	} else {
		pr_crit("#### Info: init_task translated at 0x%llx into 0x%px\n",
			symbols[0]->st_address, p);
		pr_crit("#### Info: init_task PID=%d COMM=%s\n", p->pid,
			p->comm);
	}
	/* Verify address translations */
	target_per_cpu_offset =
		(unsigned long *)tgva_to_virt(symbols[3]->st_address, vo);
	if (!target_per_cpu_offset) {
		pr_crit("#### Error: Failed to translate __per_cpu_offset (addr=0x%llx)\n",
			symbols[3]->st_address);
		kfree(symbols);
		return -EFAULT;
	} else {
		pr_crit("#### Info: __per_cpu_offset translated at 0x%llx into 0x%px\n",
			symbols[3]->st_address, target_per_cpu_offset);
	}
	pr_crit("#### Debug: Reading target_per_cpu_offset array:\n");
	pr_crit("#### Debug: target_per_cpu_offset[0] = 0x%lx\n",
		target_per_cpu_offset[0]);
	pr_crit("#### Debug: target_per_cpu_offset[1] = 0x%lx\n",
		target_per_cpu_offset[1]);
	pr_crit("#### Debug: target_per_cpu_offset[2] = 0x%lx\n",
		target_per_cpu_offset[2]);
	pr_crit("#### Debug: target_per_cpu_offset[3] = 0x%lx\n",
		target_per_cpu_offset[3]);
	pr_crit("#### Info: Calculated Qnode address in target: 0x%llx\n",
		symbols[1]->st_address + target_per_cpu_offset[0]);
	pr_crit("#### Compare: Local __per_cpu_offset[0] = 0x%lx\n",
		__per_cpu_offset[0]);
	pr_crit("#### Compare: Local __per_cpu_offset virtual and physical addresss: 0x%lx -> 0x%lx\n",
		(unsigned long)__per_cpu_offset,
		(unsigned long)virt_to_phys(__per_cpu_offset));

	qnode0 = (struct qnode *)tgva_to_virt(
		symbols[1]->st_address + target_per_cpu_offset[0], vo);
	if (!qnode0) {
		pr_crit("#### Error: Failed to translate qnodes (addr=0x%llx)\n",
			symbols[1]->st_address + target_per_cpu_offset[0]);
		kfree(symbols);
		return -EFAULT;
	} else {
		pr_crit("#### Info: qnodes translated at 0x%llx into 0x%px\n",
			symbols[1]->st_address + target_per_cpu_offset[0],
			qnode0);
	}

	target_tasklock = (rwlock_t *)tgva_to_virt(symbols[2]->st_address, vo);
	if (!target_tasklock) {
		pr_crit("#### Error: Failed to translate tasklist_lock (addr=0x%llx)\n",
			symbols[2]->st_address);
		kfree(symbols);
		return -EFAULT;
	} else {
		pr_crit("#### Info: tasklist_lock translated at 0x%llx into 0x%px\n",
			symbols[2]->st_address, target_tasklock);
	}

	obs_qrspin_lock(vo, target_tasklock, qnode0);
	pr_crit("#### Info: Starting process list iteration from init_task at 0x%llx\n",
		symbols[0]->st_address);
	for_each_process_in_target(p, symbols[0]->st_address, vo)
	{
		if (!p) {
			pr_crit("#### Error: NULL task_struct encountered during iteration\n");
			obs_qrspin_unlock(vo, target_tasklock);
			kfree(symbols);
			return -EFAULT;
		}
	}
	obs_qrspin_unlock(vo, target_tasklock);
	pr_crit("#### Info: First process list iteration completed successfully\n");

	u64 lp, start_time, end_time;

	end_time = ktime_get_ns();
	pr_crit("#USECASE:PROCESS_LIST,%llu\n",
		(unsigned long long)(end_time - start_time));

	do {
		start_time = ktime_get_ns();
		lp = 0;
		while (1) {
			for (iter = 0; iter < batch_size; iter++) {
				obs_qwspin_lock(vo, target_tasklock, qnode0);
				for_each_process_in_target(
					p, symbols[0]->st_address, vo)
				{
					pr_crit("#### Info: Process PID=%d COMM=%s\n",
						p->pid, p->comm);
				}
				obs_qwspin_unlock(vo, target_tasklock);
				fsleep(2500);
			}
			lp += batch_size;

			end_time = ktime_get_ns();
			if ((end_time - start_time) / 1000000000UL > 1) {
				u64 time = lp * 1000000000UL /
					   ((end_time - start_time));
				pr_crit("#USECASE:PROCESS_LIST_LOOP,%lld\n",
					time);
				break;
			}
		}
	} while (loop);

	return 0;
}
