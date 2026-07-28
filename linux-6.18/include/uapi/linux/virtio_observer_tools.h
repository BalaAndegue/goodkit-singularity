#ifndef _LINUX_VIRTIO_OBSERVER_TOOLS_H
#define _LINUX_VIRTIO_OBSERVER_TOOLS_H
/* This header is BSD licensed so anyone can use the definitions to implement
 * compatible drivers/servers.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of IBM nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL IBM OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE. */
#include <linux/types.h>
#include <linux/virtio_types.h>
#include <linux/virtio_ids.h>
#include <linux/workqueue.h> 
#include <linux/module.h>
#include <linux/virtio_config.h>
#include <linux/gfp.h>
#include <linux/slab.h>
#include <linux/device.h>
#include <linux/pci.h>
#include <linux/cdev.h>
#include <linux/version.h>
#include <linux/mm.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/signal.h>
#include <linux/sched/task.h>
#include <linux/dma-map-ops.h>
#include <linux/rculist.h>
#include <linux/kernel.h>
#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_structs.h>
/* 
static __always_inline void obs_queued_spin_lock(struct virtio_obs_transporter *vo, raw_spinlock_t *raw, struct qnode *qnodes);
static __always_inline void obs_queued_spin_unlock(struct virtio_obs_transporter *vo, raw_spinlock_t *raw);
 */
//fOR RING BUFFER


#include <linux/types.h>
#include <linux/bitops.h>

#define USECASE_LOOP_DELAY 20

/*Handling symbol table */
struct symbol_entry* find_symbol_by_name(const char* name);
struct symbol_entry** symbols_multilookup(char** names, int name_count);
void print_all_symbols(void);
void print_symbol(struct symbol_entry* symbol);

struct symbol_entry* find_symbol_by_address(__u64 address);
__u64 calculate_total_symbol_size(void);

typedef unsigned long word_t;
enum { BITS_PER_WORD = sizeof(word_t) * 8 };

#define WORD_OFFSET(b) ((b) / BITS_PER_WORD)
#define BIT_OFFSET(b)  ((b) % BITS_PER_WORD)

//Structure that refers to a data stored in an observer ring buffer. data are always start at a  page offset

#define MAX_DATA_IN_RING_BUFFER 128
struct ring_entry {
	__u64 spage; //The starting page of the data refered by this entry.
	__u64 epage; //The ending page of the data referred by this entry. 
	__u64 size; //The size of the data referred by this entry.
};
typedef struct ring_entry rentry;
#define MAX_PATH_LEN 1024
char *obs_file_path(struct path *path, struct virtio_obs_transporter *vo,
		    char *buf, int buflen);
//structure to represent a ring buffer
struct ring_buffer {
	__u64 start; //represent the start of the buffer. Start == end means that the list is empty. Also, end +1 = start means that the ring is full.
	__u64 end; //the end of the buffer. Start == end means that the list is empty. Also, end +1 = start means that the ring is full.
	struct ring_entry entries[MAX_DATA_IN_RING_BUFFER]; //List of entries in ring buffer
	word_t bitmap[MAX_DATA_IN_RING_BUFFER/(sizeof(word_t)*8)];// Bitmap containing the number of pages to be accessed
	__u8 padding[984]; //The padding to ensure a 1 page fitting of the first part of the struct. the lenght epends on the max data in ring buffer.
	__u8* data; //pages that shall contain data
};

struct rbuffer_addr {
	__u64 ring_struct_addr; //Address of the ring buffer
	__u64 data_array_addr; //Starting address of the data array
	__u64 nb_data_pages; // The number of data pages
};

//Test whether or not there are new data in the ring
int is_new_ring_data(struct ring_buffer* ring);
int is_buffer_full(struct ring_buffer*ring);
// This writes in the bitmap that a given page has been used for data
int get_space_in_bitmap(struct ring_buffer*ring, struct ring_entry* entry, __u32 size);
// Build an entry struct of the ring 
int build_ring_entry(struct ring_buffer*entry);
// Write data in the ring buffer
int rbuffer_write(struct ring_buffer* ring, void* data, __u32 size);
// Read data from the ring buffer
int rbuffer_read(struct ring_buffer* ring, void* data, __u32* size);
// Reset entry in bitmap to specify that the space is free again. 
int reset_entry_in_bitmap(struct ring_buffer* ring, struct ring_entry* entry);
// Initialize ring buffer.
int init_ring_buffer(struct ring_buffer** ring/* , void** orig */);
// Destroy the ring buffer.
int destroy_ring_buffer(struct ring_buffer*ring, void* orig);

/*Translation helpers
*/
// The target memory region structure

#define MMIO_MEM_START 3489660928
#define FIRST_ADDRESS_PAST_32BITS 4294967296
#define START_KERNEL_MAP_TARGET 0xffffffff80000000UL
#define TARGET_PAGE_OFFSET 0xffff888000000000UL
#define VMMEMAP_END 0xffffeb0000000000UL

__u64 virt_to_tgpa(__u64 virt_addr, struct virtio_obs_transporter *vo);
void *tgpa_to_virt(__u64 tgpa, struct virtio_obs_transporter *vo);
/*vmalloc address handling */

static __always_inline unsigned long tgva_to_tgpa(unsigned long x)
{
	unsigned long y = x - START_KERNEL_MAP_TARGET;
	x = y + ((x > y) ? 0 : (START_KERNEL_MAP_TARGET - TARGET_PAGE_OFFSET));
	return x;
}

static __always_inline unsigned long tgpa_to_tgva(unsigned long x)
{
	// Calcul du décalage selon l'adresse physique
	unsigned long y = x - START_KERNEL_MAP_TARGET + TARGET_PAGE_OFFSET;

	// Application du décalage pour récupérer l'adresse virtuelle d'origine
	x = y + START_KERNEL_MAP_TARGET;
	return x;
}

