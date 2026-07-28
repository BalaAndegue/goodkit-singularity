#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_rootkit_singularity.h>
#include <linux/timekeeping.h>
#include <linux/string.h>

/*
 * Use case Singularity — détection out-of-VM du rootkit LKM MatheuZSecurity.
 *
 * Singularity cache les processus via filtrage getdents/proc (pas unlink de
 * la task list). L'observer voit donc encore les PIDs cachés en marchant
 * for_each_process_in_target — écart classique in-guest vs VMI.
 *
 * Modes (args->mode) :
 *   0 : énumération des processus cible (échantillon)
 *   1 : heuristiques Singularity (comm suspects, masquerade kworker, PF_INVISIBLE)
 *   2 : recherche d'un PID précis (args->target_pid) + modules "singularity"
 */

#ifndef PF_INVISIBLE
#define PF_INVISIBLE 0x10000000
#endif

static bool comm_matches(const char *comm, const char *needle)
{
	return comm && needle && strstr(comm, needle) != NULL;
}

static bool is_comm_suspicious(const char *comm)
{
	int i;

	if (!comm || comm[0] == '\0')
		return true;

	for (i = 0; comm[i] != '\0' && i < TASK_COMM_LEN; i++) {
		if (comm[i] < 32 || comm[i] > 126)
			return true;
	}

	/* Signatures / patterns Singularity (README + hiding_directory_def.h) */
	if (comm_matches(comm, "singularity") ||
	    comm_matches(comm, "zer0t") ||
	    comm_matches(comm, "matheuz") ||
	    comm_matches(comm, "obliviate"))
		return true;

	/* Reverse shell ICMP masqué en [kworker/0:1] */
	if (!strcmp(comm, "[kworker/0:1]") || !strcmp(comm, "kworker/0:1"))
		return true;

	return false;
}

static int scan_modules_for_singularity(struct virtio_obs_transporter *vo)
{
	char *names[] = { "modules" };
	struct symbol_entry **symbols;
	struct list_head *head, *pos;
	struct module *mod;
	int found = 0;

	symbols = symbols_multilookup(names, 1);
	if (!symbols || !symbols[0]) {
		pr_info("[Singularity] symbol 'modules' not found\n");
		kfree(symbols);
		return -ENOENT;
	}

	head = tgva_to_virt(symbols[0]->st_address, vo);
	if (!head) {
		pr_info("[Singularity] failed to translate modules list\n");
		kfree(symbols);
		return -EFAULT;
	}

	/*
	 * Walk list_head of modules (same kernel layout as observer).
	 * After ~5s Singularity se retire de cette liste — un miss n'implique
	 * pas l'absence du rootkit.
	 */
	for (pos = tgva_to_virt((unsigned long)head->next, vo);
	     pos && pos != head;
	     pos = tgva_to_virt((unsigned long)pos->next, vo)) {
		mod = container_of(pos, struct module, list);
		if (!mod)
			break;
		pr_info("[Singularity] module: %s\n", mod->name);
		if (strstr(mod->name, "singularity") ||
		    strstr(mod->name, "obliviate")) {
			pr_crit("[Singularity] DETECTED module name=%s\n",
				mod->name);
			found = 1;
		}
	}

	kfree(symbols);
	return found;
}

int run_use_case_monitoring_singularity(struct virtio_obs_transporter *vo,
					struct observer_use_case_args *args)
{
	struct task_struct *p;
	char *names[] = { "init_task", "qnodes", "tasklist_lock",
			  "__per_cpu_offset", "nr_cpu_ids" };
	struct symbol_entry **symbols;
	unsigned long *target_per_cpu_offset;
	rwlock_t *target_tasklock;
	struct qnode *qnode0;
	unsigned int nr_cpu_ids;
	int nb_sym = ARRAY_SIZE(names);
	int i;
	int total = 0;
	int shown = 0;
	const int max_show = 32;
	int target_pid = 0;
	int mode = 0;
	int flags = 0;
	int found_pid = 0;
	int suspicious = 0;
	int mod_hit = 0;
	char target_comm[TASK_COMM_LEN];

	if (args) {
		target_pid = (int)args->target_pid;
		mode = (int)args->mode;
		flags = (int)args->flags;
	}

	memset(target_comm, 0, sizeof(target_comm));

	pr_crit("[Singularity] start monitoring (target_pid=%d, mode=%d, flags=0x%x)\n",
		target_pid, mode, flags);

	symbols = symbols_multilookup(names, nb_sym);
	if (!symbols) {
		pr_crit("[Singularity] symbols_multilookup failed\n");
		return -ENOMEM;
	}
	for (i = 0; i < nb_sym; i++) {
		if (!symbols[i]) {
			pr_crit("[Singularity] symbol '%s' not found\n",
				names[i]);
			kfree(symbols);
			return -EINVAL;
		}
	}

	nr_cpu_ids =
		*((unsigned int *)tgva_to_virt(symbols[4]->st_address, vo));
	(void)nr_cpu_ids;

	target_per_cpu_offset =
		(unsigned long *)tgva_to_virt(symbols[3]->st_address, vo);
	if (!target_per_cpu_offset) {
		pr_crit("[Singularity] failed to translate __per_cpu_offset\n");
		kfree(symbols);
		return -EFAULT;
	}

	qnode0 = (struct qnode *)tgva_to_virt(
		symbols[1]->st_address + target_per_cpu_offset[0], vo);
	target_tasklock = (rwlock_t *)tgva_to_virt(symbols[2]->st_address, vo);
	if (!qnode0 || !target_tasklock) {
		pr_crit("[Singularity] failed to translate lock symbols\n");
		kfree(symbols);
		return -EFAULT;
	}

	obs_qrspin_lock(vo, target_tasklock, qnode0);
	for_each_process_in_target(p, symbols[0]->st_address, vo) {
		if (!p)
			continue;

		total++;

		if (mode == 0 && shown < max_show) {
			pr_info("[Singularity] pid=%d comm=%s flags=0x%x\n",
				p->pid, p->comm, p->flags);
			shown++;
		}

		if (mode == 1) {
			if ((p->flags & PF_INVISIBLE) ||
			    is_comm_suspicious(p->comm)) {
				pr_crit("[Singularity] suspicious pid=%d comm=%s flags=0x%x\n",
					p->pid, p->comm, p->flags);
				suspicious++;
			}
		}

		if (target_pid > 0 && p->pid == target_pid) {
			strncpy(target_comm, p->comm, TASK_COMM_LEN - 1);
			found_pid = 1;
		}
	}
	obs_qrspin_unlock(vo, target_tasklock);

	pr_crit("[Singularity] total target processes observed: %d\n", total);

	if (mode == 1 || mode == 2 || (flags & 0x1)) {
		mod_hit = scan_modules_for_singularity(vo);
		if (mod_hit < 0)
			mod_hit = 0;
	}

	if (mode == 1)
		pr_crit("[Singularity] suspicious processes: %d, module_hit=%d\n",
			suspicious, mod_hit);

	if (target_pid > 0) {
		if (found_pid)
			pr_crit("[Singularity] target pid %d FOUND in task list (comm=%s) — visible to VMI\n",
				target_pid, target_comm);
		else
			pr_crit("[Singularity] target pid %d NOT in task list\n",
				target_pid);
	}

	kfree(symbols);

	/* Non-zero = activité suspecte détectée */
	return (suspicious || mod_hit || (target_pid > 0 && found_pid && mode == 2)) ?
		       1 :
		       0;
}
