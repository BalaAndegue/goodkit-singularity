#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_transporter.h>
#include "linux/mmzone.h"
#include "linux/numa.h"
#include "linux/spinlock.h"
#include "linux/types.h"
#include "vdso/page.h"
// at the beginint init if the allowed_func not init we bypass 
// dangerous behavior need investigate
//printk(KERN_CRIT "############ Security-Allow-function: VO not init\n")
#define SECURITY_ACL_CHECK \
	do{\
    if(!vo->allowed_func)\
    {\
      break;}\
		char* white_list_virt_addr = (char*)vo->allowed_func;\
		size_t arr_size = vo->arr_size;\
		char* addr = (char*)white_list_virt_addr;\
    int t =1;\
		if(strcmp("BYPASS", addr)  == 0 ){break;};\
    do {\
			if(strcmp(__func__, addr)  == 0)\
        t=0;\
			while (*(addr++) != '\0' && addr < (char*)(white_list_virt_addr+arr_size)){}\
		}while (*addr != '\0' && addr < (char*)(white_list_virt_addr+arr_size));\
    if(t){return 0;}\
	}while(0);\
    // printk(KERN_CRIT "############ Security-Allow-function: ACL for %s NOT FOUND \n",__func__);

//Spinlock handling

// Definitions for remote allocation tracking (declared extern in header)
DEFINE_SPINLOCK(remote_alloc_lock);
LIST_HEAD(remote_alloc_list);

/*Symbol table handling */

void print_all_symbols(void) {
  int index;
  for (index = 0; index < nb_symbols; index++) {
    printk(KERN_CRIT "Symbol : offset %d, addr 0x%llx, name %s, size %lld\n",
	symbol_table[index].name_offset,
	symbol_table[index].st_address,
	symbol_names + symbol_table[index].name_offset,
	symbol_table[index].st_size);
  }
}

void print_symbol(struct symbol_entry* symbol) {
	printk(KERN_CRIT
	       "Symbol : name (%s), addr (0x%llx), size (%lld), type(%d)\n",
	       symbol_names + symbol->name_offset, symbol->st_address,
	       symbol->st_size, symbol->st_type);
}

struct symbol_entry* find_symbol_by_address(__u64 address) {
  int index;
  for (index = 0; index < nb_symbols; index++) {
    if (symbol_table[index].st_address == address) {
      return &symbol_table[index];
    }
  }
  return NULL;
}

struct symbol_entry *noinline find_symbol_by_name(const char *name)
{
	int index;
	for (index = 0; index < nb_symbols; index++) {
		if (strcmp(symbol_names + symbol_table[index].name_offset,
			   name) == 0) {
			return &symbol_table[index];
		}
	}
	return NULL;
}

struct symbol_entry** symbols_multilookup(char** names, int name_count) {
  int index, i;
  struct symbol_entry** results;

  int found_symbols = 0;

  if (name_count <= 0)
    return NULL;

  results = kmalloc(name_count * sizeof(struct symbol_entry*), GFP_KERNEL);

  for (i = 0; i < name_count; i++) {
    results[i] = NULL; // Initialiser à NULL
  }

  for (index = 0; index < nb_symbols; index++) {
    for (i = 0; i < name_count; i++) {
      if (results[i] == NULL && strcmp(symbol_names + symbol_table[index].name_offset, names[i]) == 0) {
	results[i] = &symbol_table[index];
	found_symbols++;
	break; // Sortir de la boucle intérieure dès qu'un symbole est trouvé
      }
    }
    if (found_symbols == name_count) 
      break;
  }

  return results;
}


/* Linux Mutex handling */

static inline bool __obs_mutex_trylock(struct mutex *lock, unsigned long candidate)
{
  unsigned long owner, curr = candidate;

  owner = atomic_long_read(&lock->owner);
  for (;;) { /* must loop, can race against a flag */
    unsigned long old, flags = owner & MUTEX_FLAGS;
    unsigned long task = owner & ~MUTEX_FLAGS;

    if (task) {
      if (likely(task != curr))
	break;

      if (likely(!(flags & MUTEX_FLAG_PICKUP)))
	break;

      flags &= ~MUTEX_FLAG_PICKUP;
    } else {
#ifdef CONFIG_DEBUG_MUTEXES
      DEBUG_LOCKS_WARN_ON(flags & MUTEX_FLAG_PICKUP);
#endif
    }

    /*
     * We set the HANDOFF bit, we must make sure it doesn't live
     * past the point where we acquire it. This would be possible
     * if we (accidentally) set the bit on an unlocked mutex.
     */
    flags &= ~MUTEX_FLAG_HANDOFF;

    old = atomic_long_cmpxchg_acquire(&lock->owner, owner, curr | flags);
    if (old == owner)
      return NULL;

    owner = old;
  }

  return (struct task_struct *)(owner & ~MUTEX_FLAGS) ? true: false;
}

/* static __always_inline bool
   obs_mutex_optimistic_spin(struct mutex *lock, struct ww_acquire_ctx *ww_ctx) {


   } */

/* 
   void obs_mutex_lock(struct mutex* lock, unsigned long candidate, long state, struct virtio_obs_transporter *vo, struct qnode *qnodes) {
   unsigned long curr = candidate;
   unsigned long zero = 0UL;
   struct mutex_waiter waiter;
   int ret;

//Try to lock fast with no contention
if (atomic_long_try_cmpxchg_acquire(&lock->owner, &zero, curr))
return;

might_sleep();

preempt_disable();

if(__obs_mutex_trylock(lock,candidate)) {
preempt_enable();
return;
}

obs_queued_spin_lock(vo, &lock->wait_lock, qnodes);


if (__obs_mutex_trylock(lock,candidate)) 
goto skip_wait;

__mutex_add_waiter(lock, &waiter, &lock->wait_list);

}

void obs_mutex_unlock(struct mutex* lock, unsigned long candidate) {
unsigned long curr = candidate;

//Try to unlock if we took the lock
if (atomic_long_cmpxchg_release(&lock->owner, curr, 0UL) == curr)
return;


} */

int obs_mutex_lock(struct mutex *lock, unsigned long candidate, long state,
       struct virtio_obs_transporter *vo, struct qnode *qnodes)
{
  unsigned long owner;
  unsigned long old, flags, task;
  unsigned long idle_task_addr =
    candidate; // The idle task address (CPU0 idle thread)
  int retry_count = 0;
  const int MAX_RETRIES = 100;

  /*
   * Mutex acquisition algorithm:
   * 1. Take the mutex's internal wait_lock (a spinlock)
   * 2. Try to acquire the mutex with the idle task as owner
   * 3. If acquired, keep wait_lock held and return 0 (gates slow path)
   * 4. If failed (mutex already owned), release wait_lock and retry
   * 5. Target threads competing will spin on wait_lock without sleeping
   */

  preempt_disable();

  while (retry_count < MAX_RETRIES) {
    /* Step 1: Acquire the internal wait_lock spinlock */
    obs_queued_spin_lock(vo, (raw_spinlock_t *)&lock->wait_lock,
             qnodes);
    //pr_crit("obs_mutex_lock: START - mutex=%px, owner=0x%lx, idle_task=0x%lx\n",
    //  lock, atomic_long_read(&lock->owner), idle_task_addr);

    /* Step 2: Try to acquire the mutex */
    owner = atomic_long_read(&lock->owner);

    /* Loop to handle race conditions with flag updates */
    for (;;) {
      flags = owner & MUTEX_FLAGS;
      task = owner & ~MUTEX_FLAGS;

      /* Check if mutex is already owned */
      if (task) {
        /* Mutex is owned by someone, we need to retry */
        break;
      }

      /* 
       * Try to set the idle task as the mutex owner
       * Clear HANDOFF flag to prevent it persisting on unlocked mutex
       */
      flags &= ~MUTEX_FLAG_HANDOFF;

      old = atomic_long_cmpxchg_acquire(
        &lock->owner, owner, idle_task_addr | flags);
      if (old == owner) {
        /* Success! We acquired the mutex */
        /* Keep wait_lock held to gate the slow path */
        //pr_crit("obs_mutex_lock: SUCCESS - mutex=%px, new_owner=0x%lx, flags=0x%lx\n",
        //  lock, atomic_long_read(&lock->owner),
        //  flags);
        return 0;
      }

      /* CAS failed, update owner and retry */
      owner = old;
    }

    /* Step 3: Failed to acquire, release wait_lock and retry */
    obs_queued_spin_unlock(vo, (raw_spinlock_t *)&lock->wait_lock);

    /* Back off a bit before retrying */
    cpu_relax();
    retry_count++;
  }

  /* If we get here, we failed to acquire the mutex after MAX_RETRIES */
  //pr_crit("obs_mutex_lock: Failed to acquire mutex after %d retries\n",
  //  MAX_RETRIES);
  preempt_enable();
  return -1;
}

int obs_mutex_unlock(struct mutex *lock, struct virtio_obs_transporter *vo,
         struct qnode *qnodes)
{
  unsigned long owner;
  unsigned long old, new;

  /*
   * GoodKit mutex release algorithm:
   * 1. Release the mutex by clearing the owner field
   * 2. Release the wait_lock (which was held since acquisition)
   * Note: wait_lock is already held from obs_mutex_lock
   */

  //pr_crit("obs_mutex_unlock: START - mutex=%px, owner=0x%lx\n", lock,
  //  atomic_long_read(&lock->owner));

