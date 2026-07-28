#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_rootkit_m.h>
#include <linux/timekeeping.h>

static const struct latch_tree_ops mod_tree_ops_obs = {
	.less = mod_tree_less_obs,
	.comp = mod_tree_comp_obs,
};

struct module *mod_find_observer(unsigned long addr,
				 unsigned long mod_tree_taddr,
				 struct virtio_obs_transporter *vo)
{
	struct latch_tree_node *ltn;
	struct mod_tree_node *mtn;
	struct mod_tree_root *mod_tree;
	printk(KERN_CRIT
	       "%s: Looking for the module that contains the address : %lx,",
	       __func__, addr);
	mod_tree = tgva_to_virt(mod_tree_taddr,
				vo); // Traduire la structure avant tout accès
	/* printk(KERN_CRIT "verification mod_tree addr min : %lx, max  %lx\n",
	       mod_tree->addr_min, mod_tree->addr_max); */
	ltn = latch_tree_find_observer((void *)addr, &mod_tree->root,
				       &mod_tree_ops_obs, vo);
	if (!ltn)
		return NULL;

	mtn = container_of(ltn, struct mod_tree_node, node);
	return tgva_to_virt((unsigned long)(mtn->mod), vo);
}

void list_all_modules(struct mod_tree_root *mod_tree_taddr,
		      struct virtio_obs_transporter *vo)
{
	struct rb_node *node;
	struct latch_tree_node *ltn;
	struct mod_tree_node *mtn;
	struct module *mod;
	struct mod_tree_root *mod_tree;
	unsigned int seq, idx;
	// Traduire la structure racine du mod_tree
	mod_tree = tgva_to_virt((unsigned long)mod_tree_taddr, vo);
	printk(KERN_CRIT
	       "-------------------Here is the list of modules-----------------------\n");
	if (!mod_tree) {
		printk(KERN_ERR
		       "list_all_modules: Failed to translate mod_tree\n");
		return;
	}

	seq = raw_read_seqcount_latch(&(mod_tree->root.seq));
	//printk(KERN_CRIT "seq in latch_tree_find_observer %d\n", seq);
	idx = seq & 1;

	// Récupérer le premier nœud (le plus petit)
	node = mod_tree->root.tree[idx].rb_node;
	if (!node) {
		printk(KERN_INFO "list_all_modules: No modules found\n");
		return;
	}

	// Trouver le nœud le plus à gauche (le premier dans l'ordre croissant)
	while (node) {
		struct rb_node *left = ((struct rb_node *)tgva_to_virt(
						(unsigned long)node, vo))
					       ->rb_left;
		if (!left)
			break;

		node = left;
	}

	// Parcourir tous les nœuds avec rb_next()

	node = tgva_to_virt((unsigned long)node, vo);
	while (node) {
		if (!node) {
			printk(KERN_ERR
			       "list_all_modules: Failed to translate node\n");
			return;
		}

		ltn = __lt_from_rb_observer(node, idx);
		mtn = container_of(ltn, struct mod_tree_node, node);
		if (mtn->mod == NULL) {
			printk(KERN_CRIT "############ the module is null\n");
			return;
		}
		mod = tgva_to_virt((unsigned long)mtn->mod,
				   vo); // Traduire le module

		if (mod)
			printk(KERN_CRIT "Module: %s at %lx\n", mod->name,
			       __mod_tree_val_obs(ltn));
		else
			printk(KERN_CRIT
			       "list_all_modules: Failed to translate module\n");

		// Passer au prochain nœud via rb_next()
		//FIXME corriger ceci
		node = obs_rb_next(node, vo);
		//node = tgva_to_virt(obs_rb_next(translated_node), vo);
	}
}

