#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_open_file_list.h>
#include <linux/fdtable.h>

int run_use_case_open_file_list(struct virtio_obs_transporter* vo) {
  char* names[] = {"init_task", "qnodes", "tasklist_lock", "__per_cpu_offset"};
  struct symbol_entry** symbols;
  struct task_struct* p;
  unsigned long* target_per_cpu_offset;
  rwlock_t *target_tasklock;
  struct qnode *qnode0;
  int nb_sym = ARRAY_SIZE(names);

  symbols = symbols_multilookup(names, nb_sym);
  target_per_cpu_offset = (unsigned long *)tgva_to_virt(symbols[3]->st_address, vo);
  qnode0 = (struct qnode *)tgva_to_virt(symbols[1]->st_address + target_per_cpu_offset[0], vo);
  target_tasklock = (rwlock_t *)tgva_to_virt(symbols[2]->st_address, vo);
  
  mdelay(15000);
  
  obs_qrspin_lock(vo, target_tasklock, qnode0);
  for_each_process_in_target(p, symbols[0]->st_address, vo) {
    struct files_struct* files = (struct files_struct*) tgva_to_virt((unsigned long)p->files, vo);
    pr_crit("########### PID %d (%s)\n", p->pid, p->comm);
    if (files) {
      struct fdtable* fdt = (struct fdtable*) tgva_to_virt((unsigned long)files->fdt, vo);
      if (fdt) {
        unsigned int max_fds = fdt->max_fds;
        unsigned int i;
        struct file** fd_array = (struct file**) tgva_to_virt((unsigned long)fdt->fd, vo);
        if (fd_array) {
          for (i = 0; i < max_fds; i++) {
            if (fd_array[i]) {
              struct file* f = (struct file*) tgva_to_virt((unsigned long)fd_array[i], vo);
              if (f) {
                const struct path* path = &f->f_path;
                if (path) {
                  struct dentry* dentry = (struct dentry*) tgva_to_virt((unsigned long)path->dentry, vo);
                  if (dentry) {
                    struct qstr d_name = dentry->d_name;
                    char* name = (char*) tgva_to_virt((unsigned long)d_name.name, vo);
                    if (name) {
                      pr_crit("###########\tFD %u: %s\n", i, name);
                    }
                  }
                }
              }
            }
          }
        } else {
          pr_crit("###########\tno fd_array\n");
        }
      } else {
        pr_crit("###########\tno fdtable\n");
      }
    } else {
      pr_crit("###########\tno files_struct (kernel thread)\n");
    }
  }
  obs_qrspin_unlock(vo, target_tasklock);

  return 0;
}
