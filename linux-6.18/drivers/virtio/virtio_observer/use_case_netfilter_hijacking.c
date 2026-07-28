#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_netfilter_hijacking.h>
#include <net/netns/netfilter.h>
#include <linux/netfilter.h>
#include <net/net_namespace.h>

static const char *hook_names[] = { "PRE_ROUTING", "LOCAL_IN", "FORWARD",
				    "LOCAL_OUT", "POST_ROUTING" };

int run_use_case_netfilter_hijacking(struct virtio_obs_transporter* vo) {
  char* names[] = {"init_net"};
  struct symbol_entry** symbols;
  struct nf_hook_entry* p;
  struct net* init_net;
  struct nf_hook_entries* hooks_ipv4;
  int nb_sym = ARRAY_SIZE(names), hook_type, index2;

  symbols = symbols_multilookup(names, nb_sym);
  init_net = (struct net*)(tgva_to_virt(symbols[0]->st_address, vo));
  pr_crit("Starting netfilter check\n");

  for (hook_type = 0; hook_type < NF_INET_NUMHOOKS; hook_type++) {
	  hooks_ipv4 = (struct nf_hook_entries *)tgva_to_virt(
		  (unsigned long)init_net->nf.hooks_ipv4[hook_type], vo);

	  if (!hooks_ipv4) {
		  pr_crit("########### Hook %s: no entries\n",
			  hook_names[hook_type]);
		  continue;
	  }

	  pr_crit("########### Hook %s: %d entries\n", hook_names[hook_type],
		  hooks_ipv4->num_hook_entries);

	  for (index2 = 0; index2 < hooks_ipv4->num_hook_entries; index2++) {
		  p = &hooks_ipv4->hooks[index2];
		  if ((unsigned long)p->hook >= 0xffffffff80000000 &&
		      (unsigned long)p->hook < 0xffffffff9fffffff) {
			  pr_crit("###########   [%d] NF hook function address: 0x%px\n",
				  index2, p->hook);
		  } else {
			  pr_crit("###########   [%d] The NF hook function address 0x%px is NOT in the kernel text range\n",
				  index2, p->hook);
		  }
	  }
  }
  pr_crit("########### Netfilter hooks list end\n");

  return 0;
}
