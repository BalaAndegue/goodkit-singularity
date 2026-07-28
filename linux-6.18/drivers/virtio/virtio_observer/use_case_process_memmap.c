#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_process_memmap.h>

int run_use_case_process_memmap(struct virtio_obs_transporter *vo)
{
	struct task_struct *target_init;
	struct qnode *qnode0;
	rwlock_t *target_tasklock;
	unsigned long *target_per_cpu_offset;
	char *names[] = { "init_task", "qnodes", "tasklist_lock",
			  "__per_cpu_offset" };
	struct symbol_entry **symbols;
	struct task_struct *p;
	int nb_sym = ARRAY_SIZE(names);

	u64 start_time, end_time;
	start_time = ktime_get_ns();
	symbols = symbols_multilookup(names, nb_sym);

	/* First pass: warmup / prefetch */
	for_each_process_in_target(p, symbols[0]->st_address, vo)
	{
		struct mm_struct *mm = (struct mm_struct *)tgva_to_virt(
			(unsigned long)p->mm, vo);
		if (mm) {
			unsigned long index;
			struct vm_area_struct *vma;
			obs_for_each_vma(vma, mm, index, vo) {
				/* Just iterate to warm up cache */
			}
		}
	}

	target_init = (struct task_struct *)(tgva_to_virt(
		symbols[0]->st_address, vo));
	target_per_cpu_offset =
		(unsigned long *)tgva_to_virt(symbols[3]->st_address, vo);
	qnode0 = (struct qnode *)tgva_to_virt(
		symbols[1]->st_address + target_per_cpu_offset[0], vo);
	target_tasklock = (rwlock_t *)tgva_to_virt(symbols[2]->st_address, vo);
	obs_qrspin_lock(vo, target_tasklock, qnode0);

	/* Second pass: actual work with lock held */
	for_each_process_in_target(p, symbols[0]->st_address, vo)
	{
		struct mm_struct *mm = (struct mm_struct *)tgva_to_virt(
			(unsigned long)p->mm, vo);
		if (mm) {
			unsigned long index;
			struct vm_area_struct *vma;
			pr_crit("########### PID %d (%s)\n", p->pid, p->comm);
			obs_for_each_vma(vma, mm, index, vo) {
				unsigned long start = vma->vm_start;
				unsigned long end = vma->vm_end;
				unsigned long flags = vma->vm_flags;
				pr_crit("###########\tVMA: start=0x%lx, end=0x%lx, flags=0x%lx\n",
				       start, end, flags);
			}
		} else {
			pr_crit("########### PID %d (%s): no mm (kernel thread)\n",
				p->pid, p->comm);
		}
	}
	obs_qrspin_unlock(vo, target_tasklock);

	end_time = ktime_get_ns();
	pr_crit("#USECASE:VM_AREA_CHECK,%llu\n",
		(unsigned long long)(end_time - start_time));

	return 0;
}
