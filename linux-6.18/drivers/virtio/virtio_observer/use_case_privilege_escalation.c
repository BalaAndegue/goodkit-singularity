#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_privilege_escalation.h>
#include <linux/proc_fs.h>

int run_use_case_privilege_escalation(struct virtio_obs_transporter* vo, unsigned long loop) {
  char *names[] = {"init_task", "qnodes", "tasklist_lock", "__per_cpu_offset"};
  struct symbol_entry** symbols;
  struct task_struct* p;
  struct qnode *qnode0;
  rwlock_t *target_tasklock;
  unsigned long *target_per_cpu_offset;
  struct cred* cred;
  int nb_sym = ARRAY_SIZE(names);

  symbols = symbols_multilookup(names, nb_sym);
  target_per_cpu_offset = (unsigned long *)tgva_to_virt(symbols[3]->st_address, vo);
  qnode0 = (struct qnode *)tgva_to_virt(symbols[1]->st_address + target_per_cpu_offset[0], vo);
  target_tasklock = (rwlock_t *)tgva_to_virt(symbols[2]->st_address, vo);

  obs_qrspin_lock(vo, target_tasklock, qnode0);
  for_each_process_in_target(p, symbols[0]->st_address, vo)
  {
    cred = (struct cred *)tgva_to_virt((unsigned long)READ_ONCE(p->cred), vo);
    if (!cred) {
      obs_qrspin_unlock(vo, target_tasklock);
      return 0;
    }
    pr_crit("########### PID %d (%s) before escalation: uid=%d gid=%d euid=%d egid=%d\n",
	    p->pid, p->comm, cred->uid.val, cred->gid.val, cred->euid.val,
	    cred->egid.val);
  }
  obs_qrspin_unlock(vo, target_tasklock);

  return 0;
}
// TODO Print calculus of time
  // pr_crit("#USECASE:CREDENTIAL_LIST,%llu\n",