#define direct_tgva_to_virt(tgva, vo) tgpa_to_virt(tgva_to_tgpa(tgva), vo)

#define virt_to_tgva(virt, vo) tgpa_to_tgva(virt_to_tgpa(virt, vo))

__u64 compute_total_regions_size(struct virtio_obs_transporter *vo);
//TODO fix the structures by building mine in order to translate as i understand the things
/*translation helpers */

void *target_vmemmap_to_tpa(unsigned long vaddr,
			    struct virtio_obs_transporter *vo);
void *tgva_to_virt(unsigned long vaddr, struct virtio_obs_transporter *vo);

/* Spinlock handling */

/* ---- PV (paravirt) spinlock support for observer ----
 *
 * When the target VM has CONFIG_PARAVIRT_SPINLOCKS, its spinlock slowpath
 * uses pv_wait/pv_kick to halt/wake vCPUs. The observer cannot issue
 * pv_kick (it's a hypercall local to the target's KVM instance). Instead,
 * at unlock time we detect _Q_SLOW_VAL, perform pv_unhash in the target's
 * memory, then release the lock. The halted vCPU will be woken by its
 * next timer tick (safe_halt re-enables IRQs before HLT) and will see
 * locked==0 on retry in pv_wait_head_or_lock.
 *
 * The observer always pretends to be CPU 0 of the target.
 */

#define _Q_SLOW_VAL (3U << _Q_LOCKED_OFFSET)
#define _Q_LOCKED_PENDING_MASK (_Q_LOCKED_MASK | _Q_PENDING_MASK)

#define OBS_GOLDEN_RATIO_64 0x61C8864680B583EBull
#define OBS_PV_HE_PER_LINE \
	4 /* SMP_CACHE_BYTES(64) / sizeof(pv_hash_entry)(16) */

/* Mirrors the target's struct pv_node (fits inside struct qnode) */
struct obs_pv_node {
	struct mcs_spinlock mcs;
	int cpu;
	__u8 state;
};

#define OBS_VCPU_RUNNING 0
#define OBS_VCPU_HALTED 1
#define OBS_VCPU_HASHED 2

/* Mirrors the target's struct pv_hash_entry */
struct obs_pv_hash_entry {
	struct qspinlock *lock; /* target-virtual pointer */
	struct obs_pv_node *node; /* target-virtual pointer */
};

/* Globals resolved at init from target kallsyms (defined in transporter) */
extern void *target_pv_lock_hash;
extern unsigned int target_pv_lock_hash_bits;
extern __u64 target_pv_lock_hash_tgva;

static __always_inline void clear_pending_set_locked(struct qspinlock *lock)
{
	WRITE_ONCE(lock->locked_pending, _Q_LOCKED_VAL);
}

static __always_inline void clear_pending(struct qspinlock *lock)
{
	WRITE_ONCE(lock->pending, 0);
}

static inline __pure struct mcs_spinlock *
grab_mcs_node(struct mcs_spinlock *base, int idx)
{
	return &((struct qnode *)base + idx)->mcs;
}

static __always_inline u32 xchg_tail(struct qspinlock *lock, u32 tail)
{
	return (u32)xchg_relaxed(&lock->tail, tail >> _Q_TAIL_OFFSET)
	       << _Q_TAIL_OFFSET;
}

static __always_inline void set_locked(struct qspinlock *lock)
{
	WRITE_ONCE(lock->locked, _Q_LOCKED_VAL);
}

#define obs_arch_mcs_spin_lock_contended_ex(l, lock) \
	do {                                         \
		int __cnt = 0;                       \
		while (!smp_load_acquire(l)) {       \
			cpu_relax();                 \
		}                                    \
	} while (0)

#define obs_arch_mcs_spin_lock_contended(l)    \
	do {                                   \
		int __cnt = 0;                 \
		while (!smp_load_acquire(l)) { \
			cpu_relax();           \
		}                              \
	} while (0)

#define obs_arch_mcs_spin_unlock_contended(l) smp_store_release((l), 1)

static inline __pure u32 encode_tail(int cpu, int idx)
{
	u32 tail;

	tail = (cpu + 1) << _Q_TAIL_CPU_OFFSET;
	tail |= idx << _Q_TAIL_IDX_OFFSET;

	return tail;
}

/*
 * obs_decode_tail - Decode a tail value to find the corresponding MCS node.
 *
 * In the kernel, decode_tail uses per_cpu_ptr to resolve any CPU's qnode.
 * The observer must do the same: the old tail in the lock may belong to
 * any target CPU, not just CPU 0.
 *
 * If the tail encodes CPU 0 (our identity), we use the local qnodes pointer.
 * Otherwise we compute the TGVA for that CPU's qnodes using
 * target_qnodes_tgva + target_per_cpu_offset[cpu] and translate it.
 */
static inline struct mcs_spinlock *
obs_decode_tail(u32 tail, struct qnode *qnodes,
		struct virtio_obs_transporter *vo)
{
	int cpu = (tail >> _Q_TAIL_CPU_OFFSET) - 1;
	int idx = (tail & _Q_TAIL_IDX_MASK) >> _Q_TAIL_IDX_OFFSET;

	if (cpu == 0) {
		/* Our own node (observer pretends to be CPU 0) */
		return &qnodes[idx].mcs;
	}

	/* Another target CPU's node — translate via per-cpu offset */
	{
		__u64 node_tgva =
			target_qnodes_tgva + target_per_cpu_offset[cpu];
		struct qnode *remote_qnodes =
			(struct qnode *)tgva_to_virt(node_tgva, vo);
		return &remote_qnodes[idx].mcs;
	}
}