  /* Step 1: Release the mutex */
  owner = atomic_long_read(&lock->owner);

  for (;;) {
    /* Clear the owner field, preserving only the WAITERS flag if set */
    new = owner & MUTEX_FLAG_WAITERS;

    old = atomic_long_cmpxchg_release(&lock->owner, owner, new);
    if (old == owner)
      break;

    owner = old;
  }

  /* Step 2: Release the wait_lock */
  obs_queued_spin_unlock(vo, (raw_spinlock_t *)&lock->wait_lock);

  //pr_crit("obs_mutex_unlock: END - mutex=%px, owner=0x%lx\n", lock,
  //  atomic_long_read(&lock->owner));

  preempt_enable();
  return 0;
}


/* End of linux mutex handling */

/*Ring buffer management */

/*
   RING BUFFER MANAGER
   */

static void rset_bit(word_t *words, int n)
{
	set_bit(BIT_OFFSET(n), words + WORD_OFFSET(n));
}

static void rclear_bit(word_t *words, int n)
{
	clear_bit(BIT_OFFSET(n), words + WORD_OFFSET(n));
}

static int rget_bit(word_t *words, int n)
{
	return test_bit(BIT_OFFSET(n), words + WORD_OFFSET(n));
}

//Test whether or not there are data to be read in the buffer
int is_new_ring_data(struct ring_buffer* ring) {
  return !(ring->start == ring->end);
}

int is_buffer_full(struct ring_buffer* ring) {
  return ((ring->end + 1) % MAX_DATA_IN_RING_BUFFER) == ring->start;
}
// This writes in the bitmap that a given page has been used for data
int get_space_in_bitmap(struct ring_buffer*ring, struct ring_entry* entry, __u32 size) {
  __u32 nb_pages = (size + SZ_4K - 1) / SZ_4K;
  __u32 index = 0;
  __u32 nb_got = 0;
  __u32 series = 0;
  __u32 start = MAX_DATA_IN_RING_BUFFER; // Initialisation à -1
  __u32 end = 0;
  if(ring == NULL || entry == NULL) {
    return -EINVAL;
  }
  // Recherche du premier espace libre
  while (index < MAX_DATA_IN_RING_BUFFER && nb_got != nb_pages) {

    series = rget_bit(ring->bitmap, index);
    if(series == 0) {
      // Espace libre trouvé, on initialise start si nécessaire
      if (start == MAX_DATA_IN_RING_BUFFER) {
	start = index;
      }
      nb_got++;
    } else {
      // Page occupée, on recommence la recherche
      start = MAX_DATA_IN_RING_BUFFER; // Reset start à -1
      nb_got = 0; // On remet nb_got à 0 car on recommence la recherche
    }
    index++;
  }

  // Vérification si on a trouvé suffisamment de pages consécutives
  if (nb_got != nb_pages) {
    // Erreur : pas assez d'espace libre
    return -ENOMEM;
  }

  // On marque la dernière page trouvée
  end = start + nb_pages - 1;

  // On met à jour les informations de l'entrée
  entry->spage = start;
  entry->epage = end;
  entry->size = size;

  // On marque les pages comme occupées
  while (start <= end) {
    rset_bit(ring->bitmap, start);
    start++;
  }
  return 0;
}


// Build an entry struct of the ring 
int build_ring_entry(struct ring_buffer*entry);
// Write data in the ring buffer
int rbuffer_write(struct ring_buffer* ring, void* data, __u32 size) {
  int ret =-1;
  int next = (ring->end+1)%MAX_DATA_IN_RING_BUFFER;
  // Check for null pointers and invalid size
  if (!ring || !data || size == 0) {
    return -EINVAL;
  }
  // Check if the buffer is full
  if (is_buffer_full(ring)) {
    return -ENOMEM; // No space available
  }

  ret = get_space_in_bitmap(ring, &ring->entries[ring->end],size);
  if (ret)
    return ret;
  memcpy((__u8*)&(ring->data[ring->entries[ring->end].spage*SZ_4K]), (char*)data, size);

  ring->end = next;
  return 0;
}
// Read data from the ring buffer
int rbuffer_read(struct ring_buffer* ring, void* data, __u32* size) {
  int ret =-ENOENT;
  int next = (ring->start + 1) % MAX_DATA_IN_RING_BUFFER;
  struct ring_entry* entry;
  __u32 data_size;
  // Check for null pointers and invalid size
  if (!ring || !data || size == 0) {
    return -EINVAL;
  }

  if(!is_new_ring_data(ring)){
    //there is no data at start
    return ret;
  }

  entry = &ring->entries[ring->start];
  data_size = entry->size;

  memcpy((char*)data, (__u8*)&ring->data[entry->spage*SZ_4K], data_size);
  *size = data_size;


  ring->start = next;
  ret = reset_entry_in_bitmap(ring, entry);

  return ret;
}
// Reset entry in bitmap to specify that the space is free again. 
int reset_entry_in_bitmap(struct ring_buffer* ring, struct ring_entry* entry) {
  int ret = -EINVAL;
  int index;
  if ( !entry || !ring)  
    goto out;
  if(entry->epage == MAX_DATA_IN_RING_BUFFER || entry->spage == MAX_DATA_IN_RING_BUFFER ) 
    goto out;
  if(entry->epage == entry->spage) {
    rclear_bit( ring->bitmap,entry->epage);
  }

  index = entry->spage;
  while (index != entry->epage) {
    rclear_bit(ring->bitmap, index);
    index = (index+1) % MAX_DATA_IN_RING_BUFFER;
  }
  rclear_bit(ring->bitmap, index);
  return 0;
out:
  return ret;
}
int init_ring_buffer(struct ring_buffer** ring){
  int ret;
  if(ring == NULL/*  || orig == NULL */) {
    return -EINVAL;
  }

  ret = -1;
  *ring = (struct ring_buffer*)__get_free_page(GFP_KERNEL|__GFP_ZERO);
  if(!*ring) {
    goto out;
  }
  (*ring)->start = 0;
  (*ring)->end = 0;
  (*ring)->data = (__u8*)__get_free_pages(GFP_KERNEL|__GFP_ZERO, 7);
  memset((*ring)->bitmap, 0, MAX_DATA_IN_RING_BUFFER/8);

  return 0;
out:

  kfree(*ring);
  *ring = NULL;
  return ret;
}

// Destroy the ring buffer.
int destroy_ring_buffer(struct ring_buffer*ring, void* orig) {
  //printk(KERN_CRIT "############ WE ARE DESTROYING");

  free_page((unsigned long)orig);
  return 0;
}

static int __maybe_unused init_observation_buffers(void)
{
	//initialize ring buffers to share
	init_ring_buffer(&rbuffer_code /* , &code_origp */);
	init_ring_buffer(&rbuffer_data /* , &data_origp */);

	printk(KERN_CRIT
	       "################### HERE IS IN INIT BUFFER ADDRESSES  CODE %llu, DATA  %llu",
	       virt_to_phys(rbuffer_code), virt_to_phys(rbuffer_data));
	if (!rbuffer_data || !rbuffer_code || !rbuffer_data->data ||
	    !rbuffer_data->data) {
		return -ENOMEM;
	}
	//FIXME should we pin pages acquired with get_free_pages?
	return 0;
}

static int __maybe_unused destroy_observation_buffers(void)
{
	if (rbuffer_data) {
		destroy_ring_buffer(rbuffer_data, data_origp);
	}
	if (rbuffer_code) {
		destroy_ring_buffer(rbuffer_code, code_origp);
	}
	return 0;
}

//This function get the addresses of the buffer. It will be sent to the VMM
static int __maybe_unused get_buffer_addresses(struct rbuffer_addr *addrs,
					       struct ring_buffer *ring)
{
	addrs->ring_struct_addr = virt_to_phys(ring);
	addrs->data_array_addr = virt_to_phys(ring->data);
	addrs->nb_data_pages = MAX_DATA_IN_RING_BUFFER;
	return 0;
}

/*
   END RING BUFFER MANAGER
   */


//Address translation


static __always_inline target_region_t* find_target_region_by_address(__u64 address, struct virtio_obs_transporter* vo) {
  target_region_t* region = NULL;
  SECURITY_ACL_CHECK;
  // Check if the list of target memory regions is empty
  if (list_empty(&vo->target_mem_regions_list)) {
	  printk(KERN_CRIT "No target memory regions are set.\n");
	  return NULL;
  }

    // Iterate through the list of target memory regions
    list_for_each_entry(region, &vo->target_mem_regions_list, list) {
        if (address >= region->target_start && address < region->target_end) {
            return region; // Found the region containing the address
        }
    }

    // If no region matches the address
    printk(KERN_CRIT "No target region found for address: 0x%llx\n", address);
    return NULL;
}
static __always_inline target_region_t* find_region_by_obs_virt_address(void* virt_addr, struct virtio_obs_transporter* vo) {
    target_region_t* region = NULL;
    SECURITY_ACL_CHECK

    // Check if the list of target memory regions is empty
    if (list_empty(&vo->target_mem_regions_list)) {
        printk(KERN_CRIT "No target memory regions are set.\n");
        return NULL;
    }

    // Iterate through the list of target memory regions
    list_for_each_entry(region, &vo->target_mem_regions_list, list) {
        if ((unsigned long long)virt_addr >= region->start &&
            (unsigned long long)virt_addr < region->end) {
            return region; // Found the region containing the virtual address
        }
    }

    // If no region matches the virtual address
    printk(KERN_CRIT "No region found for observer virtual address: %p\n", virt_addr);
    return NULL;
}