int run_use_case_monitoring_modules(struct virtio_obs_transporter *vo,int loop)
{
	struct module *mod = NULL;

	unsigned long *syscall_table;
	char *names[] = { "sys_call_table",
			  "modules",
			  "mod_tree",
			  "__x64_sys_getdents",
			  "__x64_sys_getdents64",
			  "__x64_sys_kill",
			  "module_mutex" };
	struct symbol_entry **symbols;
	int nb_sym = 7;
	int table_poll_size = 300;
	int index;
	u64 syscall_start_time, syscall_end_time;
	u64 modules_start_time, modules_end_time;
	/*find process related symbols */
	syscall_start_time = ktime_get_ns();
	symbols = symbols_multilookup(names, nb_sym);
	for (index = 0; index < nb_sym; index++) {
		if (symbols[index]) {
			print_symbol(symbols[index]);
		} else {
			pr_crit("############ symbol %s not found\n",
				names[index]);
		}
	}
	do {
		syscall_start_time = ktime_get_ns();
		syscall_table = (unsigned long *)tgva_to_virt(
			symbols[0]->st_address, vo);
		for (index = 0; index < table_poll_size; index++) {
			pr_crit("[%d] syscall func addr: 0x%lx \n", index,
				syscall_table[index]);
		}
		syscall_end_time = ktime_get_ns();
		//pr_crit("#USECASE:SYSCALL_TABLE,%llu\n",
		//	(unsigned long long)(syscall_end_time -
		//			     syscall_start_time));

		modules_start_time = ktime_get_ns();
		list_for_each_entry_rcu_target(mod, symbols[1]->st_address,
					       list, vo)
		{
		//	pr_crit(" Module: %s, Base: 0x%lx, Size: %ld",
		//		mod->name, mod->core_layout.base,
		//		mod->core_layout.size);
		}
		modules_end_time = ktime_get_ns();
		//pr_crit("#USECASE:MODULES_LIST,%llu\n",
		//	(unsigned long long)(modules_end_time -
		//			     modules_start_time));
		msleep(USECASE_LOOP_DELAY);
	} while (loop);
	return 0;
}

