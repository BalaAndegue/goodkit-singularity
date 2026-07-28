#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_afinfo_operation.h>
#include <linux/timekeeping.h>
int run_use_case_afinfo_operation(struct virtio_obs_transporter* vo) {
  //PROCESS LIST STRUCTS
  struct seq_operations* target_init;
  //RUNQUEUES STRUCTS
  char* names[] = {"tcp4_seq_ops"};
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
  target_init = (struct seq_operations*)(tgva_to_virt(symbols[0]->st_address, vo));
  
  //testing if the show is in the kernel text section
  if ((unsigned long)target_init->show < 0xffffffff80000000UL || (unsigned long)target_init->show > 0xffffffff9fffffffUL) {
    end_time = ktime_get_ns();
    printk(KERN_CRIT "############ target_init->show is at %px\n", target_init->show);
  } else {
    end_time = ktime_get_ns();
    printk(KERN_CRIT "############ target_init->show is NULL\n");
  }
  pr_crit("#USECASE:AFINFO_OPERATION,%llu\n", (unsigned long long)(end_time - start_time));

  return 0;

}