__u64 compute_total_regions_size(struct virtio_obs_transporter* vo) {
    target_region_t* region = NULL;
    __u64 total_size = 0;
    SECURITY_ACL_CHECK;

    // Check if the list of target memory regions is empty
    if (list_empty(&vo->target_mem_regions_list)) {
        printk(KERN_CRIT "No target memory regions are set.\n");
        return 0;
    }

    // Iterate through the list of target memory regions and sum their sizes
    list_for_each_entry(region, &vo->target_mem_regions_list, list) {
        total_size += region->size;
    }

    return total_size;
}

/* static __always_inline __u64 tgpa_to_phys(__u64 tgpa, struct virtio_obs_transporter* vo) {
	__u64 phys = 0;
	if (!vo) {
		printk(KERN_CRIT "############# Error : Transporter not initialized ! \n");
		return 0;
	}
	//if the address is between 0 and MMIO_MEM_START then use the vo->target_mem_start_addr as the base and tgpa as the offset if it is beyond, start at the second guard page + 1 page as the base 
	if(tgpa < MMIO_MEM_START) {
		phys = vo->target_mem_start_addr + tgpa;
	} else if (tgpa >= FIRST_ADDRESS_PAST_32BITS && tgpa < FIRST_ADDRESS_PAST_32BITS + (vo->target_mem_size - MMIO_MEM_START)) {
		phys = vo->target_mem_guard_page_two + 4096 + tgpa - FIRST_ADDRESS_PAST_32BITS;
	} else {
		printk(KERN_CRIT "############# Error : Trying to use non-existent or unothorized region as target memory. TGPA 0x%lx\n", tgpa);
	}
	return phys;
} */

/* static __always_inline __u64 phys_to_tgpa(__u64 phys, struct virtio_obs_transporter* vo) {
    __u64 tgpa = 0;

  if (!vo) {
    printk(KERN_CRIT "############# Error : Transporter not initialized ! \n");
    return 0;
  }

  if (phys >= vo->target_mem_start_addr && phys < vo->target_mem_start_addr + MMIO_MEM_START) {
    // L'adresse appartient à la première plage
    tgpa = phys - vo->target_mem_start_addr;

  } else if (phys >= vo->target_mem_guard_page_two + 4096 &&
      phys < vo->target_mem_guard_page_two + 4096 + (vo->target_mem_size - MMIO_MEM_START)) {
    // L'adresse appartient à la deuxième plage
    tgpa = FIRST_ADDRESS_PAST_32BITS + (phys - (vo->target_mem_guard_page_two + 4096));

  } else {
    printk(KERN_CRIT "############# Error : Physical address does not map to a valid TGPA\n");
  }

    return tgpa;
} */

/* __u64 virt_to_tgpa(__u64 virt_addr, struct virtio_obs_transporter* vo) {
	__u64 phys_addr = 0;
	__u64 tgpa = 0;
	if(virt_addr == 0) {
		return 0;
	}
	phys_addr = virt_to_phys((void*)virt_addr);
	tgpa = phys_to_tgpa(phys_addr, vo);
	return tgpa;
} */
__u64 virt_to_tgpa(__u64 virt_addr, struct virtio_obs_transporter* vo) {
    SECURITY_ACL_CHECK
    target_region_t* region;
    __u64 tgpa = 0;
    __u64 offset;

    // Check if the virtual address is valid
    if (!virt_addr) {
        printk(KERN_CRIT "#### Error: Invalid virtual address (0x%llx)\n", virt_addr);
        return 0;
    }

    // Find the region corresponding to the virtual address
    region = find_region_by_obs_virt_address((void*)virt_addr, vo);
    if (!region) {
        printk(KERN_CRIT "#### Error: No region found for virtual address 0x%llx\n", virt_addr);
        return 0;
    }

    // Calculate the offset within the region
    offset = virt_addr - region->start;

    // Calculate the corresponding TGPA
    tgpa = region->target_start + offset;

    return tgpa;
}

#undef MAX_PATH_LEN
#define MAX_PATH_LEN 4096

char *obs_file_path(struct path *path, struct virtio_obs_transporter *vo,
		    char *buf, int buflen)
{
	char *end = buf + buflen;
	char *p = end;
	struct dentry *dentry;

	if (!path || !buf || buflen < 2)
		return ERR_PTR(-EINVAL);

	dentry = (struct dentry *)tgva_to_virt((unsigned long)path->dentry, vo);
	if (!dentry)
		return ERR_PTR(-EFAULT);

	*--p = '\0'; /* null-terminate */

	while (dentry) {
		struct qstr d_name = dentry->d_name;
		char *name =
			(char *)tgva_to_virt((unsigned long)d_name.name, vo);

		if (!name)
			break;

		int len = strnlen(name, NAME_MAX);
		if ((p - buf) < (len + 1))
			return ERR_PTR(-ENAMETOOLONG);

		p -= len;
		memcpy(p, name, len);

		*--p = '/';

		/* reached root? */
		if (dentry == (struct dentry *)tgva_to_virt(
				      (unsigned long)dentry->d_parent, vo))
			break;

		dentry = (struct dentry *)tgva_to_virt(
			(unsigned long)dentry->d_parent, vo);
	}

	return p;
}

/* 
void* tgpa_to_virt(__u64 tgpa, struct virtio_obs_transporter* vo) {
  __u64 phys = tgpa_to_phys(tgpa, vo);

  if (!pfn_valid(phys >> PAGE_SHIFT)) {
    printk(KERN_ERR "#### Erreur : Adresse physique invalide %lx\n", phys);
    return NULL;
  }

    void* virt = phys_to_virt(phys);
    if (!virt) {
        printk(KERN_WARNING "#### inconsistent mapping for %lx\n", phys);
		return NULL;
        //virt = ioremap(phys, PAGE_SIZE);
    }
    
    return virt;
} */

void* tgpa_to_virt(__u64 tgpa, struct virtio_obs_transporter* vo) {
    //SECURITY_ACL_CHECK;
    target_region_t* region;
    void *virt_addr = NULL;
    // Find the target region corresponding to the given TGPA
    region = find_target_region_by_address(tgpa, vo);
    if (!region) {
        printk(KERN_CRIT "#### Error: No target region found for TGPA 0x%llx\n", tgpa);
        return NULL;
    }
	  // Calculate the offset within the target region
    //offset = tgpa - region->target_start;

    // Calculate the corresponding virtual address in the observer
    virt_addr = (void *)(region->start + (tgpa - region->target_start));

    // Validate the calculated virtual address
    if (!virt_addr) {
        printk(KERN_ERR "#### Error: Failed to translate TGPA 0x%llx to a valid virtual address\n", tgpa);
        return NULL;
    }

    return virt_addr;
}

static __always_inline bool is_target_vmalloc_addr(unsigned long x)
{
  if (x >= TARGET_MODULES_VADDR && x < TARGET_MODULES_END)
    return true;

  return x >= TARGET_VMALLOC_START && x < TARGET_VMALLOC_END;
}

 pgd_t* target_pgd_offset_k(unsigned long vaddr, struct virtio_obs_transporter* vo) {
	return ( (pgd_t*)direct_tgva_to_virt((__u64)target_init_mm->pgd,vo) + ((vaddr >>  PGDIR_SHIFT) & (PTRS_PER_PGD - 1)));
}

 p4d_t *target_p4d_offset(pgd_t *pgd, unsigned long address, struct virtio_obs_transporter* vo)
{
  if (!pgtable_l5_enabled())
    return (p4d_t *)pgd;
  unsigned long pgd_vaddr = (unsigned long)tgpa_to_tgva((unsigned long)(pgd->pgd & PGD_ALLOWED_BITS) & PTE_PFN_MASK);
  return (( p4d_t *)direct_tgva_to_virt(pgd_vaddr,vo) + ((address >>  P4D_SHIFT) & (PTRS_PER_P4D - 1)));
}

static __always_inline pudval_t target_pud_pfn_mask(pudval_t pud)
{
  if (pud & _PAGE_PSE)
    return PHYSICAL_PUD_PAGE_MASK;
  else
    return PTE_PFN_MASK;
}

static __always_inline pmdval_t target_pmd_pfn_mask(pmdval_t pmd)
{
  if (pmd & _PAGE_PSE)
    return PHYSICAL_PMD_PAGE_MASK;
  else
    return PTE_PFN_MASK;
}

static __always_inline int target_pgd_none(pgdval_t pgd)
{
	if (!pgtable_l5_enabled())
		return 0;
	/*
	 * There is no need to do a workaround for the KNL stray
	 * A/D bit erratum here.  PGDs only point to page tables
	 * except on 32-bit non-PAE which is not supported on
	 * KNL.
	 */
	return !pgd;
}
 int target_p4d_none(p4dval_t p4d)
{
  return (p4d & ~(_PAGE_KNL_ERRATUM_MASK)) == 0;
}

 int target_pud_none(pudval_t pud)
{
  return (pud & ~(_PAGE_KNL_ERRATUM_MASK)) == 0;
}

 int target_pmd_none(pmdval_t pmd)
{
  return (pmd & ~(_PAGE_KNL_ERRATUM_MASK)) == 0;
}

static __always_inline int target_pud_bad(pudval_t pud)
{
  return ((pud & ~target_pud_pfn_mask(pud)) & ~(_KERNPG_TABLE | _PAGE_USER)) != 0;
}