/*
 * obs_pv_unhash - Remove a lock from the target's PV hash table.
 *
 * When a target vCPU is the queue head and can't acquire the lock by
 * spinning, it inserts itself into pv_lock_hash and sets lock->locked
 * to _Q_SLOW_VAL, then halts. At unlock, the lock owner must unhash
 * the entry before releasing, so the vCPU can cleanly reacquire.
 *
 * @lock: observer-virtual pointer to the qspinlock (in target memory)
 * @lock_tgva: the target-virtual address of the same qspinlock
 *             (needed because the hash table stores target-virtual pointers)
 * @vo: transporter for address translation
 *
 * We replicate the hash_ptr logic to find the entry, then NULL out he->lock.
 */
static __always_inline void obs_pv_unhash(struct qspinlock *lock,
					  unsigned long lock_tgva,
					  struct virtio_obs_transporter *vo)
{
	unsigned long hash, offset, mask;
	struct obs_pv_hash_entry *base;
	struct obs_pv_hash_entry *he;

	if (!target_pv_lock_hash || !target_pv_lock_hash_bits)
		return;

	base = (struct obs_pv_hash_entry *)target_pv_lock_hash;
	mask = (1U << target_pv_lock_hash_bits) - 1;

	/* Replicate hash_ptr: hash_64(lock_tgva, bits) */
	hash = (unsigned long)(lock_tgva * OBS_GOLDEN_RATIO_64) >>
	       (64 - target_pv_lock_hash_bits);

	/* Align to cacheline (PV_HE_PER_LINE entries) */
	hash &= ~((unsigned long)OBS_PV_HE_PER_LINE - 1);

	for (offset = 0; offset <= mask; offset++) {
		unsigned long idx = (hash + offset) & mask;

		he = &base[idx];

		/*
		 * he->lock is a target-virtual pointer. Compare it against
		 * the target-virtual address of our lock.
		 */
		if (READ_ONCE(he->lock) == (struct qspinlock *)lock_tgva) {
			WRITE_ONCE(he->lock, NULL);
			return;
		}
	}
	/* Entry not found — target may not be using PV, or race condition.
	 * This is not fatal: the vCPU will still wake on timer tick. */
}

/*
 * obs_pv_init_node - Initialize PV fields of our qnode so the target's
 * PV code can correctly interact with our node in the MCS queue.
 *
 * The target's pv_wait_node checks prev->state to decide whether to
 * wait early. By setting state = VCPU_RUNNING and cpu = 0, the target
 * sees a "running CPU 0" and won't trigger early waits based on us.
 */
static __always_inline void obs_pv_init_node(struct mcs_spinlock *node)
{
	struct obs_pv_node *pn = (struct obs_pv_node *)node;

	pn->cpu = 0;
	pn->state = OBS_VCPU_RUNNING;
}

/*
 * obs_pv_kick_node - Handle the case where next waiter is PV-halted.
 *
 * After we set next->locked = 1 (via obs_arch_mcs_spin_unlock_contended),
 * the next waiter might be in pv_wait_node with state == VCPU_HALTED.
 * Normally pv_kick_node does cmpxchg(state, HALTED, HASHED) + hash + kick.
 *
 * We can't do the kick, but we CAN advance the state to VCPU_HASHED.
 * This way when the vCPU wakes (timer tick), it sees VCPU_HASHED and
 * goes directly to pv_wait_head_or_lock without an extra sleep cycle.
 * If the vCPU was already running (state != HALTED), the cmpxchg fails
 * harmlessly and the vCPU proceeds normally.
 *
 * We also set _Q_SLOW_VAL in the lock and hash the entry, exactly as
 * the native pv_kick_node does, so that the target's unlock path
 * (which may be native __pv_queued_spin_unlock) works correctly.
 */
static __always_inline void obs_pv_kick_node(struct qspinlock *lock,
					     struct mcs_spinlock *node,
					     unsigned long lock_tgva,
					     struct virtio_obs_transporter *vo)
{
	struct obs_pv_node *pn = (struct obs_pv_node *)node;
	__u8 old_state = OBS_VCPU_HALTED;
	unsigned long hash, mask, offset;
	struct obs_pv_hash_entry *base, *he;

	if (!target_pv_lock_hash || !target_pv_lock_hash_bits)
		return;

	smp_mb__before_atomic();
	if (!try_cmpxchg_relaxed(&pn->state, &old_state, OBS_VCPU_HASHED))
		return; /* vCPU was running, it will see next->locked=1 */

	/*
	 * The vCPU was halted. Advance it to HASHED state.
	 * Now we must hash the lock so the target's __pv_queued_spin_unlock
	 * can find and unhash it when the *target* eventually unlocks
	 * (if our observer doesn't hold the lock, i.e., we're just
	 * passing through the MCS queue).
	 *
	 * Set _Q_SLOW_VAL in lock->locked to signal PV unlock path.
	 */
	WRITE_ONCE(lock->locked, _Q_SLOW_VAL);

	/* Insert into target's hash table */
	base = (struct obs_pv_hash_entry *)target_pv_lock_hash;
	mask = (1U << target_pv_lock_hash_bits) - 1;
	hash = (unsigned long)(lock_tgva * OBS_GOLDEN_RATIO_64) >>
	       (64 - target_pv_lock_hash_bits);
	hash &= ~((unsigned long)OBS_PV_HE_PER_LINE - 1);

	for (offset = 0; offset <= mask; offset++) {
		unsigned long idx = (hash + offset) & mask;
		struct qspinlock *expected = NULL;

		he = &base[idx];
		if (try_cmpxchg(&he->lock, &expected,
				(struct qspinlock *)lock_tgva)) {
			/*
			 * Store the node as a target-virtual pointer.
			 * CRITICAL: Write the TGVA of the node, not the
			 * observer address! The target will read he->node
			 * and interpret it as a target address.
			 */
			unsigned long pn_tgva =
				virt_to_tgva((unsigned long)pn, vo);
			WRITE_ONCE(he->node, (struct obs_pv_node *)pn_tgva);
			return;
		}
	}
	/* Hash table full — should not happen (4*nr_cpus entries).
	 * Not fatal: vCPU will wake on timer tick regardless. */
}

