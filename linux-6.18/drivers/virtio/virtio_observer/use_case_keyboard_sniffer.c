#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_keyboard_sniffer.h>
#include <linux/timekeeping.h>



int run_use_case_keyboard_sniffer(struct virtio_obs_transporter* vo) {
  char* names[] = {"keyboard_notifier_list","__per_cpu_offset","qnodes"};
  struct symbol_entry** symbols;
  struct atomic_notifier_head* knl;
  struct notifier_block* nb;
  unsigned long* target_per_cpu_offset;
  struct qnode* qnodes_vcpu0;
  int nb_sym = ARRAY_SIZE(names);

  symbols = symbols_multilookup(names, nb_sym);
  knl = (struct atomic_notifier_head*)(tgva_to_virt(symbols[0]->st_address, vo));
  target_per_cpu_offset = (unsigned long*) tgva_to_virt(symbols[1]->st_address, vo);
  qnodes_vcpu0 = (struct qnode*) tgva_to_virt(symbols[2]->st_address + target_per_cpu_offset[0], vo);
  obs_queued_spin_lock(vo, (struct raw_spinlock *) &knl->lock, qnodes_vcpu0);
  nb = (struct notifier_block*) tgva_to_virt((unsigned long)knl->head, vo);
  while(nb) {
    unsigned long func_addr = (unsigned long) nb->notifier_call;
    if (func_addr >= 0xffffffff80000000 && func_addr < 0xffffffff9fffffff) {
	    printk(KERN_CRIT
		   "Keyboard notifier function address: %p, priority: %d\n",
		   nb->notifier_call, nb->priority);
    } else {
	    printk(KERN_CRIT
		   "The keyboard notifier function address %p is NOT in the kernel text range\n",
		   nb->notifier_call);
    }
    nb = (struct notifier_block*) tgva_to_virt((unsigned long)nb->next, vo);
  }
  obs_queued_spin_unlock(vo,(struct raw_spinlock *) &knl->lock);
  pr_crit("########### Keyboard notifier list end\n");
  return 0;
}