static __always_inline int target_pmd_bad(pmdval_t pmd)
{
	return ((pmd & ~target_pmd_pfn_mask(pmd)) & ~_PAGE_USER) !=
	       _KERNPG_TABLE;
}


 pud_t* target_pud_offset(p4d_t* p4d, unsigned long address, struct virtio_obs_transporter* vo) {
	    //this is p4d.p4d when we are in 5 levels and .pgd when 4 levels in va
	return ((pud_t *) tgpa_to_virt(p4d->p4d & PTE_PFN_MASK,vo) + (((address) >> PUD_SHIFT) & (PTRS_PER_PUD - 1)));
}

 pmd_t* target_pmd_offset(pud_t* pud, unsigned long address, struct virtio_obs_transporter* vo) {
    //it should be pud.pud if 3 levels and pud.p4d.pgd when lower in va
	return ((pmd_t *) tgpa_to_virt(pud->pud & target_pud_pfn_mask(pud->pud),vo) + (((address) >> PMD_SHIFT) & (PTRS_PER_PMD - 1)));
}

 pte_t* target_pte_offset_k(pmd_t* pmd, unsigned long address, struct virtio_obs_transporter* vo)  {
    //it should be pmd.pmd if 2 levels and pmd.pud.p4d.pgd when lower in va
    return (pte_t *) tgpa_to_virt(pmd->pmd & target_pmd_pfn_mask(pmd->pmd), vo) + ((address >> PAGE_SHIFT) & (PTRS_PER_PTE - 1));
}

static __always_inline int is_target_pte_present(pte_t pte)
{
    return (pte.pte & PTE_FLAGS_MASK) & (_PAGE_PRESENT | _PAGE_PROTNONE);
}

static __always_inline unsigned long pte_to_tgpa(pte_t pte, unsigned long address)
{
	unsigned long pfn = (pte.pte & PTE_PFN_MASK) >> PAGE_SHIFT;

    // Vérifie si la page est présente, sinon retourne une adresse invalide
    if (!(pte.pte & _PAGE_PRESENT)){
		printk(KERN_CRIT "############# [pte_to_tgpa] NON présent pte.pte: 0x%lx\n",pte.pte);
        return 0;
	}

    // Construit l'adresse physique en conservant l'offset à l'intérieur de la page
    return (pfn << PAGE_SHIFT) | (address & (PAGE_SIZE - 1));
}

static void *target_vmalloc_vaddr_to_phys(unsigned long vaddr,
					  struct virtio_obs_transporter *vo)
{
	printk(KERN_CRIT "############# [target_vmalloc_vaddr_to_phys] Try page table walk for %lx\n",vaddr);
	
	//verify that the page table exists
	if(target_init_mm == NULL || target_init_mm->pgd == NULL) 
		return 0;
	
	/*start the translation*/
	pgd_t *pgd = target_pgd_offset_k(vaddr, vo); //this is an observer address pointing to the right p4d

	p4d_t *p4d;
	pud_t *pud;
	pmd_t *pmd;
	pte_t *ptep, pte;
	
	if(target_pgd_none(pgd->pgd))
		return NULL;

	//FIXME should check if config X86_PAE is set, and check the allowed bit like in the opriginal function
	p4d = target_p4d_offset(pgd, vaddr,vo); //this is the same as the pgd in case of 5 level page tables

	if(target_p4d_none(p4d->p4d))
		return NULL;

	pud = target_pud_offset(p4d, vaddr,vo);
	
	if(target_pud_none(pud->pud) || target_pud_bad(pud->pud))
		return NULL;

	pmd = target_pmd_offset(pud, vaddr, vo);
	if (target_pmd_none(pmd->pmd) || target_pmd_bad(pmd->pmd))
		return NULL;

	ptep = target_pte_offset_k(pmd, vaddr, vo);

	pte = *ptep;
	if (is_target_pte_present(pte)) {
		return tgpa_to_virt(pte_to_tgpa(pte, vaddr), vo);
	}

		return NULL;
}

 void* tgva_to_virt(unsigned long vaddr, struct virtio_obs_transporter* vo) {
    //SECURITY_ACL_CHECK;
		if(vaddr == 0) {
			return NULL;
		}

		if( VMEMMAP_START < vaddr && vaddr < VMMEMAP_END )
			return tgpa_to_virt((__u64)target_vmemmap_to_tpa(vaddr,vo),vo);
		else if(is_target_vmalloc_addr(vaddr)){
			return target_vmalloc_vaddr_to_phys(vaddr,vo);
		} else {
			return direct_tgva_to_virt(vaddr,vo);
		}
}

void * target_vmemmap_to_tpa(unsigned long address,struct virtio_obs_transporter* vo) {
	// printk(KERN_CRIT "############# [target_vmemmap_to_virt] try walk vmemmap for %lx\n",address);
	//pgd_offset_k(address); // cr3 de l'observer

	//on utilise le cr3 trouver par duffy en entrée
	pgd_t *pgd = target_pgd_offset_k(address, vo); //this is an observer address pointing to the right p4d

	p4d_t *p4d;
	pud_t *pud;
	pmd_t *pmd;

	p4d = target_p4d_offset(pgd,address,vo);
	pud = target_pud_offset(p4d,address,vo);
	pmd = target_pmd_offset(pud,address,vo);

	//on part du principe que ces la drenierre entrée 
	phys_addr_t physical =(phys_addr_t)(pmd_pfn(*(pmd_t *)pmd) << PAGE_SHIFT);
	unsigned long offset = address & ~PMD_MASK;

	physical = (physical | offset);

	return (void*)physical;
}

//Red black tree walk 


struct rb_node *obs_rb_next(const struct rb_node *node, struct virtio_obs_transporter* vo)
{
  SECURITY_ACL_CHECK;
  struct rb_node *parent;
  unsigned int is_null = 0;
  //printk(KERN_CRIT "############ observer rb_next\n");
  /*
   * If we have a right-hand child, go down and then left as far
   * as we can.
   */

  if (node->rb_right) {
	  node = tgva_to_virt((unsigned long)node->rb_right, vo);
	  while (node->rb_left)
		  node = tgva_to_virt((unsigned long)node->rb_left, vo);
	  return (struct rb_node *)node;
  } else {
    is_null = 1;
    //printk(KERN_CRIT "############ rb_right is null \n");
  }
  //printk(KERN_CRIT "############ observer rb_next 2 \n");

  /*
   * No right-hand children. Everything down and left is smaller than us,
   * so any 'next' node must be in the general direction of our parent.
   * Go up the tree; any time the ancestor is a right-hand child of its
   * parent, keep going up. First time it's a left-hand child of its
   * parent, said parent is our 'next' node.
   */
  while (1) {
    if (!node) {
      break;
    }

    // Obtenir le parent du nœud
    parent = rb_parent(node);
    if (!parent) {
      break;
    }

    if (!(((struct rb_node *)tgva_to_virt((unsigned long)parent, vo))
		  ->rb_right)) {
	    break;
    }

    // Traduire rb_right en adresse virtuelle
    struct rb_node *parent_right =
	    tgva_to_virt((unsigned long)((struct rb_node *)tgva_to_virt(
						 (unsigned long)parent, vo))
				 ->rb_right,
			 vo);
    if (!parent_right) {
      break;
    }

    // Check if node is the right child of parent
    if (node != parent_right) {
      break;
    }

    // Move up to parent
    node = tgva_to_virt((unsigned long)parent, vo);
  }

  return tgva_to_virt((unsigned long)parent, vo);
}

struct rb_node *obs_rb_first(const struct rb_root *root,
			     struct virtio_obs_transporter *vo)
{
	struct rb_node *n;

	n = tgva_to_virt((unsigned long)root->rb_node, vo);
	if (!n)
		return NULL;
	while (n->rb_left)
		n = tgva_to_virt((unsigned long)n->rb_left, vo);
	return n;
}

void dump_memory(void *addr, size_t size) {
  unsigned char *p = (unsigned char *)addr;
  size_t i;

  printk(KERN_CRIT "Memory dump at address: %p\n", addr);
  for (i = 0; i < size; i++) {
    if (i % 16 == 0) 
      printk(KERN_CONT "\n%p: ", p + i);
    printk(KERN_CONT "%02X ", p[i]);
  }
  printk(KERN_CONT "\n");
}


//LOOK for word in mem