static __always_inline void
__obs_queued_spin_lock(struct virtio_obs_transporter *vo,
		       struct qspinlock *lock, struct qnode *qnodes,
		       unsigned long lock_tgva)
{
	unsigned int val = 0;

	/* Fast path */
	if (likely(atomic_try_cmpxchg_acquire(&lock->val, &val,
					      _Q_LOCKED_VAL))) {
		//pr_crit("#### OBS_LOCK [%lx]: acquired via FAST PATH\n",
		//	lock_tgva);
		return;
	}

	struct mcs_spinlock *prev, *next, *node;
	unsigned int old, tail;
	int idx;

	BUILD_BUG_ON(CONFIG_NR_CPUS >= (1U << _Q_TAIL_CPU_BITS));

#ifndef CONFIG_PARAVIRT

	/*
	 * Wait for in-progress pending->locked hand-overs with a bounded
	 * number of spins so that we guarantee forward progress.
	 *
	 * 0,1,0 -> 0,0,1
	 */
	if (val == _Q_PENDING_VAL) {
		int cnt = _Q_PENDING_LOOPS;
		val = atomic_cond_read_relaxed(
			&lock->val, (VAL != _Q_PENDING_VAL) || !cnt--);
	}

	/*
	 * If we observe any contention; queue.
	 */
	if (val & ~_Q_LOCKED_MASK) {
		goto queue;
	}

	/*
	 * trylock || pending
	 *
	 * 0,0,* -> 0,1,* -> 0,0,1 pending, trylock
	 */
	val = queued_fetch_set_pending_acquire(lock);

	/*
	 * If we observe contention, there is a concurrent locker.
	 *
	 * Undo and queue; our setting of PENDING might have made the
	 * n,0,0 -> 0,0,0 transition fail and it will now be waiting
	 * on @next to become !NULL.
	 */
	if (unlikely(val & ~_Q_LOCKED_MASK)) {
		if (!(val & _Q_PENDING_MASK))
			clear_pending(lock);
		goto queue;
	}

	/*
	 * We're pending, wait for the owner to go away.
	 *
	 * 0,1,1 -> 0,1,0
	 *
	 * This wait loop must be a load-acquire such that we match the
	 * store-release that clears the locked bit and create lock
	 * sequentiality; this is because not all
	 * clear_pending_set_locked() implementations imply full barriers.
	 *
	 * Note: if the target uses PV, the lock owner might write
	 * _Q_SLOW_VAL instead of _Q_LOCKED_VAL. We must also accept
	 * _Q_SLOW_VAL as "locked". The mask check handles this since
	 * _Q_SLOW_VAL (0x3) & _Q_LOCKED_MASK (0xff) != 0.
	 */
	if (val & _Q_LOCKED_MASK) {
		atomic_cond_read_acquire(&lock->val, !(VAL & _Q_LOCKED_MASK));
	}

	/*
	 * take ownership and clear the pending bit.
	 *
	 * 0,1,0 -> 0,0,1
	 */
	clear_pending_set_locked(lock);
	//pr_crit("#### OBS_LOCK [%lx]: PENDING PATH acquired\n", lock_tgva);
	return;

	/*
	 * End of pending bit optimistic spinning and beginning of MCS
	 * queuing.
	 */
queue:
#endif

	/* Register in target's vCPU0 qnodes (target always has CPU 0) */
	node = &qnodes[0].mcs;
	idx = node->count++;
	tail = encode_tail(0, idx);

	if (unlikely(idx >= 4)) {
		while (!queued_spin_trylock(lock))
			;
		//pr_crit("#### OBS_LOCK [%lx]: acquired via TRYLOCK SPIN (idx overflow)\n",
		//	lock_tgva);
		goto release;
	}

	node = grab_mcs_node(node, idx);

	node->locked = 0;
	node->next = NULL;

	/*
	 * Initialize PV fields so that target CPUs in pv_wait_node
	 * see us as a running CPU 0 and don't trigger spurious early waits.
	 */
	obs_pv_init_node(node);

	/*
	 * We touched a (possibly) cold cacheline in the per-cpu queue node;
	 * attempt the trylock once more in the hope someone let go while we
	 * weren't watching.
	 */
	if (queued_spin_trylock(lock)) {
		pr_crit("#### OBS_LOCK [%lx]: acquired via TRYLOCK (after node init)\n",
			lock_tgva);
		goto release;
	}

	/*
	 * Publish the updated tail.
	 * We have already touched the queueing cacheline; don't bother with
	 * pending stuff.
	 *
	 * p,*,* -> n,*,*
	 */
	old = xchg_tail(lock, tail);
	next = NULL;

	/*
	 * if there was a previous node; link it and wait until reaching the
	 * head of the waitqueue.
	 */
	if (old & _Q_TAIL_MASK) {
		prev = obs_decode_tail(old, qnodes, vo);

		/*
		 * Check if the prev is a "ghost" - a stale tail from a vCPU that
		 * already released or is halted. If the lock is free (no locked bit)
		 * and prev->locked indicates it already got the lock and released,
		 * we can try to acquire directly.
		 *
		 * This handles the case where:
		 * 1. A target vCPU entered the queue, acquired the lock, released it,
		 *    but left its tail in the lock (because someone was behind it).
		 * 2. That "someone behind" finished and cleared, but the tail remained.
		 * 3. Now we see a stale tail with no active waiter.
		 */
		val = atomic_read(&lock->val);
		if (!(val & _Q_LOCKED_PENDING_MASK)) {
			if (atomic_try_cmpxchg_acquire(&lock->val, &val,
						       _Q_LOCKED_VAL)) {
				//pr_crit("#### OBS_LOCK [%lx]: acquired via DIRECT (ghost prev)\n",
				//	lock_tgva);
				goto release;
			}
		}

		/* Link @node into the waitqueue.
		 * CRITICAL: Write the TGVA of node, not the observer address!
		 * The target will read prev->next and interpret it as a target address.
		 */
		unsigned long node_tgva = virt_to_tgva((unsigned long)node, vo);
		WRITE_ONCE(prev->next, (struct mcs_spinlock *)node_tgva);

		obs_arch_mcs_spin_lock_contended_ex(&node->locked, lock);

		/*
		 * While waiting for the MCS lock, the next pointer may have
		 * been set by another lock waiter. We optimistically load
		 * the next pointer & prefetch the cacheline for writing
		 * to reduce latency in the upcoming MCS unlock operation.
		 *
		 * CRITICAL: node->next contains a TGVA written by the target.
		 * We must translate it to an observer address before use.
		 */
		next = READ_ONCE(node->next);
		if (next) {
			next = (struct mcs_spinlock *)tgva_to_virt(
				(unsigned long)next, vo);
			prefetchw(next);
		}
	}

	/*
	 * we're at the head of the waitqueue, wait for the owner & pending to
	 * go away.
	 *
	 * *,x,y -> *,0,0
	 *
	 * This wait must use a load-acquire such that we match the
	 * store-release that clears the locked bit.
	 *
	 * In the PV case, lock->locked may be _Q_SLOW_VAL (0x3) rather
	 * than _Q_LOCKED_VAL (0x1). Both are non-zero and satisfy the
	 * _Q_LOCKED_PENDING_MASK check, so we correctly wait for them
	 * to be cleared.
	 */
	val = atomic_cond_read_acquire(&lock->val,
				       !(VAL & _Q_LOCKED_PENDING_MASK));

	/*
	 * claim the lock:
	 *
	 * n,0,0 -> 0,0,1 : lock, uncontended
	 * *,*,0 -> *,*,1 : lock, contended
	 *
	 * If the queue head is the only one in the queue (lock value == tail)
	 * and nobody is pending, clear the tail code and grab the lock.
	 * Otherwise, we only need to grab the lock.
	 */
	if ((val & _Q_TAIL_MASK) == tail) {
		if (atomic_try_cmpxchg_relaxed(&lock->val, &val,
					       _Q_LOCKED_VAL)) {
			//pr_crit("#### OBS_LOCK [%lx]: acquired via QUEUE PATH (uncontended)\n",lock_tgva);
			goto release; /* No contention */
		}
	}

	/*
	 * Either somebody is queued behind us or _Q_PENDING_VAL got set
	 * which will then detect the remaining tail and queue behind us
	 * ensuring we'll see a @next.
	 */
	set_locked(lock);
	//pr_crit("#### OBS_LOCK [%lx]: acquired via QUEUE PATH (contended)\n",lock_tgva);

	/*
	 * contended path; wait for next if not observed yet, release.
	 *
	 * CRITICAL: node->next contains a TGVA written by the target.
	 * We must translate it to an observer address before use.
	 */
	if (!next) {
		next = smp_cond_load_relaxed(&node->next, (VAL));
		next = (struct mcs_spinlock *)tgva_to_virt((unsigned long)next,
							   vo);
	}

	obs_arch_mcs_spin_unlock_contended(&next->locked);

	/*
	 * PV kick: advance next waiter's state if it's halted so it
	 * goes directly to pv_wait_head_or_lock on wakeup.
	 */
	obs_pv_kick_node(lock, next, lock_tgva, vo);

release:
	qnodes[0].mcs.count--;
}

