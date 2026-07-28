#ifndef _LINUX_VIRTIO_OBSERVER_DEBUGER_H
#define _LINUX_VIRTIO_OBSERVER_DEBUGER_H
#include <linux/types.h>

enum request{
	walk_virt_to_phys,
	iopressure,
	read,
	write,
	nop,
};

enum state{
	request,
	done,
};

struct mm_debuguer{
	enum state state;
	enum request command_id;
	void * question;
	u64 reponse;
};
extern struct mm_debuguer vmmobs_debug_shared;



// action demander read, write, ect voir enum
#define mm_dbg_action(action) remote_vmmobs_dbg->command_id = action;
// premier argument utiliser pour l'action demander
#define mm_dbg_question(arg) remote_vmmobs_dbg->question = (void*)arg;
// réponse de l'action, peut contenire un argument suplémentaire en fonction de l'action
#define mm_dbg_answer remote_vmmobs_dbg->reponse
// quand on a fini de craft la requette on la soumet a la guest
#define mm_dbg_submit remote_vmmobs_dbg->state = request;
// attente "passive" de la réponse 
#define mm_dbg_wait while (remote_vmmobs_dbg->state == request) schedule();	

// wrapper pour submint wait
#define mm_dbg_sub_and_wait mm_dbg_submit mm_dbg_wait;

// wrapper pour l'init
#define mm_dbg_init	struct mm_debuguer * remote_vmmobs_dbg = (struct mm_debuguer* )(direct_tgva_to_virt((u64)&vmmobs_debug_shared,vo)); mm_dbg_submit mm_dbg_wait;

#endif /* _LINUX_VIRTIO_OBSERVER_DEBUGER_H */