__u64 find_word_in_memory(__u64 start_addr, __u64 end_addr, const char* target_word, struct virtio_obs_transporter* vo) {
  __u64 current_addr;
  void* virt_addr, *virt_addr2;
  size_t word_len = strlen(target_word);
  size_t i = 0;
  unsigned char* byte_virt_addr;
  SECURITY_ACL_CHECK;
  virt_addr2 = 0;
  for (current_addr = start_addr; current_addr < end_addr; current_addr += PAGE_SIZE) {
    virt_addr = tgpa_to_virt(current_addr, vo);
    if (virt_addr) {
      byte_virt_addr = (unsigned char*)virt_addr;
      // On parcourt la page mémoire et on cherche si le mot est présent à n'importe quelle position
      for (i = 0; i < PAGE_SIZE - word_len; ++i) {
	if (memcmp(byte_virt_addr + i, target_word, word_len) == 0) {

	  /*mod = container_of(tgpa_to_virt(current_addr + i,vo), struct module, name);
	    if (mod->core_layout.size == 16384){
	    if(current_addr + i < MMIO_MEM_START) {
	    printk(KERN_CRIT "############# Address in first range tgpa %lx\n", current_addr + i);
	    } else if (current_addr + i >= FIRST_ADDRESS_PAST_32BITS && current_addr + i < FIRST_ADDRESS_PAST_32BITS + (vo->target_mem_size - MMIO_MEM_START)) {
	    printk(KERN_CRIT "############# Address in second range %lx\n", current_addr + i);
	    } else {
	    printk(KERN_CRIT "############# Error : Trying to use non-existent or unothorized region as target memory. TGPA 0x%lx\n", current_addr + i);
	    }

	    olu->start_addr = current_addr + i;
	    output = send_log_for_terminal(vo, olu);
	    printk(KERN_CRIT "Mot trouvé à tgpa %lx\n", current_addr + i);
	    printk(KERN_CRIT "Address of mod virt %lx, phys %lx in observer", mod, virt_to_phys(mod));
	    printk(KERN_CRIT "Module name : %s, module_base : %lx, module_size : %d, module next 0x%lx, module prev 0x%lx \n", mod->name, mod->core_layout.base, mod->core_layout.size, mod->list.next, mod->list.prev);
	    printk(KERN_CRIT "--- getting modules from mod  ---\n");

	    virt_addr2 = tgpa_to_virt(current_addr + i,vo);
	    } */
	}
      }
    } else {
	    printk(KERN_CRIT "Mappage échoué à %llx\n", current_addr);
    }
  }

  printk(KERN_CRIT "Mot '%s' non trouvé dans la mémoire\n", target_word);
  return (__u64)virt_addr2;
}


int find_address_in_memory(__u64 start_addr, __u64 end_addr, __u64 target_addr, struct virtio_obs_transporter* vo) {
  __u64 current_addr;
  void* virt_addr;
  unsigned char* byte_virt_addr;
  size_t i = 0;
  SECURITY_ACL_CHECK;
  for (current_addr = start_addr; current_addr < end_addr; current_addr += PAGE_SIZE) {
    virt_addr = tgpa_to_virt(current_addr, vo);
    if (virt_addr) {
      byte_virt_addr = (unsigned char*)virt_addr;
      // On parcourt la page mémoire pour rechercher l'adresse
      for (i = 0; i < PAGE_SIZE - sizeof(target_addr); ++i) {
	__u64* addr_ptr = (__u64*)(byte_virt_addr + i);
	if (*addr_ptr == target_addr) {
	  printk(KERN_INFO "Adresse trouvée à %llx\n", current_addr + i);
	  /* printk(KERN_CRIT "Adresse trouvée à 0x%lx\n", tgpa_to_virt(current_addr + i,vo));
	     mod = container_of(tgpa_to_virt(current_addr + i,vo), struct module, core_layout.size);
	     printk(KERN_CRIT "Module name : %s, module_base : %lx, module_size : %d, module next 0x%lx\n", mod->name, mod->core_layout.base, mod->core_layout.size, mod->list.next);
	     */
	  //return 0;  // Adresse trouvée
	}
      }
    } else {
      printk(KERN_WARNING "Mappage échoué à %llx\n", current_addr);
    }
  }

  printk(KERN_ERR "Adresse %llx non trouvée dans la mémoire\n", target_addr);
  return -1;  // Adresse non trouvée
}

struct task_struct* next_task_observer(struct task_struct* p, struct virtio_obs_transporter* vo) {
  SECURITY_ACL_CHECK;
	struct list_head* tmp_ptr;

	if (!p) {
		printk(KERN_ERR
		       "#### Error: Invalid task_struct pointer (NULL)\n");
		return NULL;
	}

	if (!p->tasks.next) {
		printk(KERN_ERR
		       "#### Error: Invalid tasks.next pointer (NULL) for task at %px\n",
		       p);
		return NULL;
	}

	tmp_ptr = (struct list_head *)tgva_to_virt((unsigned long)p->tasks.next,
						   vo);
	if (!tmp_ptr) {
		printk(KERN_ERR
		       "#### Error: tgva_to_virt failed for tasks.next=0x%lx\n",
		       (unsigned long)p->tasks.next);
		return NULL;
	}

	return list_entry_rcu(tmp_ptr, struct task_struct, tasks);
}

// -------------------------------- MAPLE TREE HANDLING ----------------------------
/*
 * Maple tree traversal implementation for target VM memory.
 * In Linux 6.x, mm->mmap was replaced by mm->mm_mt (maple tree).
 *
 * Node types:
 *   maple_dense (0)    - leaf (dense storage)
 *   maple_leaf_64 (1)  - leaf (contains actual entries like VMAs)
 *   maple_range_64 (2) - internal node (contains pointers to other nodes)
 *   maple_arange64 (3)- internal node with allocation gaps
 *
 * A type < maple_range_64 means it's a leaf node.
 */

#include <linux/maple_tree.h>
#include <linux/limits.h>

/* Constants for maple tree node handling */
#define OBS_MAPLE_NODE_MASK 255UL
#define OBS_MAPLE_NODE_TYPE_SHIFT 3
#define OBS_MAPLE_NODE_TYPE_MASK 0x0F

/* Check if the type is a leaf (contains actual data, not node pointers) */
static inline bool obs_ma_is_leaf(enum maple_type type)
{
	return type < maple_range_64;
}

/* Extract the pointer from an encoded maple entry (remove type bits) */
static inline void *obs_mte_to_node(void *entry)
{
	return (void *)((unsigned long)entry & ~OBS_MAPLE_NODE_MASK);
}

/* Get the node type from an encoded entry */
static inline enum maple_type obs_mte_node_type(void *entry)
{
	return ((unsigned long)entry >> OBS_MAPLE_NODE_TYPE_SHIFT) & OBS_MAPLE_NODE_TYPE_MASK;
}

/* Check if entry is a special reserved value (internal use) */
static inline bool obs_mt_is_reserved(void *entry)
{
	return ((unsigned long)entry < 4096) && ((unsigned long)entry & 2);
}

/*
 * obs_mt_find - Find an entry at or after the given index in target maple tree
 *
 * This function properly descends through multiple tree levels to find leaf entries.
 */
void *obs_mt_find(struct maple_tree *mt, struct virtio_obs_transporter *vo,
		  unsigned long *index, unsigned long max)
{
	void *enode;  /* encoded node (with type bits) */
	struct maple_node *node;
	enum maple_type type;
	unsigned long *pivots;
	void __rcu **slots;
	unsigned char offset, end;
	unsigned long idx = *index;
	unsigned long min = 0;
	int depth = 0;
	const int MAX_DEPTH = 16; /* safety limit */

	if (!mt)
		return NULL;

	enode = rcu_dereference(mt->ma_root);
	if (!enode)
		return NULL;

	/* Check if tree has only root entry (single entry stored directly) */
	if (!((unsigned long)enode & 2)) {
		/* Single entry tree - entry is stored directly in root */
		if (idx == 0 && max >= 0) {
			*index = 0;
			/* The root IS the entry (a VMA pointer) - translate it */
			return tgva_to_virt((unsigned long)enode, vo);
		}
		return NULL;
	}

	/* Traverse the tree, descending through internal nodes */
	node = tgva_to_virt((unsigned long)obs_mte_to_node(enode), vo);
	if (!node)
		return NULL;

	type = obs_mte_node_type(enode);

descend:
	if (depth++ > MAX_DEPTH) {
		pr_warn("obs_mt_find: max depth exceeded\n");
		return NULL;
	}

	/* Get pivots and slots based on node type */
	switch (type) {
	case maple_dense:
		/* Dense nodes: slots are indexed directly by value */
		if (idx < MAPLE_NODE_SLOTS) {
			void *entry = rcu_dereference(node->slot[idx]);
			if (entry && !obs_mt_is_reserved(entry)) {
				*index = idx;
				return tgva_to_virt((unsigned long)entry, vo);
			}
		}
		return NULL;

	case maple_leaf_64:
		/* Leaf node - contains actual entries (VMAs) */
		pivots = node->mr64.pivot;
		slots = node->mr64.slot;
		end = node->mr64.meta.end;

		for (offset = 0; offset <= end; offset++) {
			unsigned long pivot = (offset < MAPLE_RANGE64_SLOTS - 1) ?
					      pivots[offset] : ULONG_MAX;

			if (pivot < idx) {
				min = pivot + 1;
				continue;
			}

			if (pivot > max)
				return NULL;

			/* Found a slot that covers our index */
			{
				void *entry = rcu_dereference(slots[offset]);
				if (entry && !obs_mt_is_reserved(entry)) {
					*index = (min > idx) ? min : idx;
					return tgva_to_virt((unsigned long)entry, vo);
				}
			}
			min = pivot + 1;
		}
		return NULL;

	case maple_range_64:
		/* Internal node - contains pointers to other nodes */
		pivots = node->mr64.pivot;
		slots = node->mr64.slot;
		end = node->mr64.meta.end;

		for (offset = 0; offset <= end; offset++) {
			unsigned long pivot = (offset < MAPLE_RANGE64_SLOTS - 1) ?
					      pivots[offset] : ULONG_MAX;

			if (pivot < idx) {
				min = pivot + 1;
				continue;
			}

			/* Descend into this child node */
			{
				void *child = rcu_dereference(slots[offset]);
				if (child) {
					enode = child;
					node = tgva_to_virt((unsigned long)obs_mte_to_node(child), vo);
					if (!node)
						return NULL;
					type = obs_mte_node_type(child);
					goto descend;
				}
			}
			min = pivot + 1;
		}
		return NULL;

	case maple_arange_64:
		/* Internal node with allocation gaps */
		pivots = node->ma64.pivot;
		slots = node->ma64.slot;
		end = node->ma64.meta.end;

		for (offset = 0; offset <= end; offset++) {
			unsigned long pivot = (offset < MAPLE_ARANGE64_SLOTS - 1) ?
					      pivots[offset] : ULONG_MAX;

			if (pivot < idx) {
				min = pivot + 1;
				continue;
			}

			/* Descend into this child node */
			{
				void *child = rcu_dereference(slots[offset]);
				if (child) {
					enode = child;
					node = tgva_to_virt((unsigned long)obs_mte_to_node(child), vo);
					if (!node)
						return NULL;
					type = obs_mte_node_type(child);
					goto descend;
				}
			}
			min = pivot + 1;
		}
		return NULL;

	default:
		return NULL;
	}
}