static __always_inline void
obs_queued_spin_lock(struct virtio_obs_transporter *vo, raw_spinlock_t *raw,
		     struct qnode *qnodes)
{
	preempt_disable();
	struct qspinlock *lock = &raw->raw_lock;
	/*
	 * Compute the target-virtual address of this lock for PV hash lookups.
	 * raw is already a translated pointer into the target's memory.
	 * We reverse it to get the TGVA using virt_to_tgva.
	 */
	unsigned long lock_tgva = virt_to_tgva((unsigned long)lock, vo);
	__obs_queued_spin_lock(vo, lock, qnodes, lock_tgva);
}

static __always_inline void
__obs_queued_spin_unlock(struct virtio_obs_transporter *vo,
			 struct qspinlock *lock, unsigned long lock_tgva)
{
	__u8 locked;

	/*
	 * Try the fast unlock: if locked == _Q_LOCKED_VAL, just clear it.
	 */
	locked = READ_ONCE(lock->locked);

	if (likely(locked == _Q_LOCKED_VAL)) {
		smp_store_release(&lock->locked, 0);
		return;
	}

	/*
	 * locked == _Q_SLOW_VAL: a target vCPU set this via
	 * pv_wait_head_or_lock and is halted in pv_wait. We must:
	 *
	 * 1) Unhash the lock from the target's pv_lock_hash table.
	 *    If we don't, the next PV unlock on this lock would find
	 *    a stale entry and BUG().
	 *
	 * 2) Release the lock with store_release.
	 *
	 * 3) We CANNOT do pv_kick (it's a hypercall to the target's KVM).
	 *    However, the halted vCPU used safe_halt() (STI;HLT) which
	 *    re-enables interrupts. The next timer tick
	 *    will wake the vCPU. On wakeup, pv_wait returns, the vCPU
	 *    loops back in pv_wait_head_or_lock, sees locked==0,
	 *    acquires the lock via trylock_clear_pending, and proceeds.
	 */
	if (locked == _Q_SLOW_VAL) {
		smp_rmb();
		obs_pv_unhash(lock, lock_tgva, vo);
		smp_store_release(&lock->locked, 0);
		return;
	}