// code a garder askip ça permet d'explorer d'autre state
/* 
int run_use_case_monitoring_modules(struct virtio_obs_transporter* vo) {
	struct module *modules, *mod=NULL, *mod_translated;
	struct rb_node* node, *node2;
    unsigned int rootkit_found = 0;

	struct mutex* module_mutex;
	unsigned long* syscall_table;
	char* names[] = {"sys_call_table", "modules", "mod_tree", "__x64_sys_getdents", 
    "__x64_sys_getdents64", "__x64_sys_kill", "module_mutex"};
	unsigned long addr1 = 0, addr2 = 0, addr3 = 0;
	struct symbol_entry** symbols;
	int nb_sym = 7;
	int index;
	symbols = symbols_multilookup(names, nb_sym);
	for (index = 0; index < nb_sym; index++) {
		if (symbols[index]) {
			print_symbol(symbols[index]);
		} else {
			printk(KERN_CRIT "############ symbol %s not found\n", names[index]);
		}
	}

	module_mutex = (struct mutex*) tgva_to_virt(symbols[6]->st_address,vo);
	syscall_table = (unsigned long*) tgva_to_virt(symbols[0]->st_address, vo);
	#define __NR_getdents 78
	#define __NR_getdents64 217
	#define __NR_kill 62
	printk(KERN_CRIT "############ ------------- ROOTKIT DETECTION VIA SYSCALLS ------------------ \n");
	modules = container_of((struct list_head*)tgva_to_virt((__u64)(((struct list_head*) tgva_to_virt((__u64)(symbols[1]->st_address), vo))->next),vo),struct module, list);
	printk(KERN_CRIT "theoretical addresses of getdents : %lx, getdents64 : %lx and kill : %lx", symbols[3]->st_address, symbols[4]->st_address, symbols[5]->st_address);
	printk(KERN_CRIT "############ syscall table virtual address in observer 0x%lx, virtual in target 0x%lx, physical address in target 0x%lx", syscall_table,symbols[0]->st_address, virt_to_phys((void*)(symbols[0]->st_address)));
	printk(KERN_CRIT "############ syscall table getdents 0x%lx\n", syscall_table[__NR_getdents]);
	addr1 = symbols[3]->st_address;
	printk(KERN_CRIT "############ syscall table getdents64 0x%lx\n", syscall_table[__NR_getdents64]);
	addr2 = symbols[4]->st_address;
	printk(KERN_CRIT "############ syscall table kill 0x%lx\n", syscall_table[__NR_kill]);
	addr3 = symbols[5]->st_address;

	printk(KERN_CRIT
	       "############ ------------- PRINTING THE MODULES ------------------ \n");
	printk(KERN_CRIT "############ Monitoring the syscalls table...\n");

	for (index = 0; index < 300000; index++) {
		if (addr1 != syscall_table[__NR_getdents]) {
			rootkit_found = 1;
			printk(KERN_CRIT
			       "############ ROOTKIT DETECTED : getdents syscall has been modified to 0x%lx\n",
			       syscall_table[__NR_getdents]);
			printk(KERN_CRIT
			       "	################ MOD TREE VERSION ########################################\n");
			mod = mod_find_observer(syscall_table[__NR_getdents],
						symbols[2]->st_address, vo);
			if (mod) {
				printk(KERN_CRIT
				       "	Culprit Module name : %s, Module base : 0x%lx, Module size : %d\n",
				       mod->name, mod->core_layout.base,
				       mod->core_layout.size);
			} else {
				printk(KERN_CRIT
				       "	Culprit Module not found\n");
			}
			list_all_modules(symbols[2]->st_address, vo);

			printk(KERN_CRIT
			       "\n	############### MODULES LIST VERSION ########################################");
			list_for_each_entry_rcu_target(
				mod, symbols[1]->st_address, list, vo)
			{
				if (syscall_table[__NR_getdents] >=
					    mod->core_layout.base &&
				    syscall_table[__NR_getdents] <
					    mod->core_layout.base +
						    mod->core_layout.size) {
					printk(KERN_CRIT
					       "	[INFO] Culprit module\n");
					printk(KERN_CRIT
					       "     	Module: %s, Base: 0x%lx, Size: %ld",
					       mod->name, mod->core_layout.base,
					       mod->core_layout.size);
					break;
				}
			}

		} 
		if (addr2 != syscall_table[__NR_getdents64]) {
			rootkit_found = 1;
			printk(KERN_CRIT
			       "\n\n############ ROOTKIT DETECTED : getdents64 syscall has been modified to 0x%lx\n",
			       syscall_table[__NR_getdents64]);
			printk(KERN_CRIT
			       "	################ MOD TREE VERSION ########################################");
			mod = mod_find_observer(syscall_table[__NR_getdents64],
						symbols[2]->st_address, vo);
			if (mod) {
				printk(KERN_CRIT
				       "	Culprit Module name : %s, Module base : 0x%lx, Module size : %d\n",
				       mod->name, mod->core_layout.base,
				       mod->core_layout.size);
			} else {
				printk(KERN_CRIT
				       "	Culprit Module not found\n");
			}
			list_all_modules(symbols[2]->st_address, vo);

			printk(KERN_CRIT
			       "\n	################ MODULES LIST VERSION ########################################");
			list_for_each_entry_rcu_target(
				mod, symbols[1]->st_address, list, vo)
			{
				if (syscall_table[__NR_getdents64] >=
					    mod->core_layout.base &&
				    syscall_table[__NR_getdents64] <
					    mod->core_layout.base +
						    mod->core_layout.size) {
					printk(KERN_CRIT
					       "	[INFO] Culprit module\n");
					printk(KERN_CRIT
					       "     	Module: %s, Base: 0x%lx, Size: %ld",
					       mod->name, mod->core_layout.base,
					       mod->core_layout.size);
					break;
				}
			}

		}
		if (addr3 != syscall_table[__NR_kill]) {
			rootkit_found = 1;
			printk(KERN_CRIT
			       "\n\n############ ROOTKIT DETECTED : kill syscall has been modified to 0x%lx\n",
			       syscall_table[__NR_kill]);
			printk(KERN_CRIT
			       "	################ MOD TREE VERSION ########################################");
			mod = mod_find_observer(syscall_table[__NR_kill],
						symbols[2]->st_address, vo);
			if (mod) {
				printk(KERN_CRIT
				       "	Culprit Module name : %s, Module base : 0x%lx, Module size : %d\n",
				       mod->name, mod->core_layout.base,
				       mod->core_layout.size);
			} else {
				printk(KERN_CRIT
				       "	Culprit Module not found\n");
			}
			list_all_modules(symbols[2]->st_address, vo);

			printk(KERN_CRIT
			       "\n	################ MODULES LIST VERSION ########################################");
			list_for_each_entry_rcu_target(
				mod, symbols[1]->st_address, list, vo)
			{
				if (syscall_table[__NR_kill] >=
					    mod->core_layout.base &&
				    syscall_table[__NR_kill] <
					    mod->core_layout.base +
						    mod->core_layout.size) {
					printk(KERN_CRIT
					       "	[INFO] Culprit module\n");
					printk(KERN_CRIT
					       "     	Module: %s, Base: 0x%lx, Size: %ld",
					       mod->name, mod->core_layout.base,
					       mod->core_layout.size);
					break;
				}
			}
		} else {
			//printk(KERN_CRIT "############ kill syscall is safe\n");
		}

		if (rootkit_found) {
			printk(KERN_CRIT
			       "Rootkit scan termination : Rootkit detected \n");
			return 0;
		}
		udelay(100);
	}
    printk(KERN_CRIT "Rootkit scan termination : Nothing detected \n");
    printk(KERN_CRIT "############ kill syscall is safe\n");
    printk(KERN_CRIT "############ getdents syscall is safe\n");
    printk(KERN_CRIT "############ getdents64 syscall is safe\n");
    return 0;
} */