/*
 * obs_mt_first - Get the first entry from a maple tree
 */
void *obs_mt_first(struct maple_tree *mt, struct virtio_obs_transporter *vo,
		   unsigned long *index)
{
	*index = 0;
	return obs_mt_find(mt, vo, index, ULONG_MAX);
}

/*
 * obs_mt_next - Get the next entry after the current index
 *
 * This is a simplified implementation that finds the next entry by
 * calling obs_mt_find with index+1. A more efficient implementation
 * would track position in the tree, but this works correctly.
 */
void *obs_mt_next(struct maple_tree *mt, struct virtio_obs_transporter *vo,
		  unsigned long *index)
{
	unsigned long next_idx;
	void *entry;

	if (!mt || *index == ULONG_MAX)
		return NULL;

	/*
	 * For VMA iteration, the next VMA starts after the current one ends.
	 * The index is typically set to vm_start, so we increment by 1 to
	 * find the next entry.
	 */
	next_idx = *index + 1;
	entry = obs_mt_find(mt, vo, &next_idx, ULONG_MAX);
	if (entry)
		*index = next_idx;
	return entry;
}

// -------------------------------- END MAPLE TREE HANDLING ----------------------------

// -------------------------------- MEMORY ALLOCATION --------------------------------

static inline unsigned long
page_address_to_observer(struct page *guest_page_tgva,
			 struct virtio_obs_transporter *vo)
{
	unsigned long pfn;
	phys_addr_t phys_addr;
	struct symbol_entry *vmemmap_sym;
	unsigned long guest_vmemmap_base;

	/* NOTE: guest_page_tgva is already a TGVA (guest virtual address)
	 * from list_entry(guest_root_lh->next, ...), not an observer pointer
	 */

	/* Step 1: Get the guest's vmemmap base address (TGVA) 
	 * On x86_64, vmemmap points to struct page array at a known address
	 * Typically 0xffffea0000000000 for 4-level paging
	 */
	if (target_vmemmap_base != 0) {
		guest_vmemmap_base = target_vmemmap_base;
	} else {
		guest_vmemmap_base = 0xffffea0000000000UL;
	}

	/* Step 2: Calculate PFN from guest's vmemmap layout
	 * guest_page_tgva is already a TGVA in the guest's vmemmap
	 * PFN = (page_addr - vmemmap_base) / sizeof(struct page)
	 */
	pfn = ((unsigned long)guest_page_tgva - guest_vmemmap_base) /
	      sizeof(struct page);

	/* Step 3: Convert PFN → physical address */
	phys_addr = PFN_PHYS(pfn);

	/* Step 4: Convert physical address → observer virtual address */
	return (unsigned long)tgpa_to_virt((__u64)phys_addr, vo);
}

static inline unsigned long
target_pfn_to_tgva(unsigned long pfn, struct virtio_obs_transporter *vo)
{
	unsigned long phys_addr;
	phys_addr = PFN_PHYS(pfn);
	return (unsigned long)tgpa_to_tgva(phys_addr);
}

// Inspired from the expand function in mm/page_alloc.c, but adapted for target guest
static void expand_observer(struct virtio_obs_transporter *vo,
			    struct pglist_data *guest_data, struct page *page,
			    unsigned long page_pfn, int low, int high,
			    enum zone_type zone, enum migratetype migrate)
{
	unsigned int size = 1 << high;
	struct symbol_entry *vmemmap_sym;
	unsigned long guest_vmemmap_base;
	__u64 buddy_page_tgva_vmemmap;
	__u64 buddy_list_tgva;
	struct page *buddy_page;

	// Get guest vmemmap base to calculate buddy addresses in vmemmap space
	if (target_vmemmap_base != 0) {
		guest_vmemmap_base = target_vmemmap_base;
	} else {
		guest_vmemmap_base = 0xffffea0000000000UL;
	}

	while (high > low) {
		high--;
		size >>= 1;

		// Calculate buddy page TGVA in vmemmap (not using &page[size])
		// Buddy is at: vmemmap_base + (page_pfn + size) * sizeof(struct page)
		buddy_page_tgva_vmemmap =
			guest_vmemmap_base +
			((page_pfn + size) * sizeof(struct page));

		// Translate to observer virtual to access the structure
		buddy_page = (struct page *)tgva_to_virt(
			buddy_page_tgva_vmemmap, vo);

		// Réinsérer le buddy dans la freelist
		struct list_head *guest_root_lh = &guest_data->node_zones[zone]
							   .free_area[high]
							   .free_list[migrate];

		// Convert guest_root_lh (observer virt) to TGVA for storage in guest structures
		__u64 guest_root_lh_tgva =
			virt_to_tgva((__u64)guest_root_lh, vo);

		// Ajouter en tête de liste - stocke des TGVA dans les structures du guest
		buddy_page->buddy_list.next = guest_root_lh->next;
		buddy_page->buddy_list.prev =
			(struct list_head *)guest_root_lh_tgva;

		// Calculate buddy_list TGVA in vmemmap space
		buddy_list_tgva = buddy_page_tgva_vmemmap +
				  offsetof(struct page, buddy_list);

		// Mettre à jour les voisins - use vmemmap TGVA, not direct mapping
		((struct list_head *)tgva_to_virt((u64)guest_root_lh->next, vo))
			->prev = (struct list_head *)buddy_list_tgva;
		guest_root_lh->next = (struct list_head *)buddy_list_tgva;

		// Marquer comme buddy et mémoriser l'ordre
		__SetPageBuddy(buddy_page);
		set_page_private(buddy_page, high);

		// Incrémenter le compteur
		guest_data->node_zones[zone].free_area[high].nr_free++;
	}
}

// Find a buddy page for coalescing during free
static struct page *remote_find_buddy_page(struct virtio_obs_transporter *vo,
					   struct pglist_data *guest_data,
					   struct page *page, unsigned long pfn,
					   unsigned int order,
					   enum zone_type zone,
					   unsigned long *buddy_pfn_out)
{
	unsigned long buddy_pfn = pfn ^ (1 << order);
	struct page *buddy;
	__u64 buddy_tgva_vmemmap;
	unsigned long guest_vmemmap_base;

	// Get guest vmemmap base
	if (target_vmemmap_base != 0) {
		guest_vmemmap_base = target_vmemmap_base;
	} else {
		guest_vmemmap_base = 0xffffea0000000000UL;
	}

	// Calculate buddy address in guest vmemmap (not using pfn_to_page!)
	buddy_tgva_vmemmap =
		guest_vmemmap_base + (buddy_pfn * sizeof(struct page));
	buddy = (struct page *)tgva_to_virt(buddy_tgva_vmemmap, vo);

	// Check if the buddy is free (PageBuddy flag)
	if (!PageBuddy(buddy))
		return NULL;

	// Check order
	if (page_private(buddy) != order)
		return NULL;

	// Valid buddy
	if (buddy_pfn_out)
		*buddy_pfn_out = buddy_pfn;

	return buddy;
}

struct remote_alloc_entry *find_remote_alloc_entry(void *addr)
{
	struct remote_alloc_entry *entry;
	spin_lock(&remote_alloc_lock);
	list_for_each_entry(entry, &remote_alloc_list, list) {
		if (entry->addr == addr) {
			spin_unlock(&remote_alloc_lock);
			return entry;
		}
	}
	spin_unlock(&remote_alloc_lock);
	return NULL;
}