	/*
	 * Any other value: corrupted or unexpected state.
	 * Fall back to simple release and hope for the best.
	 */
	//pr_warn_once("#### OBS_UNLOCK [%lx]: unexpected locked=0x%x\n",lock_tgva, locked);
	smp_store_release(&lock->locked, 0);
}

static __always_inline void
obs_queued_spin_unlock(struct virtio_obs_transporter *vo, raw_spinlock_t *raw)
{
	struct qspinlock *lock = &raw->raw_lock;
	unsigned long lock_tgva = virt_to_tgva((unsigned long)lock, vo);

	__obs_queued_spin_unlock(vo, lock, lock_tgva);
	preempt_enable();
}
/*Spinlocks handling end*/

/*Mutex handling */
int obs_mutex_lock(struct mutex *lock, unsigned long candidate, long state,
		   struct virtio_obs_transporter *vo, struct qnode *qnodes);
int obs_mutex_unlock(struct mutex *lock, struct virtio_obs_transporter *vo,
		     struct qnode *qnodes);
/*Mutex handling end*/

/*Read-write spin lock handling */

typedef struct qrwlock obs_qrwlock_t;

/*
 * Writer states & reader shift and bias.
 */
#define _QW_WAITING 0x100 /* A writer is waiting	   */
#define _QW_LOCKED 0x0ff /* A writer holds the lock */
#define _QW_WMASK 0x1ff /* Writer mask		   */
#define _QR_SHIFT 9 /* Reader count shift	   */
#define _QR_BIAS (1U << _QR_SHIFT)

static __always_inline void obs_qrspin_lock(struct virtio_obs_transporter *vo,
					    rwlock_t *rlock,
					    struct qnode *qnodes)
{
	preempt_disable();
	unsigned int cnts = 0;

	obs_qrwlock_t *lock = (obs_qrwlock_t *)&rlock->raw_lock;
	unsigned long wl_tgva =
		virt_to_tgva((unsigned long)&lock->wait_lock, vo);

	cnts = atomic_read(&lock->cnts);
	/* Try lock first */
	if (likely(!(cnts & _QW_WMASK))) {
		cnts = atomic_add_return_acquire(_QR_BIAS, &lock->cnts);
		if (likely(!(cnts & _QW_WMASK)))
			return; /* preempt_enable() will be called by unlock */
		atomic_sub(_QR_BIAS, &lock->cnts);
	}
	/* If the try doesn't work we go the lock main logic */
	cnts = atomic_add_return_acquire(_QR_BIAS, &lock->cnts);
	if (likely(!(cnts & _QW_WMASK)))
		return; /* preempt_enable() will be called by unlock */

	/*
	 * Since we are the observer we are not a target context
	 * Thus no need to check the interrupt context
	 */

	atomic_sub(_QR_BIAS, &lock->cnts);

	/*
	 * Put the reader into the wait queue
	 */
	__obs_queued_spin_lock(vo, &lock->wait_lock, qnodes, wl_tgva);
	atomic_add(_QR_BIAS, &lock->cnts);

	/*
	 * The ACQUIRE semantics of the following spinning code ensure
	 * that accesses can't leak upwards out of our subsequent critical
	 * section in the case that the lock is currently held for write.
	 */
	atomic_cond_read_acquire(&lock->cnts, !(VAL & _QW_LOCKED));

	/*
	 * Signal the next one in queue to become queue head
	 */
	__obs_queued_spin_unlock(vo, &lock->wait_lock, wl_tgva);
}

static __always_inline void obs_qwspin_lock(struct virtio_obs_transporter *vo,
					    rwlock_t *wlock,
					    struct qnode *qnodes)
{
	preempt_disable();

	unsigned int cnts = 0;
	obs_qrwlock_t *lock = (obs_qrwlock_t *)&wlock->raw_lock;
	unsigned long wl_tgva =
		virt_to_tgva((unsigned long)&lock->wait_lock, vo);

	/* Try lock first */
	cnts = atomic_read(&lock->cnts);
	if (unlikely(cnts))
		goto main;
	if (likely(atomic_try_cmpxchg_acquire(&lock->cnts, &cnts, _QW_LOCKED)))
		return; /* preempt_enable() will be called by unlock */
main:
	/* Try the fast path again */
	if (likely(atomic_try_cmpxchg_acquire(&lock->cnts, &cnts, _QW_LOCKED)))
		return;

	/* Put the writer into the wait queue */
	__obs_queued_spin_lock(vo, &lock->wait_lock, qnodes, wl_tgva);

	/* Try to acquire the lock directly if no reader is present */
	if (!atomic_read(&lock->cnts) &&
	    (atomic_cmpxchg_acquire(&lock->cnts, 0, _QW_LOCKED) == 0))
		goto unlock;

	/* Set the waiting flag to notify readers that a writer is pending */
	atomic_add(_QW_WAITING, &lock->cnts);

	/* When no more readers or writers, set the locked flag */
	do {
		cnts = atomic_cond_read_relaxed(&lock->cnts,
						VAL == _QW_WAITING);
	} while (!atomic_try_cmpxchg_acquire(&lock->cnts, &cnts, _QW_LOCKED));
unlock:
	__obs_queued_spin_unlock(vo, &lock->wait_lock, wl_tgva);
}

static __always_inline void obs_qrspin_unlock(struct virtio_obs_transporter *vo, rwlock_t *rlock) {
	/*
	 * Atomically decrement the reader count
	 */
	obs_qrwlock_t *lock = (obs_qrwlock_t*) &rlock->raw_lock;
	//printk(KERN_CRIT "releasing lock 0x%x\n",lock->cnts);
	(void) atomic_sub_return_release(_QR_BIAS, &lock->cnts);
	//printk(KERN_CRIT "lock released 0x%x\n",lock->cnts);
	preempt_enable();
}

