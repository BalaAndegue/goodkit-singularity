#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_vfs_hook.h>
#include <linux/proc_fs.h>
#include <linux/rbtree.h>
#include "../../../fs/proc/internal.h"

void print_proc_tree(struct proc_dir_entry *root, int depth, struct virtio_obs_transporter *vo);

void print_proc_tree(struct proc_dir_entry *root, int depth, struct virtio_obs_transporter *vo)
{
	struct rb_node *node;
	char indent[32];
	if (!root) {
		return;
	}
	// Parcours de l'arbre rouge-noir des sous-répertoires
	for (node = obs_rb_first(&root->subdir, vo); node;
	     node = obs_rb_next(node, vo)) {
		struct proc_dir_entry *entry =
			rb_entry(node, struct proc_dir_entry, subdir_node);
		// Affichage avec indentation selon la profondeur
		/* for (int i = 0; i < depth; i++)
    printk(KERN_CONT "  "); */

		memset(indent, ' ', sizeof(indent));
		indent[depth * 2] = '\0';
		printk(KERN_CRIT "%s%s (uid: %d, gid: %d, mode:%d)\n", indent,
		       (char *)tgva_to_virt((unsigned long)entry->name, vo),
		       entry->uid.val, entry->gid.val, entry->mode);

		// Vérifie si c'est un répertoire pour récursion
		if (S_ISDIR(entry->mode) && entry->subdir.rb_node) {
			print_proc_tree(entry, depth + 1, vo);
		}
	}
}

int run_use_case_vfs_hook(struct virtio_obs_transporter *vo, int loop)
{
	char *names[] = {"init_task", "proc_root"};
	struct symbol_entry **symbols;
	struct proc_dir_entry *proc_root_entry;
	int nb_sym = ARRAY_SIZE(names);
	int index;

	u64 start_time, end_time;
	do {
		/*find process related symbols */
		symbols = symbols_multilookup(names, nb_sym);
		for (index = 0; index < nb_sym; index++) {
			if (symbols[index]) {
			//	print_symbol(symbols[index]);
			} else {
				printk(KERN_CRIT
				       "############ symbol %s not found\n",
				       names[index]);
			}
		}

		start_time = ktime_get_ns();

		// target_init = (struct task_struct *)(tgva_to_virt(
		// 	symbols[0]->st_address, vo));
		proc_root_entry = (struct proc_dir_entry *)(tgva_to_virt(
			symbols[1]->st_address, vo));

		// proc_root_entry = tgva_to_virt(symbols[1]->st_address,
		// 			       vo); // racine de /proc
		// //print_proc_tree(proc_root_entry, 1, vo);

		//check that the proc_root_entry->proc_fops->read is in the kernel text range by getting proc_fops in the struct and translate it then take the read in the resulting structure
		struct file_operations *proc_fops =
			tgva_to_virt((u64)proc_root_entry->proc_dir_ops, vo);

		print_proc_tree(proc_root_entry, 2, vo);
		if (proc_fops) {
			void *read_func = proc_fops->iterate_shared;
			if (read_func) {
				if ((unsigned long)read_func >=
					    0xffffffff80000000 &&
				    (unsigned long)read_func <
					    0xffffffff9fffffff) {
					//printk(KERN_CRIT"proc_root_entry->proc_dir_ops->read is in the kernel text range\n");
				}
			}
		}

		end_time = ktime_get_ns();
		//pr_crit("#USECASE:PROC_FILE_OPS,%llu\n",
		//	(unsigned long long)(end_time - start_time));
		msleep(USECASE_LOOP_DELAY);

	} while (loop);
	return 0;
}