static struct remote_alloc_entry *
__target_get_pages(struct virtio_obs_transporter *vo, u8 order)
{
	int current_order;
	struct pglist_data **guest_list_data;
	struct pglist_data *guest_data;
	struct page *guest_page = NULL;
	struct list_head *guest_lh = NULL;
	void *pg_vmemmap_addr = NULL;
	unsigned long page_pfn;
	u8 *addr;
	struct remote_alloc_entry *entry;
	struct symbol_entry *sym_entry;
	unsigned int *nr_online_nodes_ptr;
	unsigned int num_nodes;
	int node;
	enum zone_type zone;
	enum migratetype migrate;
	int found = 0;
	int found_node = 0;
	__u64 head_tgva;
	SECURITY_ACL_CHECK;

	// Zone/migratetype combinations to try (in order of preference)
	// Note: ZONE_DMA32 is used for systems with <4GB RAM (like 1GB VMs)
	static const struct {
		enum zone_type zone;
		enum migratetype migrate;
	} zone_migrate_combos[] = {
		{ ZONE_DMA32,
		  MIGRATE_UNMOVABLE }, // Try DMA32 first (for <4GB systems)
		{ ZONE_DMA32, MIGRATE_MOVABLE },
		{ ZONE_NORMAL,
		  MIGRATE_UNMOVABLE }, // Then NORMAL (for >4GB systems)
		{ ZONE_NORMAL, MIGRATE_MOVABLE },
		{ ZONE_MOVABLE, MIGRATE_MOVABLE },
	};
	int num_combos = ARRAY_SIZE(zone_migrate_combos);
	int combo_idx;

	pr_crit("Requested allocation: order=%d (size=%lu bytes)\n", order,
		PAGE_SIZE << order);

	// Get the number of online NUMA nodes
	sym_entry = find_symbol_by_name("nr_online_nodes");
	if (sym_entry) {
		nr_online_nodes_ptr = (unsigned int *)sym_entry->st_address;
		nr_online_nodes_ptr =
			tgva_to_virt((unsigned long)nr_online_nodes_ptr, vo);
		num_nodes = *nr_online_nodes_ptr;
	} else {
		// Fallback: assume single node (UMA)
		num_nodes = 1;
	}

	// Get the node_data array
	sym_entry = find_symbol_by_name("node_data");
	if (!sym_entry) {
		pr_crit("[ERROR] Unable to lookup node_data symbol in target VM\n");
		return NULL;
	}
	guest_list_data = (struct pglist_data **)sym_entry->st_address;
	guest_list_data = tgva_to_virt((unsigned long)(guest_list_data), vo);

	// Iterate over all NUMA nodes
	for (node = 0; node < num_nodes && !found; node++) {
		// Get pglist_data for this node
		if (!guest_list_data[node]) {
			continue;
		}

		guest_data = tgva_to_virt(
			(unsigned long)(guest_list_data[node]), vo);

		// Try each zone/migratetype combination
		for (combo_idx = 0; combo_idx < num_combos && !found;
		     combo_idx++) {
			zone = zone_migrate_combos[combo_idx].zone;
			migrate = zone_migrate_combos[combo_idx].migrate;

			// Check if this zone exists on this node
			if (guest_data->node_zones[zone].present_pages == 0) {
				continue;
			}

			obs_queued_spin_lock(vo,
					     (raw_spinlock_t *)&guest_data
						     ->node_zones[zone]
						     .lock,
					     target_qnodes);

			// Search for free pages from requested order up to MAX_PAGE_ORDER
			for (current_order = order;
			     current_order <= MAX_PAGE_ORDER; current_order++) {
				struct list_head *guest_root_lh =
					&guest_data->node_zones[zone]
						 .free_area[current_order]
						 .free_list[migrate];

				// Calculate head address in TGVA for comparison
				head_tgva =
					virt_to_tgva((__u64)guest_root_lh, vo);

				// Check if list is non-empty: next should not point to head itself
				if ((__u64)guest_root_lh->next != head_tgva) {
					pg_vmemmap_addr = list_entry(
						guest_root_lh->next,
						struct page, buddy_list);

					guest_lh = tgva_to_virt(
						(u64)guest_root_lh->next, vo);

					found = 1;
					found_node = node;
					break;
				}
			}

			if (!found) {
				obs_queued_spin_unlock(
					vo, (raw_spinlock_t *)&guest_data
						    ->node_zones[zone]
						    .lock);
			}
		}
	}

	if (!found) {
		pr_crit("[ERROR] No free pages found for order %d on any node/zone/migratetype\n",
			order);
		return NULL;
	}

	// At this point we have the lock and found a page
	guest_page = list_entry(guest_lh, struct page, buddy_list);

	// Remove from the free list
	struct list_head *prev_gva = guest_page->buddy_list.prev;
	struct list_head *next_gva = guest_page->buddy_list.next;

	((struct list_head *)tgva_to_virt((u64)next_gva, vo))->prev = prev_gva;
	((struct list_head *)tgva_to_virt((u64)prev_gva, vo))->next = next_gva;

	guest_page->buddy_list.next = LIST_POISON1;
	guest_page->buddy_list.prev = LIST_POISON2;

	__ClearPageBuddy(guest_page);
	set_page_private(guest_page, 0);
	guest_data->node_zones[zone].free_area[current_order].nr_free--;

	page_pfn = page_to_pfn(
		(struct page *)
			pg_vmemmap_addr); //FIX avoid using page_to_pfn and compute directly

	// Split if we got higher order pages
	if (current_order > order) {
		expand_observer(vo, guest_data, guest_page, page_pfn, order,
				current_order, zone, migrate);
	}

	obs_queued_spin_unlock(
		vo, (raw_spinlock_t *)&guest_data->node_zones[zone].lock);

	addr = (void *)page_address_to_observer(pg_vmemmap_addr, vo);

	/* Clear the memory */
	memset(addr, 0, PAGE_SIZE << order);

	// Track the allocation
	entry = kmalloc(sizeof(*entry), GFP_ATOMIC);
	if (entry) {
		entry->addr = addr;
		entry->guest_page = guest_page;
		entry->guest_page_tgva = pg_vmemmap_addr;
		entry->pfn = page_pfn;
		entry->order = order;
		entry->zone = zone;
		entry->node_id = found_node;
		entry->migratetype = migrate;
		entry->tgva = target_pfn_to_tgva(page_pfn, vo);
		entry->mapping_start = 0;
		entry->mapping_size = 0;
		spin_lock(&remote_alloc_lock);
		list_add(&entry->list, &remote_alloc_list);
		spin_unlock(&remote_alloc_lock);
	} else {
		pr_crit("[WARNING] Failed to allocate tracking entry!\n");
	}

	pr_crit("Allocated %lu bytes at %px (order=%d, zone=%d, node=%d)\n",
		PAGE_SIZE << order, addr, order, zone, found_node);
	return entry;
}

static int __target_put_pages(struct virtio_obs_transporter *vo, void *addr)
{
	SECURITY_ACL_CHECK;
	struct remote_alloc_entry *entry, *tmp;
	struct pglist_data **guest_list_data;
	struct pglist_data *guest_data;
	struct page *page;
	unsigned long pfn;
	unsigned int order;
	unsigned int initial_order;
	enum zone_type zone;
	enum migratetype migrate;
	int node_id;
	bool found = false;

	pr_crit("Freeing address: %px\n", addr);

	// Find the allocation entry
	spin_lock(&remote_alloc_lock);
	list_for_each_entry_safe(entry, tmp, &remote_alloc_list, list) {
		if (entry->addr == addr) {
			page = entry->guest_page;
			pfn = entry->pfn;
			order = entry->order;
			initial_order = entry->order;
			zone = entry->zone;
			node_id = entry->node_id;
			migrate = entry->migratetype;
			list_del(&entry->list);
			kfree(entry);
			found = true;
			break;
		}
	}
	spin_unlock(&remote_alloc_lock);

	if (!found) {
		pr_crit("[ERROR] Address %px not found in allocation list\n",
			addr);
		return -EINVAL;
	}

	guest_list_data =
		(struct pglist_data **)find_symbol_by_name("node_data")
			->st_address;
	if (!guest_list_data) {
		pr_crit("[ERROR] Unable to lookup node_data symbol in target VM\n");
		return -EINVAL;
	}
	guest_list_data = tgva_to_virt((unsigned long)(guest_list_data), vo);

	// Use the stored node_id to get the correct pglist_data
	guest_data =
		tgva_to_virt((unsigned long)(guest_list_data[node_id]), vo);

	// Get guest vmemmap base
	unsigned long guest_vmemmap_base;

	if (target_vmemmap_base != 0) {
		guest_vmemmap_base = target_vmemmap_base;
	} else {
		guest_vmemmap_base = 0xffffea0000000000UL;
	}

	obs_queued_spin_lock(
		vo, (raw_spinlock_t *)&guest_data->node_zones[zone].lock,
		target_qnodes);

	// Buddy coalescing loop: try to merge with buddy at each level
	while (order < MAX_PAGE_ORDER) {
		unsigned long buddy_pfn;
		unsigned long combined_pfn;
		struct page *buddy;
		__u64 page_tgva_vmemmap;

		// Find the buddy
		buddy = remote_find_buddy_page(vo, guest_data, page, pfn, order,
					       zone, &buddy_pfn);

		// If no free buddy, stop coalescing
		if (!buddy)
			break;

		// Remove buddy from freelist
		struct list_head *prev_gva = buddy->buddy_list.prev;
		struct list_head *next_gva = buddy->buddy_list.next;

		((struct list_head *)tgva_to_virt((unsigned long)next_gva, vo))
			->prev = prev_gva;
		((struct list_head *)tgva_to_virt((unsigned long)prev_gva, vo))
			->next = next_gva;

		buddy->buddy_list.next = LIST_POISON1;
		buddy->buddy_list.prev = LIST_POISON2;

		__ClearPageBuddy(buddy);
		set_page_private(buddy, 0);
		guest_data->node_zones[zone].free_area[order].nr_free--;

		// Calculate merged page (the one with the lowest PFN)
		combined_pfn = buddy_pfn & pfn;

		// Calculate the coalesced page address in vmemmap
		page_tgva_vmemmap = guest_vmemmap_base +
				    (combined_pfn * sizeof(struct page));
		page = (struct page *)tgva_to_virt(page_tgva_vmemmap, vo);
		pfn = combined_pfn;

		// Move to next order
		order++;
	}

	// Add final page (possibly coalesced) to freelist
	__u64 page_tgva_vmemmap =
		guest_vmemmap_base + (pfn * sizeof(struct page));
	__u64 page_buddy_list_tgva =
		page_tgva_vmemmap + offsetof(struct page, buddy_list);

	struct list_head *guest_root_lh = &guest_data->node_zones[zone]
						   .free_area[order]
						   .free_list[migrate];

	// Add at head of list
	page->buddy_list.next = guest_root_lh->next;
	page->buddy_list.prev =
		(struct list_head *)virt_to_tgva((__u64)guest_root_lh, vo);

	// Update neighbors
	((struct list_head *)tgva_to_virt((unsigned long)guest_root_lh->next,
					  vo))
		->prev = (struct list_head *)page_buddy_list_tgva;
	guest_root_lh->next = (struct list_head *)page_buddy_list_tgva;

	// Mark as buddy and store order
	__SetPageBuddy(page);
	set_page_private(page, order);

	// Increment counter
	guest_data->node_zones[zone].free_area[order].nr_free++;

	obs_queued_spin_unlock(
		vo, (raw_spinlock_t *)&guest_data->node_zones[zone].lock);

	pr_crit("Freed %px (initial order %u, final order: %u)\n", addr,
		initial_order, order);
	return 0;
}