static __always_inline void obs_qwspin_unlock(struct virtio_obs_transporter *vo,
					      rwlock_t *wlock)
{
	obs_qrwlock_t *lock = (obs_qrwlock_t*) &wlock->raw_lock;
	/*
	 * Writer unlock should clear the entire lock state
	 * In a proper writer unlock, there should be no readers
	 */
	//printk(KERN_CRIT "releasing write lock 0x%x\n", lock->cnts);

	smp_store_release(&lock->wlocked, 0);
	//printk(KERN_CRIT "write slock released 0x%x\n", lock->cnts);

	preempt_enable();
}

//DATA STRUCTURES HANDLING 


#define list_for_each_entry_rcu_target(pos, head, member, vo, cond...)     \
    for (pos = container_of(tgva_to_virt((__u64)((struct list_head*)tgva_to_virt(head, vo))->next, vo), \
                            typeof(*pos), member); \
         pos && &pos->member != tgva_to_virt(head, vo); \
         pos = (pos->member.next ? \
                container_of(tgva_to_virt((__u64) pos->member.next, vo), typeof(*pos), member) : NULL))



#define	rb_entry_target(ptr, type, member) container_of(ptr, type, member)
struct rb_node *obs_rb_next(const struct rb_node *node, struct virtio_obs_transporter* vo);
struct rb_node *obs_rb_first(const struct rb_root *root,
			     struct virtio_obs_transporter *vo);

// ----------------------------- LATCHED TREE HANDLING -----------------------------
static __always_inline struct latch_tree_node *
__lt_from_rb_observer(struct rb_node *node, int idx)
{
	return container_of(node, struct latch_tree_node, node[idx]);
}


static __always_inline struct latch_tree_node *
__lt_find_observer(void *key, struct latch_tree_root *ltr, int idx,
	  int (*comp)(void *key, struct latch_tree_node *node), struct virtio_obs_transporter* vo)
{
	struct rb_node *node = ltr->tree[idx].rb_node;
	//printk(KERN_CRIT "lt find the node %lx",node);
	struct rb_node *node_trans = NULL;
	struct latch_tree_node *ltn;
	int c;

	while (node) {
		node_trans = tgva_to_virt((__u64)node, vo);
		//printk(KERN_CRIT "%s: node %lx\n", __func__, node);
		ltn = __lt_from_rb_observer(node_trans, idx);
		c = comp(key, ltn);
		//printk(KERN_CRIT "%s: c %d\n", __func__, c);
		//printk(KERN_CRIT "%s : the current module name is %s\n", __func__, ((struct module*)tgva_to_virt(container_of(ltn, struct module_layout, mtn.node)->mtn.mod,vo))->name);

		if (c < 0)
			node = node_trans->rb_left;
		else if (c > 0)
			node = node_trans->rb_right;
		else
			return ltn;
		
	}
	//printk(KERN_CRIT "%s: node %lx\n", __func__, node);

	return NULL;
}

static __always_inline struct latch_tree_node *
latch_tree_find_observer(void *key, struct latch_tree_root *root,
		const struct latch_tree_ops *ops, struct virtio_obs_transporter* vo)
{
	struct latch_tree_node *node;
	unsigned int seq;

	do {
		//kcsan_atomic_next(1);
		//seq = root->seq.seqcount.sequence;
		seq = raw_read_seqcount_latch(&root->seq);
		//printk(KERN_CRIT "seq in latch_tree_find_observer %d\n", seq);
		node = __lt_find_observer(key, root, seq & 1, ops->comp,vo);
	} while (read_seqcount_latch_retry(&root->seq, seq));

	return node;
}

// -------------------------------- END LATCH TREE HANDLING ----------------------------

// -------------------------------- MAPLE TREE HANDLING ----------------------------
/*
 * Maple tree traversal for target VM memory.
 * In Linux 6.x, mm->mmap was replaced by mm->mm_mt (maple tree).
 * These functions allow iterating over VMAs stored in the maple tree.
 */

#include <linux/maple_tree.h>

/* Maple tree node type extraction */
#ifndef MAPLE_NODE_MASK
#define MAPLE_NODE_MASK		0x000000FFUL
#endif
#ifndef MAPLE_ENODE_TYPE_SHIFT
#define MAPLE_ENODE_TYPE_SHIFT	0x03
#endif
#ifndef MAPLE_ENODE_TYPE_MASK
#define MAPLE_ENODE_TYPE_MASK	0x0F
#endif

/* Get the maple node type from an encoded node pointer */
static __always_inline enum maple_type obs_mt_node_type(void *entry)
{
	return ((unsigned long)entry >> MAPLE_ENODE_TYPE_SHIFT) & MAPLE_ENODE_TYPE_MASK;
}

/* Check if entry is a maple node (vs a leaf/value) */
static __always_inline bool obs_mt_is_node(void *entry)
{
	return ((unsigned long)entry & MAPLE_NODE_MASK) == (unsigned long)entry;
}

/* Get the actual node pointer (remove type encoding) */
static __always_inline struct maple_node *obs_mt_to_node(void *entry)
{
	return (struct maple_node *)((unsigned long)entry & ~MAPLE_NODE_MASK);
}

/* Check if this is a leaf entry (actual data, not a node) */
static __always_inline bool obs_mt_is_leaf(void *entry)
{
	return !entry || !((unsigned long)entry & 0x02);
}

/*
 * obs_mt_first - Get the first entry from a maple tree in target memory
 * @mt: Pointer to maple_tree structure (already translated to observer memory)
 * @vo: Transporter structure for address translation
 * @index: Output parameter for the index of the found entry
 *
 * Returns: Pointer to the first VMA (translated), or NULL if tree is empty
 */
void *obs_mt_first(struct maple_tree *mt, struct virtio_obs_transporter *vo,
		   unsigned long *index);

/*
 * obs_mt_next - Get the next entry from a maple tree in target memory
 * @mt: Pointer to maple_tree structure (already translated to observer memory)
 * @vo: Transporter structure for address translation
 * @index: In/out parameter - current index, updated to next entry's index
 *
 * Returns: Pointer to the next VMA (translated), or NULL if no more entries
 */
