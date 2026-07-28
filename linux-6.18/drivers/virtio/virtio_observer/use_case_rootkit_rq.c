#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_rootkit_rq.h>

int run_use_case_monitoring_runqueue(struct virtio_obs_transporter *vo)
{
	char *names[] = { "__per_cpu_offset", "runqueues", "qnodes" };
	struct symbol_entry **symbols;
	struct task_struct *curr_task, *task;
	struct rq *rq;
	struct rb_node *node;
	struct sched_entity *se;
	struct qnode *qnode;
	unsigned long *target_per_cpu_offset;
	int nb_sym = ARRAY_SIZE(names);
	int cpu = 0; /* Monitor CPU0 only */

	symbols = symbols_multilookup(names, nb_sym);
	if (!symbols) {
		pr_crit("########### Error: symbols_multilookup failed\n");
		return -ENOMEM;
	}

	target_per_cpu_offset =
		(unsigned long *)tgva_to_virt(symbols[0]->st_address, vo);

	rq = (struct rq *)tgva_to_virt(
		symbols[1]->st_address + target_per_cpu_offset[cpu], vo);

	qnode = (struct qnode *)tgva_to_virt(
		symbols[2]->st_address + target_per_cpu_offset[cpu], vo);

	pr_crit("########### Starting runqueue monitoring for CPU%d\n", cpu);

	while (1) {
		/* Acquire the runqueue lock */
		obs_queued_spin_lock(vo, &rq->__lock, qnode);

		/* Print nr_running (number of scheduled processes) */
		pr_crit("########### CPU%d: nr_running=%u, cfs_nr_queued=%u\n",
			cpu, rq->nr_running, rq->cfs.nr_queued);

		/* Get current task from rq->curr */
		if (rq->curr) {
			curr_task = (struct task_struct *)tgva_to_virt(
				(unsigned long)rq->curr, vo);
			pr_crit("########### CPU%d: current pid=%d name=%s\n",
				cpu, curr_task->pid, curr_task->comm);
		}

		/* cfs.curr is a sched_entity*, need container_of to get task_struct */
		if (rq->cfs.curr) {
			struct sched_entity *cfs_curr_se;
			cfs_curr_se = (struct sched_entity *)tgva_to_virt(
				(unsigned long)rq->cfs.curr, vo);
			/* Only get task if it's not a group entity */
			if (cfs_curr_se && !cfs_curr_se->my_q) {
				curr_task = container_of(
					cfs_curr_se, struct task_struct, se);
				pr_crit("########### CPU%d: CFS current pid=%d name=%s\n",
					cpu, curr_task->pid, curr_task->comm);
			} else if (cfs_curr_se && cfs_curr_se->my_q) {
				/* CFS current is a group entity - traverse its sub cfs_rq */
				struct cfs_rq *grp_cfs_rq;
				struct sched_entity *grp_curr_se;

				grp_cfs_rq = (struct cfs_rq *)tgva_to_virt(
					(unsigned long)cfs_curr_se->my_q, vo);

				pr_crit("########### CPU%d: CFS current is a group\n",
					cpu);

				/* Print the group's curr if it exists */
				if (grp_cfs_rq->curr) {
					grp_curr_se = (struct sched_entity *)
						tgva_to_virt(
							(unsigned long)
								grp_cfs_rq->curr,
							vo);
					if (grp_curr_se && !grp_curr_se->my_q) {
						curr_task = container_of(
							grp_curr_se,
							struct task_struct, se);
						pr_crit("###########\t-> current pid=%d name=%s\n",
							curr_task->pid,
							curr_task->comm);
					} else if (grp_curr_se &&
						   grp_curr_se->my_q) {
						pr_crit("###########\t-> current is nested group\n");
					}
				}

				/* Also traverse the group's rb_tree for queued tasks */
				if (grp_cfs_rq->tasks_timeline.rb_leftmost) {
					struct rb_node *grp_node;
					struct sched_entity *grp_se;

					grp_node = tgva_to_virt(
						(unsigned long)grp_cfs_rq
							->tasks_timeline
							.rb_leftmost,
						vo);

					while (grp_node) {
						grp_se = container_of(
							grp_node,
							struct sched_entity,
							run_node);
						if (!grp_se->my_q) {
							task = container_of(
								grp_se,
								struct task_struct,
								se);
							pr_crit("###########\t-> queued pid=%d name=%s\n",
								task->pid,
								task->comm);
						}
						grp_node = obs_rb_next(grp_node,
								       vo);
					}
				}
			}
		} else {
			pr_crit("########### CPU%d: CFS current is NULL\n",
				cpu);
		}

		/* Traverse the CFS rb_tree using rb_first and rb_next */
		node = rq->cfs.tasks_timeline.rb_leftmost ?
			       tgva_to_virt((unsigned long)rq->cfs
						    .tasks_timeline.rb_leftmost,
					    vo) :
			       NULL;

		if (!node) {
			pr_crit("########### CPU%d: CFS rb_tree is empty (curr not in tree)\n",
				cpu);
		}

		while (node) {
			se = container_of(node, struct sched_entity, run_node);

			if (!se->my_q) {
				/* This is a task, not a group entity */
				task = container_of(se, struct task_struct, se);
				pr_crit("########### CPU%d rq: pid=%d name=%s\n",
					cpu, task->pid, task->comm);
			} else {
				/* This is a group entity - traverse its sub cfs_rq */
				struct cfs_rq *sub_cfs_rq;
				struct rb_node *sub_node;
				struct sched_entity *sub_se;
				sub_cfs_rq = (struct cfs_rq *)tgva_to_virt(
					(unsigned long)se->my_q, vo);

				pr_crit("########### CPU%d: CFS current is a group\n",
					cpu);

				/* Print group's current if exists */
				if (sub_cfs_rq->curr) {
					struct sched_entity *sub_curr_se;
					sub_curr_se = (struct sched_entity *)
						tgva_to_virt(
							(unsigned long)
								sub_cfs_rq->curr,
							vo);
					if (sub_curr_se && !sub_curr_se->my_q) {
						task = container_of(
							sub_curr_se,
							struct task_struct, se);
						pr_crit("###########\t-> current pid=%d name=%s\n",
							task->pid, task->comm);
					}
				}

				/* Traverse group's rb_tree for queued tasks */
				sub_node =
					sub_cfs_rq->tasks_timeline.rb_leftmost ?
						tgva_to_virt(
							(unsigned long)sub_cfs_rq
								->tasks_timeline
								.rb_leftmost,
							vo) :
						NULL;

				while (sub_node) {
					sub_se = container_of(
						sub_node, struct sched_entity,
						run_node);

					if (!sub_se->my_q) {
						task = container_of(
							sub_se,
							struct task_struct, se);
						pr_crit("###########\t-> queued pid=%d name=%s\n",
							task->pid, task->comm);
					}

					sub_node = obs_rb_next(sub_node, vo);
				}
			}

			/* Move to next node in the tree (in-order traversal) */
			node = obs_rb_next(node, vo);
		}

		/* Release lock so target can use it */
		obs_queued_spin_unlock(vo, &rq->__lock);

		/* Relax and give time to the target to acquire the lock */
		//cpu_relax();
		udelay(1000); /* Sleep for 1ms before next check */
	}

	kfree(symbols);
	return 0;
}