/*
 * Page table population helpers for target_remap_range.
 * Allocate intermediate page table pages using __target_get_pages()
 * and populate parent entries with the guest physical address.
 */

static int target_populate_pud(struct virtio_obs_transporter *vo, p4d_t *p4d)
{
	struct remote_alloc_entry *pt_entry;

	pt_entry = __target_get_pages(vo, 0);
	if (!pt_entry)
		return -ENOMEM;

	set_p4d(p4d, __p4d(_PAGE_TABLE | PFN_PHYS(pt_entry->pfn)));
	return 0;
}

static int target_populate_pmd(struct virtio_obs_transporter *vo, pud_t *pud)
{
	struct remote_alloc_entry *pt_entry;

	pt_entry = __target_get_pages(vo, 0);
	if (!pt_entry)
		return -ENOMEM;

	set_pud(pud, __pud(_PAGE_TABLE | PFN_PHYS(pt_entry->pfn)));
	return 0;
}

static int target_populate_pte(struct virtio_obs_transporter *vo, pmd_t *pmd)
{
	struct remote_alloc_entry *pt_entry;

	pt_entry = __target_get_pages(vo, 0);
	if (!pt_entry)
		return -ENOMEM;

	set_pmd(pmd, __pmd(_PAGE_TABLE | PFN_PHYS(pt_entry->pfn)));
	return 0;
}

int target_remap_range(struct virtio_obs_transporter *vo,
		       struct remote_alloc_entry *entry,
		       unsigned long start_addr, size_t size)
{
	SECURITY_ACL_CHECK;
	unsigned long addr, end;
	unsigned long pfn;
	pgd_t *pgd;
	p4d_t *p4d;
	pud_t *pud;
	pmd_t *pmd;
	pte_t *ptep;
	pgprot_t prot = PAGE_KERNEL_EXEC;
	unsigned long nr_pages;
	unsigned long page_idx = 0;

	if (!entry || !size)
		return -EINVAL;

	if (target_init_mm == NULL || target_init_mm->pgd == NULL)
		return -EINVAL;

	addr = start_addr;
	end = start_addr + size;
	nr_pages = (size + PAGE_SIZE - 1) >> PAGE_SHIFT;
	pfn = entry->pfn;

	while (addr < end && page_idx < nr_pages) {
		/* PGD -- must already exist */
		pgd = target_pgd_offset_k(addr, vo);
		if (target_pgd_none(pgd->pgd)) {
			pr_crit("[remap] PGD none for addr 0x%lx\n", addr);
			return -ENOMEM;
		}

		/* P4D */
		p4d = target_p4d_offset(pgd, addr, vo);

		/* PUD -- allocate if P4D entry is empty */
		if (target_p4d_none(p4d->p4d)) {
			if (target_populate_pud(vo, p4d))
				return -ENOMEM;
		}
		pud = target_pud_offset(p4d, addr, vo);

		if (target_pud_bad(pud->pud)) {
			pr_crit("[remap] PUD bad for addr 0x%lx\n", addr);
			return -ENOMEM;
		}

		/* PMD -- allocate if PUD entry is empty */
		if (target_pud_none(pud->pud)) {
			if (target_populate_pmd(vo, pud))
				return -ENOMEM;
		}
		pmd = target_pmd_offset(pud, addr, vo);

		/* PTE table -- allocate if PMD entry is empty */
		if (target_pmd_none(pmd->pmd)) {
			if (target_populate_pte(vo, pmd))
				return -ENOMEM;
		}
		/* Check if PMD is a huge page (2MB) - must check AFTER none check */
		else if (pmd->pmd & _PAGE_PSE) {
			pr_crit("[remap] PMD is a huge page at addr 0x%lx (pmd=0x%lx)\n",
				addr, pmd->pmd);
			pr_crit("[remap] Cannot remap over existing huge page - choose different address\n");
			return -EINVAL;
		}
		/* Verify PMD is valid page table entry */
		else if (target_pmd_bad(pmd->pmd)) {
			pr_crit("[remap] PMD bad for addr 0x%lx (pmd=0x%lx)\n",
				addr, pmd->pmd);
			return -ENOMEM;
		}
		ptep = target_pte_offset_k(pmd, addr, vo);

		/* Install the final mapping */
		set_pte(ptep, pfn_pte(pfn + page_idx, prot));

		page_idx++;
		addr += PAGE_SIZE;
	}

	entry->mapping_start = start_addr;
	entry->mapping_size = size;

	pr_crit("[remap] Mapped %lu pages at 0x%lx (pfn base 0x%lx)\n",
		page_idx, start_addr, pfn);
	return 0;
}

void target_unmap_range(struct virtio_obs_transporter *vo,
			struct remote_alloc_entry *entry,
			unsigned long start_addr, size_t size)
{
	unsigned long addr, end;
	pgd_t *pgd;
	p4d_t *p4d;
	pud_t *pud;
	pmd_t *pmd;
	pte_t *ptep;
	unsigned long nr_cleared = 0;

	if (!entry || !size)
		return;

	if (target_init_mm == NULL || target_init_mm->pgd == NULL)
		return;

	addr = start_addr;
	end = start_addr + size;

	/* Walk the target page table and clear PTEs */
	while (addr < end) {
		pgd = target_pgd_offset_k(addr, vo);
		if (target_pgd_none(pgd->pgd))
			goto next;

		p4d = target_p4d_offset(pgd, addr, vo);
		if (target_p4d_none(p4d->p4d))
			goto next;

		pud = target_pud_offset(p4d, addr, vo);
		if (target_pud_none(pud->pud) || target_pud_bad(pud->pud))
			goto next;

		pmd = target_pmd_offset(pud, addr, vo);
		if (target_pmd_none(pmd->pmd) || target_pmd_bad(pmd->pmd))
			goto next;

		ptep = target_pte_offset_k(pmd, addr, vo);

		if (is_target_pte_present(*ptep)) {
			set_pte(ptep, __pte(0));
			nr_cleared++;
		}
next:
		addr += PAGE_SIZE;
	}

	entry->mapping_start = 0;
	entry->mapping_size = 0;

	pr_crit("[unmap] Cleared %lu PTEs from 0x%lx (size %zu)\n", nr_cleared,
		start_addr, size);
}

void *target_get_pages_remap(struct virtio_obs_transporter *vo, u8 order,
			     unsigned long start_addr, size_t size)
{
	SECURITY_ACL_CHECK;
	struct remote_alloc_entry *entry;
	void *addr;
	entry = __target_get_pages(vo, order);
	if (!entry) {
		return NULL;
	}
	//TODO Remap pages into the target page table
	addr = entry->addr;
	if (target_remap_range(vo, entry, start_addr, size) != 0) {
		// Failed to remap, free pages and return NULL
		__target_put_pages(vo, addr);
		return NULL;
	}
	return addr;
}

void *target_get_pages(struct virtio_obs_transporter *vo, u8 order)
{
	SECURITY_ACL_CHECK;
	struct remote_alloc_entry *entry;
	void *addr;
	entry = __target_get_pages(vo, order);
	if (!entry) {
		return NULL;
	}
	addr = entry->addr;

	return addr;
}

int target_put_pages_remap(struct virtio_obs_transporter *vo, void *addr,
			   unsigned long start_addr, size_t size)
{
	SECURITY_ACL_CHECK;
	//Find the entry of addr in remote_allocation_list
	struct remote_alloc_entry *entry;
	int found = 0;
	spin_lock(&remote_alloc_lock);
	list_for_each_entry(entry, &remote_alloc_list, list) {
		if (entry->addr == addr) {
			found = 1;
			break;
		}
	}
	spin_unlock(&remote_alloc_lock);
	if (!found) {
		pr_crit("[ERROR] Address %px not found in allocation list\n",
			addr);
		return -EINVAL;
	}
	target_unmap_range(vo, entry, start_addr, size);
	return __target_put_pages(vo, addr);
}

int target_put_pages(struct virtio_obs_transporter *vo, void *addr)
{
	SECURITY_ACL_CHECK;
	return __target_put_pages(vo, addr);
}