void *obs_mt_next(struct maple_tree *mt, struct virtio_obs_transporter *vo,
		  unsigned long *index);

/*
 * obs_mt_find - Find an entry at or after the given index
 * @mt: Pointer to maple_tree structure (already translated to observer memory)
 * @vo: Transporter structure for address translation
 * @index: In/out parameter - search start, updated to found entry's index
 * @max: Maximum index to search
 *
 * Returns: Pointer to the found entry (translated), or NULL if not found
 */
void *obs_mt_find(struct maple_tree *mt, struct virtio_obs_transporter *vo,
		  unsigned long *index, unsigned long max);

/*
 * Macro to iterate over all entries in a maple tree
 * Usage:
 *   unsigned long index;
 *   struct vm_area_struct *vma;
 *   obs_mt_for_each(vma, &mm->mm_mt, index, vo) {
 *       // work with vma
 *   }
 */
#define obs_mt_for_each(__entry, __mt, __index, __vo)			\
	for ((__index) = 0,						\
	     (__entry) = obs_mt_first((__mt), (__vo), &(__index));	\
	     (__entry);							\
	     (__entry) = obs_mt_next((__mt), (__vo), &(__index)))

/*
 * Macro specifically for iterating VMAs in an mm_struct
 * For VMAs, we need to use vm_end as the next search index because
 * VMAs are stored with ranges [vm_start, vm_end) in the maple tree.
 *
 * Usage:
 *   unsigned long index;
 *   struct vm_area_struct *vma;
 *   obs_for_each_vma(vma, mm, index, vo) {
 *       // work with vma
 *   }
 */
#define obs_for_each_vma(__vma, __mm, __index, __vo)			\
	for ((__index) = 0,						\
	     (__vma) = obs_mt_first(&(__mm)->mm_mt, (__vo), &(__index));	\
	     (__vma);							\
	     (__index) = (__vma)->vm_end,				\
	     (__vma) = obs_mt_find(&(__mm)->mm_mt, (__vo), &(__index), ~0UL))

// -------------------------------- END MAPLE TREE HANDLING ----------------------------

//MEMORY HANDLING 

 void dump_memory(void *addr, size_t size);
 __u64 find_word_in_memory(__u64 start_addr, __u64 end_addr, const char* target_word, struct virtio_obs_transporter* vo);
int find_address_in_memory(__u64 start_addr, __u64 end_addr, __u64 target_addr, struct virtio_obs_transporter* vo);

struct task_struct* next_task_observer(struct task_struct* p, struct virtio_obs_transporter* vo);

#define for_each_process_in_target(p, target_init, vo)                         \
	for (p = tgva_to_virt(target_init, vo);                                \
	     p && (p = next_task_observer(p, vo)) &&                           \
	     p != tgva_to_virt(target_init, vo);)
// ----------------------------- BEGIN VMAP -----------------------------

int target_p4d_none(p4dval_t p4d);
int target_pud_none(pudval_t pud);
int target_pmd_none(pmdval_t pmd);

pud_t* target_pud_offset(p4d_t* p4d, unsigned long address, struct virtio_obs_transporter* vo);
pmd_t* target_pmd_offset(pud_t* pud, unsigned long address, struct virtio_obs_transporter* vo);
pte_t* target_pte_offset_k(pmd_t* pmd, unsigned long address, struct virtio_obs_transporter* vo);
p4d_t *target_p4d_offset(pgd_t *pgd, unsigned long address, struct virtio_obs_transporter* vo);
pgd_t* target_pgd_offset_k(unsigned long vaddr, struct virtio_obs_transporter* vo);

// ------------------------------- END VMAP -----------------------------

// ------------------------------ MEMORY ALLOCATION ------------------------------
// Global variables for remote allocation tracking
extern spinlock_t remote_alloc_lock;
extern struct list_head remote_alloc_list; // List of active allocations

// Alloc structures
struct remote_alloc_entry {
	void *addr; // Allocated memory (Observer POV)
	struct page *guest_page; // Allocated page structure (Observer POV)
	struct page *guest_page_tgva; // Allocated page structure (Target POV)
	unsigned long pfn; // Page frame number (Guest POV)
	unsigned long tgva; // Target virtual address in direct mapping
	u8 order; // Allocation order
	enum zone_type zone; // Zone used
	int node_id; // NUMA node ID
	enum migratetype migratetype; // Migration type used
	struct list_head list; // Linked list pointer
	unsigned long mapping_start; // Start address of the mapping in target
	size_t mapping_size; // Size of the mapping in target
};

//Allocate pages that are available from target contexts. regions are mapped in the target page table
void *target_get_pages(struct virtio_obs_transporter *vo, u8 order);
//pages have been allocated but not mapped in target.
void *target_get_pages_remap(struct virtio_obs_transporter *vo, u8 order,
			     unsigned long start_addr, size_t size);

int target_put_pages(struct virtio_obs_transporter *vo, void *addr);

int target_put_pages_remap(struct virtio_obs_transporter *vo, void *addr,
			   unsigned long start_addr, size_t size);

//remap a memory region in the target page table
int target_remap_range(struct virtio_obs_transporter *vo,
		       struct remote_alloc_entry *entry,
		       unsigned long start_addr, size_t size);

//unmap a memory region from the target page table
void target_unmap_range(struct virtio_obs_transporter *vo,
			struct remote_alloc_entry *entry,
			unsigned long start_addr, size_t size);

//Find the allocation entry corresponding to an address
struct remote_alloc_entry *find_remote_alloc_entry(void *addr);
// ------------------------------ MEMORY ALLOCATION END ------------------------------

#endif /* _LINUX_VIRTIO_OBSERVER_TOOLS_H */
