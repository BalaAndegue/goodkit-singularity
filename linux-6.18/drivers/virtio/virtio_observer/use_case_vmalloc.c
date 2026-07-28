#include "asm-generic/int-ll64.h"
#include "asm/current.h"
#include "asm/pgtable_64_types.h"
#include "linux/cred.h"
#include "linux/delay.h"
#include "linux/mmzone.h"
#include "linux/numa.h"
#include "linux/panic.h"
#include "linux/perf_event.h"
#include "linux/printk.h"
#include "linux/sem.h"
#include "linux/spinlock.h"
#include "linux/types.h"
#include "vdso/page.h"
#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
//#include <linux/virtio_observer_uc_fentry.h>
#include <linux/virtio_observer_uc_vmalloc.h>

#include <linux/virtio_observer_debuger.h>

#include <linux/mm.h>
#include <linux/gfp_types.h>

#include <linux/btf.h>

#include <linux/bpf.h>

#include <linux/virtio_observer_tools.h>
#include <asm/pgalloc.h>


// a metre dans un header
// prend une addresse de la guest qui est dans la zone vmemmap est retourne une addresse physique puis chope la direct maping est return l'adresse virtuel
#define vmemmap_to_virt(addr)  tgpa_to_virt((u64)target_vmemmap_to_tpa((u64)addr,vo),vo)
// #define page_address	// u8 * mem = direct_tgva_to_virt((u64)page_address(pg_vmemmap_addr), vo) ;



//its possible that you get higher horder
// return guest page local struct
void * guest_get_pages(struct virtio_obs_transporter* vo, u8 order){
	int retry=0;
	enum migratetype migrate =  MIGRATE_UNMOVABLE;
	enum zone_type zone = ZONE_NORMAL;

	int factor = order;
	
	/// traduction addr pgliste local to guest pglist addr usable par observer 
	struct pglist_data ** guest_list_data = direct_tgva_to_virt((__u64)node_data,vo);
	struct pglist_data * guest_data = direct_tgva_to_virt((__u64)*guest_list_data,vo);

	// Same mais utilisant table symbole duffy
	// guest_list_data = (struct pglist_data **)find_symbol_by_name("node_data")->st_address;
	// guest_list_data = direct_tgva_to_virt((__u64)guest_list_data,vo);
	// node_data = direct_tgva_to_virt((__u64)*(void**)guest_list_data,vo);

	retry:

	///lock	
	spin_lock(&guest_data->node_zones[zone].lock);

	//find page arbitrary order
	struct list_head *guest_lh = NULL;
	enum zone_type sel_zone = ZONE_NORMAL;
	void * pg_vmemmap_addr=0;
	for(; factor<=MAX_PAGE_ORDER; factor++){
		
		struct list_head * guest_root_lh = &guest_data->node_zones[zone].free_area[factor].free_list[migrate];
		guest_lh = virt_to_tgva(guest_root_lh, vo) != (u64)guest_root_lh->next ?vmemmap_to_virt(guest_root_lh->next) :NULL;
		
		if(guest_lh){
			pg_vmemmap_addr = list_entry(guest_root_lh->next,struct page,buddy_list);
			break;
		}
	}
	if(!guest_lh){
		spin_unlock(&guest_data->node_zones[zone].lock);
		factor=0;
		retry++;
		if (retry>4) {
			sel_zone = ZONE_MOVABLE;
			pr_err("/!\\ allocation not working TODO retry ZONE_MOVABLE...\n");
		}else {
			pr_err("/!\\ allocation not working TODO retry NORMAL...\n");
		}
		if (retry >10) {
			panic("IMPOSIBLE TO DO REMOTE ALLOC");
		}
		msleep(250);
		goto retry;
	}

	struct page * guest_page  = list_entry(guest_lh,struct page,buddy_list);

	// deletion part
	struct list_head * prev_gva, *next_gva;

	prev_gva = guest_page->buddy_list.prev;
	next_gva = guest_page->buddy_list.next;

	((struct list_head*)vmemmap_to_virt(next_gva))->prev = prev_gva;
	((struct list_head*)vmemmap_to_virt(prev_gva))->next = next_gva;
	
	guest_page->buddy_list.next = LIST_POISON1;
	guest_page->buddy_list.prev = LIST_POISON2;
	
	
	__ClearPageBuddy(guest_page);
	set_page_private(guest_page, 0);
	guest_data->node_zones[zone].free_area[factor].nr_free--;
	
	//unlock
	spin_unlock(&guest_data->node_zones[zone].lock);
	
	u8 * mem = direct_tgva_to_virt((u64)page_address(pg_vmemmap_addr), vo) ;

	//because page need to be zerozied
	clear_page(mem);

	return mem; 
}



////// vmap LINK PG

// // broken
// take a guest page that accessible under the observer address and convert it to address of the page under direct map 
//page to virt not working because PFN of the phys addr of the guest page residing iside the observer don't make sense
//so we need to shift adress to the guest befort making the pfn
// #define target_page_to_virt(azer) tgpa_to_virt(PFN_PHYS(page_to_pfn((struct page*)virt_to_tgpa((u64)azer,vo))),vo)



struct ptdesc *target_pagetable_alloc_noprof(gfp_t gfp, unsigned int order,struct virtio_obs_transporter* vo);


static inline void *target_ptdesc_address(const struct ptdesc *pt,struct virtio_obs_transporter* vo){
	return direct_tgva_to_virt((u64)page_to_virt( &((struct folio *)pt)->page),vo);
}

// tt les fonction offset doive exister deja  doive etre link
// remplacer tt les alloc page par un getpage


// les fonction alloc doive bouffer une addresse shift est out l'addresse shift

// faire un target_init_mm en init_mm_target
//pages on peut l'utiliser shifter

//pte

#include <asm-generic/pgalloc.h>


static inline void target_pmd_populate_kernel(struct mm_struct *mm,
				       pmd_t *pmd, pte_t *pte)
{
	paravirt_alloc_pte(mm, __pa(pte) >> PAGE_SHIFT);//<=== wtf
	set_pmd(pmd, __pmd(__pa(pte) | _PAGE_TABLE));
}

int target___pte_alloc_kernel(pmd_t *pmd,struct virtio_obs_transporter* vo)
{
	//alloc_pages_noprof
	//alloc_frozen_pages_noprof
	
	//sur papier on utilise le descriptore comme un folio mais ne vrais on utilise que des champ de page donc safe
	struct ptdesc *ptdesc = target_pagetable_alloc_noprof(GFP_PGTABLE_KERNEL & ~__GFP_HIGHMEM, 0,vo);

	if (!ptdesc)
		return 1;

		//maybe check PMD befor like not need make usleess alloc and free
	pte_t *new  = target_ptdesc_address(ptdesc,vo);//<== need to get physical address need rewrite
	pr_err("alloc PTE %px for pmd %px\n",new,pmd);
	
	if (!new)
		return -ENOMEM;

	spin_lock(&target_init_mm->page_table_lock);
	if (likely(pmd_none(*pmd))) {	/* Has another populated it ? */
		// smp_wmb(); /* See comment in pmd_install() */
		target_pmd_populate_kernel(target_init_mm, pmd, new); /////<====populate ?
		new = NULL;
	}
	spin_unlock(&target_init_mm->page_table_lock);

	//dont free LOL if the pte already existe
	return 0;
}

 //<= la faut aussi modifier les allco
#define target_pte_alloc_kernel_track(pmd, address, mask,vo)			\
	(unlikely(pmd_none(*(pmd))) &&					\
	  (target___pte_alloc_kernel(pmd,vo) || ({*(mask)|=PGTBL_PMD_MODIFIED;0;}))?\
		NULL: target_pte_offset_k(pmd, address,vo))//<= la faut modifier

static int target_vmap_pages_pte_range(pmd_t *pmd, unsigned long addr,
		unsigned long end, pgprot_t prot, struct page **pages, int *nr,
		pgtbl_mod_mask *mask,struct virtio_obs_transporter* vo)
{
	pte_t *pte;

	/*
	 * nr is a running index into the array which helps higher level
	 * callers keep track of where we're up to.
	 */

	pte = target_pte_alloc_kernel_track(pmd, addr, mask,vo); //<==== aloc page ?
	pr_err("pte: %px, pmd: %px, addr: %lx\n",pte,pmd,addr);
	if (!pte)
		return -ENOMEM;
	do {
		struct page *page = pages[*nr];

		if (WARN_ON(!pte_none(ptep_get(pte))))
			return -EBUSY;
		if (WARN_ON(!page))
			return -ENOMEM;
		if (WARN_ON(!pfn_valid(page_to_pfn(page))))
			return -EINVAL;
		
		// si ya pas de page table check on s'en fout de target_init_mm
		set_pte_at(target_init_mm, addr, pte, mk_pte(page, prot));//<===== translate target_init_mm
		(*nr)++;
	} while (pte++, addr += PAGE_SIZE, addr != end);
	*mask |= PGTBL_PTE_MODIFIED;
	return 0;
}

//pmd

static inline void target__pagetable_ctor(struct ptdesc *ptdesc)
{
	struct folio *folio = ptdesc_folio(ptdesc);//cast

	__folio_set_pgtable(folio);//normalement bon
	// lruvec_stat_add_folio(folio, NR_PAGETABLE); //seems too fency
}


static inline bool target_pagetable_pmd_ctor(struct ptdesc *ptdesc)
{
	if (!pmd_ptlock_init(ptdesc))//fine
		return false;
	ptdesc->pt_share_count.counter = 0;//need to be atomic ?
	target__pagetable_ctor(ptdesc);//<==
	return true;
}


static inline pmd_t *target_pmd_alloc_one(struct mm_struct *mm, unsigned long addr,struct virtio_obs_transporter* vo)
{
	struct ptdesc *ptdesc;
	gfp_t gfp = GFP_PGTABLE_USER;

	// if (mm == &init_mm)
		gfp = GFP_PGTABLE_KERNEL;
	ptdesc = target_pagetable_alloc_noprof(gfp, 0,vo); //<== allocate page 
	if (!ptdesc)
		return NULL;
	//init PMD
	//should work
	if (!target_pagetable_pmd_ctor(ptdesc)) { //<== init page ?
		pagetable_free(ptdesc);//plsease never go on that case
		return NULL;
	}
	return target_ptdesc_address(ptdesc,vo);//<==== need manual rewrite
}

//TODO!
//target_pud_populate
static inline void target_pud_populate(struct mm_struct *mm, pud_t *pud, pmd_t *pmd,struct virtio_obs_transporter* vo)
{
	paravirt_alloc_pmd(mm, __pa(pmd) >> PAGE_SHIFT);//<=== wtf
	set_pud(pud, __pud(_PAGE_TABLE | virt_to_tgpa((u64)pmd,vo)));
}

int target___pmd_alloc(struct mm_struct *mm, pud_t *pud, unsigned long address,struct virtio_obs_transporter* vo)
{
	pmd_t *new = target_pmd_alloc_one(mm, address,vo);//<==! todo
	if (!new)
		return -ENOMEM;

	spin_lock(&mm->page_table_lock);
	if (!pud_present(*pud)) {
		// mm_inc_nr_pmds(mm); 
		mm->pgtables_bytes.counter+=PTRS_PER_PMD * sizeof(pmd_t);//not great
		// smp_wmb(); /* See comment in pmd_install() *///not great
		target_pud_populate(mm, pud, new,vo);//<==
	}
	// else {	/* Another has populated it */
	// 	pmd_free(mm, new);
	// }
	spin_unlock(&mm->page_table_lock);
	return 0;
}

static inline pmd_t *target_pmd_alloc_track(struct mm_struct *mm, pud_t *pud,
				     unsigned long address,
				     pgtbl_mod_mask *mod_mask,struct virtio_obs_transporter* vo)
{
	if (unlikely(target_pud_none(pud->pud))) {//uh
		//use nodedata and try to do a get free page // need to rewrite
		if (target___pmd_alloc(mm, pud, address,vo)) //<=== alloc!
			return NULL;
		*mod_mask |= PGTBL_PUD_MODIFIED;
	}

	return target_pmd_offset(pud, address,vo);
}

static int target_vmap_pages_pte_range(pmd_t *pmd, unsigned long addr,
		unsigned long end, pgprot_t prot, struct page **pages, int *nr,
		pgtbl_mod_mask *mask,struct virtio_obs_transporter* vo);


static int target_vmap_pages_pmd_range(pud_t *pud, unsigned long addr,
		unsigned long end, pgprot_t prot, struct page **pages, int *nr,
		pgtbl_mod_mask *mask,struct virtio_obs_transporter* vo)
{
	pmd_t *pmd;
	unsigned long next;

	pmd = target_pmd_alloc_track(target_init_mm, pud, addr, mask,vo);//<==
	if (!pmd)
		return -ENOMEM;
	do {
		next = pmd_addr_end(addr, end);
		if (target_vmap_pages_pte_range(pmd, addr, next, prot, pages, nr, mask,vo))//<===
			return -ENOMEM;
	} while (pmd++, addr = next, addr != end);
	return 0;
}



//Pud
//target_p4d_populate
//target___pud_alloc_one_noprof

static inline pud_t *target___pud_alloc_one_noprof(struct mm_struct *mm, unsigned long addr,struct virtio_obs_transporter* vo)
{
	gfp_t gfp = GFP_PGTABLE_USER;
	struct ptdesc *ptdesc;

	// if (mm == &init_mm)
		gfp = GFP_PGTABLE_KERNEL;
	gfp &= ~__GFP_HIGHMEM;

	ptdesc = target_pagetable_alloc_noprof(gfp, 0,vo);//<==== allocate page
	if (!ptdesc)
		return NULL;

	//init PUD
	target__pagetable_ctor(ptdesc); //<==
	return target_ptdesc_address(ptdesc,vo);//<=== get addr from descriptor
}

//TODO! <=>
//create a p4d is needed ?
static inline void target_p4d_populate(struct mm_struct *mm, p4d_t *p4d, pud_t *pud,struct virtio_obs_transporter* vo)
{
	paravirt_alloc_pud(mm, __pa(pud) >> PAGE_SHIFT); //<== ces quoi ?

	//les set_p4d semble ok just l'addresse d'entrer a faire gaff
	set_p4d(p4d, __p4d(_PAGE_TABLE | virt_to_tgpa((u64)pud,vo))); //<== _pa to virt_to_tgpa 
}

int target___pud_alloc(struct mm_struct *mm, p4d_t *p4d, unsigned long address,struct virtio_obs_transporter* vo)
{
	
	pud_t *new = target___pud_alloc_one_noprof(mm, address,vo);///<==== rewrite!!
	if (!new)
		return -ENOMEM;

	spin_lock(&mm->page_table_lock);//<= should work
	if (!p4d_present(*p4d)) {
		// mm_inc_nr_puds(mm);//<= should work*
		mm->pgtables_bytes.counter += PTRS_PER_PUD * sizeof(pud_t); //unordered unsafe

		//TODO
		// smp_wmb(); /* See comment in pmd_install() */
		target_p4d_populate(mm, p4d, new,vo);//<==== todo
	}
	//TODO unalocation
	// else	/* Another has populated it */
		// pud_free(mm, new); 
	spin_unlock(&mm->page_table_lock);
	return 0;
}

static inline pud_t *target_pud_alloc_track(struct mm_struct *mm, p4d_t *p4d,
				     unsigned long address,
				     pgtbl_mod_mask *mod_mask,struct virtio_obs_transporter* vo)
{
	if (unlikely(target_p4d_none(native_p4d_val(*p4d)))) {//uh
		if (target___pud_alloc(mm, p4d, address,vo))//<== changer can't use local allocator
			return NULL;
		*mod_mask |= PGTBL_P4D_MODIFIED;
	}

	return target_pud_offset(p4d, address,vo);
}

static int target_vmap_pages_pud_range(p4d_t *p4d, unsigned long addr,
		unsigned long end, pgprot_t prot, struct page **pages, int *nr,
		pgtbl_mod_mask *mask,struct virtio_obs_transporter* vo)
{
	pud_t *pud;
	unsigned long next;

	pud = target_pud_alloc_track(target_init_mm, p4d, addr, mask,vo);///<==  
	if (!pud)
		return -ENOMEM;
	do {
		next = pud_addr_end(addr, end);
		if (target_vmap_pages_pmd_range(pud, addr, next, prot, pages, nr, mask,vo)) //<==
			return -ENOMEM;
	} while (pud++, addr = next, addr != end);
	return 0;
}

//P4D


static inline p4d_t *target_p4d_alloc_track(struct mm_struct *mm, pgd_t *pgd,
				     unsigned long address,
				     pgtbl_mod_mask *mod_mask,struct virtio_obs_transporter* vo)
{
	//si pgd vien d'ettre crée allor on alloc d'emblée un p4d
	// if (unlikely(target_pgd_none(*pgd))) {
	// 	if (__p4d_alloc(mm, pgd, address))//<==== no need alocateur because __PAGETABLE_P4D_FOLDED
	// 		return NULL;
	// 	*mod_mask |= PGTBL_PGD_MODIFIED;
	// }

	return target_p4d_offset(pgd, address,vo);
}



//walk throught range page table and try to allocate missing entry
static int target_vmap_pages_p4d_range(pgd_t *pgd, unsigned long addr,
		unsigned long end, pgprot_t prot, struct page **pages, int *nr,
		pgtbl_mod_mask *mask,struct virtio_obs_transporter* vo)
{
	p4d_t *p4d;
	unsigned long next;

	p4d = target_p4d_alloc_track(target_init_mm, pgd, addr, mask,vo); //first entry no allocate ? //need shift
	if (!p4d)
		return -ENOMEM;
	do {
		next = p4d_addr_end(addr, end);
		if (target_vmap_pages_pud_range(p4d, addr, next, prot, pages, nr, mask,vo)) //continue walk
			return -ENOMEM;
	} while (p4d++, addr = next, addr != end);
	return 0;
}

//PGD


static int target_vmap_small_pages_range_noflush(unsigned long addr, unsigned long end,
		pgprot_t prot, struct page **pages,struct virtio_obs_transporter* vo)
{
	pgd_t *pgd;
	unsigned long next;
	int err = 0;
	int nr = 0;
	pgtbl_mod_mask mask = 0;

	BUG_ON(addr >= end);
	pgd = target_pgd_offset_k(addr, vo); //<===== get remote page table
	do {
		next = pgd_addr_end(addr, end);
		err = target_vmap_pages_p4d_range(pgd, addr, next, prot, pages, &nr, &mask,vo); //<==== write to page
		if (err)
			break;
	} while (pgd++, addr = next, addr != end);

	return err;
}

void vmap_range(unsigned long addr, unsigned long end, pgprot_t prot, struct page **pages,struct virtio_obs_transporter* vo){
	target_vmap_small_pages_range_noflush( addr, end, prot, pages,vo);
	// set_memory_rox((long)image, 1)
}

// page allocator:	
//subfunc wraped in one definintion


#define target_virt_to_tpage(addr) pfn_to_page(virt_to_tgpa(addr,vo) >> PAGE_SHIFT)
//devrais marcher prend une addr obs faite par un target_get_page est retourne la page mais en local !


struct ptdesc *target_pagetable_alloc_noprof(gfp_t gfp, unsigned int order,struct virtio_obs_transporter* vo)
{
						//la on doit choper une page
	struct page *page = target_virt_to_tpage((u64)guest_get_pages(vo,0));

	page->_refcount.counter = 1; //need atomic //cannot work need translation ?

	//do simple cast 
	return page_ptdesc(page);//<== casting
}

//// END vmap



// pfn_to_page
// page_to_pfn
// virt_to_page pfn_to_page(__pa(kaddr) >> PAGE_SHIFT)
//tgva_to_tgpa

int write_symbol_resolution(struct cheesy_shared * shared_space,struct virtio_obs_transporter* vo) {
	struct symbol_entry** cheesy_symbols;
	char* names[] = {"current_task","stack_trace_save","_printk","schedule"};
		// stack_trace_save();
	
	int nb_sym = 4;
	cheesy_symbols = symbols_multilookup(names, nb_sym);
	for(int index=0; index<nb_sym; index++){

		if (cheesy_symbols[index]) {
			print_symbol(cheesy_symbols[index]);
		} else {
			pr_err("##### symbol %s not found\n", names[index]);
		}
	}

	//on chope le symbole est on le met en partage
	shared_space->symbols.current_task_offset  = cheesy_symbols[0]->st_address;
	shared_space->symbols.get_callchain_entry_for_task  = (unsigned int (*)(unsigned long *store, unsigned int size,unsigned int skipnr))cheesy_symbols[1]->st_address ;
	shared_space->symbols._printk  = (int (*)(const char *fmt, ... ))cheesy_symbols[2]->st_address ;
	return 0;
}


#include <asm/unwind.h>

#define cheesy_unwind_push \
do { \
		if ( !(rbp && shared_space->backtrace[shared_space->bktr_slot].bktr_size<limite)) {\
			return 0;\
		}\
		rbp = rbp[0];\
		ip	= (void*)((u64)rbp[1] & ~0xf);\
		shared_space->backtrace[shared_space->bktr_slot].ip[++shared_space->backtrace[shared_space->bktr_slot].bktr_size] = (u64)ip;\
		shared_space->symbols._printk( KERN_ERR "[TRAMPOLINE] unwind[%d]: rbp:%px ip:%px\n"\
			,shared_space->backtrace[shared_space->bktr_slot].bktr_size,rbp,ip);\
} while (1)



//function/tramp that writen in shared zone
//and that being run by the guest cpu (context)
//need in reality to remap pg2 and pg3 in same virtual addr range 
void * cheesy_trampoline(void){
	//save backtrace
	

	//access to shared space given by observer that behind text zone
	struct cheesy_shared* shared_space = (struct cheesy_shared*)(START_KERNEL_MAP_TARGET-0x2000);

	//increment counter of invocation
	shared_space->counter++;

	u64 off = (u64)shared_space->symbols.current_task_offset;     // offset/adresse dans la zone per-CPU
	struct task_struct *tsk;

	//on utilise le registre segment %gs pour offset current_task
	//affaint d'acceder a la structure correct
	//voir https://www.kernel.org/doc/Documentation/this_cpu_ops.txt
	asm volatile("movq %%gs:(%1), %0"
				: "=r"(tsk)
				: "r"(off));

	//on accede a la task
	
	// shared_space->symbols.get_callchain_entry_for_task((void*)shared_space->backtrace,5,0);

	// shared_space->symbols._printk( KERN_ERR "[TRAMPOLINE] Get triguered pid: %s\n",shared_space->comm);

	int limite = 12;
	// shared_space->bktr_size=0; // because zerosized
	//  || (tsk->comm[0] == 's' && tsk->comm[1] == 'y' ) 
	if (shared_space->bktr_slot > 31) {
		return 0;
	}
	shared_space->bktr_slot++;

	shared_space->backtrace[shared_space->bktr_slot].comm = (char*)tsk->comm;



	shared_space->symbols._printk( KERN_ERR "[TRAMPOLINE] unwind: %s\n",shared_space->backtrace[shared_space->bktr_slot].comm);
	
	void ** rbp = __builtin_frame_address(0);

	void * ip	= (void*)((u64)rbp[1] & ~0xf);
	shared_space->backtrace[shared_space->bktr_slot].ip[0] = (u64)ip;
	shared_space->symbols._printk( KERN_ERR "[TRAMPOLINE] unwind: rbp:%px ip:%px\n",rbp,ip);
	

	for(int level = 0 ; level < limite ; level++){
		rbp = rbp[0];

		if (!( rbp && shared_space->backtrace[shared_space->bktr_slot].bktr_size<limite)) {
			return 0;
		}
		
		ip	= (void*)((u64)rbp[1]);
		shared_space->backtrace[shared_space->bktr_slot].ip[++shared_space->backtrace[shared_space->bktr_slot].bktr_size] = (u64)ip;
		shared_space->symbols._printk( KERN_ERR "[TRAMPOLINE] unwind[%ld]: rbp:%px ip:%px\n"
			,shared_space->backtrace[shared_space->bktr_slot].bktr_size,rbp,ip);


		}

	return 0;
}

//issue allocating, need to implement page order fragmentation
//pg3 cannot be used to store a structure because uning directmaping page are not linear need to map local
void * old_cheesy_craft_tramp(struct virtio_obs_transporter* vo){	
	//allocate page that contain array of page for vmap
	struct page** dyn_alloc = (struct page**)  guest_get_pages(vo,0); //512 page addr

	//alloc some page that will be mapped through vmap
	u64 pg1 = (u64) guest_get_pages(vo,0);
	//monde ou on peut metre un order est ça découpe auto
	u64 pg2 = (u64) guest_get_pages(vo,0);
	// u64 pg3 = (u64) guest_get_pages(vo,0);
	dyn_alloc[0] = (struct page*)target_virt_to_tpage(pg1);
	dyn_alloc[1] = (struct page*)target_virt_to_tpage(pg2);
	// dyn_alloc[2] = (struct page*)target_virt_to_tpage(pg3); /// plus de page ?


	//avant le segment text kernel
	u64 virt_start = START_KERNEL_MAP_TARGET-0x3000;

	// on map les 3 page virtuel avant le début du segment text kernel sur les page physique alloer
	vmap_range(virt_start,virt_start+0x2000,PAGE_KERNEL_EXEC,dyn_alloc,vo);

	//copy the "custom function/trampoline" in a guest page 
	memcpy((void*)pg1,&cheesy_trampoline,PAGE_SIZE);
	
	//place sym
	write_symbol_resolution((struct cheesy_shared*) pg2,vo);
	
	//return mapped address 
	return (void*)virt_start;
}

//issue allocating, need to implement page order fragmentation
//pg3 cannot be used to store a structure because uning directmaping page are not linear need to map local
void *cheesy_craft_tramp(struct virtio_obs_transporter *vo)
{
	//allocate page that contain array of page for vmap
	unsigned long virt_start = START_KERNEL_MAP_TARGET - 0x3000;
	struct page **dyn_alloc = (struct page **)target_get_pages_remap(
		vo, 0, virt_start, PAGE_SIZE);
	//This page shall contain the trampoline function
	unsigned long pg1 =
		target_get_pages_remap(vo, 0, virt_start + 0x1000, PAGE_SIZE);
	//This page shall contain the shared structure with symbol resolution
	unsigned long pg2 =
		target_get_pages_remap(vo, 0, virt_start + 0x2000, PAGE_SIZE);

	dyn_alloc[0] =
		(struct page *)find_remote_alloc_entry(pg1)->guest_page_tgva;
	dyn_alloc[1] =
		(struct page *)find_remote_alloc_entry(pg2)->guest_page_tgva;

	//copy the "custom function/trampoline" in a guest page
	memcpy((void *)pg1, &cheesy_trampoline, PAGE_SIZE);

	//place sym
	write_symbol_resolution((struct cheesy_shared *)pg2, vo);
	pr_crit("%s : Cheesy trampoline crafted at %px\n", __func__,
		(void *)virt_start);
	//return mapped address
	return (void *)virt_start;
}

//call by obs_target_mem_ioctl()
int run_use_case_vmalloc(struct virtio_obs_transporter* vo) {
	pr_crit("##### use_case_vmalloc: run use case alloc pages called\n");
	/* void * pg_vmemmap_addr=0; //toto need to allocate befort

	mm_dbg_init
	mm_dbg_action(read)
	mm_dbg_question(page_address(pg_vmemmap_addr))

	mm_dbg_sub_and_wait

	pr_err("page check %px->%d\n",remote_vmmobs_dbg->question,(u8)mm_dbg_answer);
 */

	int ret = 0;
	int i, j;
	void *pages[8] = {NULL};
	struct remote_alloc_entry *entry;
	int test_passed = 0;
	int test_failed = 0;

	pr_crit("=======================================================\n");
	pr_crit("       TARGET MEMORY ALLOCATION MODULE TESTS\n");
	pr_crit("=======================================================\n\n");

	//-----Test 1 : Single page allocation (order 0)-----
	pr_crit("----- Test 1 : Single page allocation (order 0) -----\n");
	pages[0] = target_get_pages(vo, 0);
	if (pages[0]) {
		pr_crit("[PASS] Allocated single page at %px\n", pages[0]);
		test_passed++;
	} else {
		pr_crit("[FAIL] Failed to allocate single page\n");
		test_failed++;
		goto test_end;
	}

	//-----Test 2 : Write and read verification (order 0)-----
	pr_crit("----- Test 2 : Write and read verification (order 0) -----\n");
	{
		u8 *ptr = (u8 *)pages[0];
		u8 pattern = 0xAB;
		int errors = 0;

		// Write pattern to entire page
		for (i = 0; i < PAGE_SIZE; i++) {
			ptr[i] = pattern;
		}
		pr_crit("  Written pattern 0x%02x to %lu bytes\n", pattern, PAGE_SIZE);

		// Read and verify
		for (i = 0; i < PAGE_SIZE; i++) {
			if (ptr[i] != pattern) {
				errors++;
				if (errors <= 5) {
					pr_crit("  Mismatch at offset %d: expected 0x%02x, got 0x%02x\n",
						i, pattern, ptr[i]);
				}
			}
		}

		if (errors == 0) {
			pr_crit("[PASS] Read/Write verification successful for order 0\n");
			test_passed++;
		} else {
			pr_crit("[FAIL] Read/Write verification failed with %d errors\n", errors);
			test_failed++;
		}
	}

	//-----Test 3 : Multiple orders allocation (0, 1, 2, 3)-----
	pr_crit("----- Test 3 : Multiple orders allocation (0, 1, 2, 3) -----\n");
	{
		u8 orders[] = {0, 1, 2, 3};
		int num_orders = 4;
		int alloc_success = 0;

		for (i = 0; i < num_orders; i++) {
			pages[i + 1] = target_get_pages(vo, orders[i]);
			if (pages[i + 1]) {
				pr_crit("  [OK] Order %d: allocated %lu bytes at %px\n",
					orders[i], PAGE_SIZE << orders[i], pages[i + 1]);
				alloc_success++;
			} else {
				pr_crit("  [FAIL] Order %d: allocation failed\n", orders[i]);
			}
		}

		if (alloc_success == num_orders) {
			pr_crit("[PASS] All multi-order allocations successful\n");
			test_passed++;
		} else {
			pr_crit("[FAIL] Only %d/%d allocations successful\n", alloc_success, num_orders);
			test_failed++;
		}
	}

	//-----Test 4 : Write unique patterns to each allocation-----
	pr_crit("----- Test 4 : Write unique patterns to each allocation -----\n");
	{
		u8 patterns[] = {0x11, 0x22, 0x33, 0x44, 0x55};
		int num_allocs = 5; // pages[0] to pages[4]
		int write_success = 0;

		for (i = 0; i < num_allocs; i++) {
			if (pages[i]) {
				u8 *ptr = (u8 *)pages[i];
				u8 order = (i == 0) ? 0 : (i - 1); // order for pages[1..4]
				unsigned long size = PAGE_SIZE << order;

				if (i == 0) size = PAGE_SIZE; // pages[0] is order 0

				for (j = 0; j < size; j++) {
					ptr[j] = patterns[i];
				}
				pr_crit("  Written pattern 0x%02x to allocation %d (%lu bytes)\n",
					patterns[i], i, size);
				write_success++;
			}
		}
		pr_crit("[PASS] Written unique patterns to %d allocations\n", write_success);
		test_passed++;
	}

	//-----Test 5 : Verify unique patterns are intact-----
	pr_crit("----- Test 5 : Verify unique patterns are intact -----\n");
	{
		u8 patterns[] = {0x11, 0x22, 0x33, 0x44, 0x55};
		int num_allocs = 5;
		int verify_success = 0;

		for (i = 0; i < num_allocs; i++) {
			if (pages[i]) {
				u8 *ptr = (u8 *)pages[i];
				u8 order = (i == 0) ? 0 : (i - 1);
				unsigned long size = PAGE_SIZE << order;
				int errors = 0;

				if (i == 0) size = PAGE_SIZE;

				for (j = 0; j < size; j++) {
					if (ptr[j] != patterns[i]) {
						errors++;
					}
				}

				if (errors == 0) {
					pr_crit("  [OK] Allocation %d: pattern 0x%02x verified\n", i, patterns[i]);
					verify_success++;
				} else {
					pr_crit("  [FAIL] Allocation %d: %d mismatches\n", i, errors);
				}
			}
		}

		if (verify_success == 5) {
			pr_crit("[PASS] All patterns verified successfully\n");
			test_passed++;
		} else {
			pr_crit("[FAIL] Pattern verification failed\n");
			test_failed++;
		}
	}

	//-----Test 6 : Print allocation list entries-----
	pr_crit("----- Test 6 : Print allocation list entries -----\n");
	{
		int count = 0;
		spin_lock(&remote_alloc_lock);
		list_for_each_entry(entry, &remote_alloc_list, list) {
			count++;
			pr_crit("  Entry %d:\n", count);
			pr_crit("    addr:               %px\n", entry->addr);
			pr_crit("    guest_page:         %px\n",
				entry->guest_page);
			pr_crit("    guest_page_tgva:    %px\n",
				entry->guest_page_tgva);
			pr_crit("    pfn:                0x%lx\n", entry->pfn);
			pr_crit("    tgva:               0x%lx\n", entry->tgva);
			pr_crit("    order:              %u\n", entry->order);
			pr_crit("    zone:               %d\n", entry->zone);
			pr_crit("    node_id:            %d\n", entry->node_id);
			pr_crit("    migratetype:        %d\n",
				entry->migratetype);
			pr_crit("    mapping_start:      0x%lx\n",
				entry->mapping_start);
			pr_crit("    mapping_size:       %zu\n",
				entry->mapping_size);
		}
		spin_unlock(&remote_alloc_lock);
		pr_crit("[INFO] Total entries in allocation list: %d\n", count);
		test_passed++;
	}

	//-----Test 7 : Deallocate first page (order 0)-----
	pr_crit("----- Test 7 : Deallocate first page (order 0) -----\n");
	if (pages[0]) {
		ret = target_put_pages(vo, pages[0]);
		if (ret == 0) {
			pr_crit("[PASS] Successfully deallocated page at %px\n", pages[0]);
			pages[0] = NULL;
			test_passed++;
		} else {
			pr_crit("[FAIL] Deallocation failed with error %d\n", ret);
			test_failed++;
		}
	}

	//-----Test 8 : Deallocate all remaining pages-----
	pr_crit("----- Test 8 : Deallocate all remaining pages -----\n");
	{
		int dealloc_success = 0;
		int dealloc_total = 0;

		for (i = 1; i < 5; i++) {
			if (pages[i]) {
				dealloc_total++;
				ret = target_put_pages(vo, pages[i]);
				if (ret == 0) {
					pr_crit("  [OK] Deallocated pages[%d] at %px\n", i, pages[i]);
					pages[i] = NULL;
					dealloc_success++;
				} else {
					pr_crit("  [FAIL] Failed to deallocate pages[%d], error %d\n", i, ret);
				}
			}
		}

		if (dealloc_success == dealloc_total) {
			pr_crit("[PASS] All %d deallocations successful\n", dealloc_success);
			test_passed++;
		} else {
			pr_crit("[FAIL] Only %d/%d deallocations successful\n", dealloc_success, dealloc_total);
			test_failed++;
		}
	}

	//-----Test 9 : Verify allocation list is empty-----
	pr_crit("----- Test 9 : Verify allocation list is empty -----\n");
	{
		int count = 0;
		spin_lock(&remote_alloc_lock);
		list_for_each_entry(entry, &remote_alloc_list, list) {
			count++;
		}
		spin_unlock(&remote_alloc_lock);

		if (count == 0) {
			pr_crit("[PASS] Allocation list is empty after deallocation\n");
			test_passed++;
		} else {
			pr_crit("[FAIL] Allocation list still has %d entries\n", count);
			test_failed++;
		}
	}

	//-----Test 10 : Double deallocation detection-----
	pr_crit("----- Test 10 : Double deallocation detection -----\n");
	{
		void *test_page = target_get_pages(vo, 0);
		if (test_page) {
			void *saved_addr = test_page;
			ret = target_put_pages(vo, test_page);
			if (ret == 0) {
				// Try to free again - should fail
				ret = target_put_pages(vo, saved_addr);
				if (ret != 0) {
					pr_crit("[PASS] Double deallocation correctly detected (error %d)\n", ret);
					test_passed++;
				} else {
					pr_crit("[FAIL] Double deallocation was not detected!\n");
					test_failed++;
				}
			}
		} else {
			pr_crit("[SKIP] Could not allocate page for double-free test\n");
		}
	}

	//-----Test 11 : Large order allocation (order 4 = 16 pages)-----
	pr_crit("----- Test 11 : Large order allocation (order 4 = 16 pages) -----\n");
	{
		void *large_page = target_get_pages(vo, 4);
		if (large_page) {
			u8 *ptr = (u8 *)large_page;
			unsigned long size = PAGE_SIZE << 4; // 64KB
			int errors = 0;

			pr_crit("  Allocated %lu bytes at %px\n", size, large_page);

			// Write pattern
			for (i = 0; i < size; i++) {
				ptr[i] = (u8)(i & 0xFF);
			}

			// Verify pattern
			for (i = 0; i < size; i++) {
				if (ptr[i] != (u8)(i & 0xFF)) {
					errors++;
				}
			}

			if (errors == 0) {
				pr_crit("[PASS] Large allocation read/write verified\n");
				test_passed++;
			} else {
				pr_crit("[FAIL] Large allocation had %d errors\n", errors);
				test_failed++;
			}

			// Clean up
			target_put_pages(vo, large_page);
		} else {
			pr_crit("[FAIL] Could not allocate order 4 pages\n");
			test_failed++;
		}
	}



	//-----Test 12 : REMOTE Write and read verification (order 0)-----
	pr_crit("----- Test 12 : REMOTE Write and read verification (order 0) -----\n");
	{
		
		mm_dbg_init
		mm_dbg_action(write)

		u64 *ptr = (u64 *)target_get_pages(vo, 0);
		u64 pattern = 0xAB;
		int errors = 0;
		pr_crit("ptr %px allocated\n ",ptr);
		void* pg = ptr;
		ptr = virt_to_tgva(ptr,vo);
		pr_crit("ptr translated remote at %px\n ",ptr);
		

		// Write pattern to entire page
		for (i = 0; i < PAGE_SIZE/8; i++) {
			mm_dbg_question(&ptr[i]);
			mm_dbg_answer = pattern ;
			pr_crit("waiting write %px %d/%ld\n ",&ptr[i],i,PAGE_SIZE/8);
			mm_dbg_sub_and_wait
		}
		pr_crit("  Written pattern 0x%02llx to %lu bytes\n", pattern, PAGE_SIZE);

		// Read and verify
		for (i = 0; i < PAGE_SIZE/8; i++) {
			mm_dbg_action(read)
			mm_dbg_question(&ptr[i])
			pr_crit("waiting read %px %d/%ld\n ",&ptr[i],i,PAGE_SIZE/8);
			mm_dbg_sub_and_wait
			if (mm_dbg_answer != pattern) {
				errors++;
				if (errors <= 5) {
					pr_crit("  Mismatch at offset %d: expected 0x%02llx, got 0x%02llx\n",
						i, pattern, mm_dbg_answer);
				}
			}
		}

		if (errors == 0) {
			pr_crit("[PASS] Read/Write verification successful for order 0\n");
			test_passed++;
		} else {
			pr_crit("[FAIL] Read/Write verification failed with %d errors\n", errors);
			test_failed++;
		}
		target_put_pages(vo, pg);

	}

	//-----Test 13 : REMOTE Mixed local Write and remote read verification (order 0)-----
	pr_crit("----- Test 13 : REMOTE-Mixed local Write and remote read verification (order 0) -----\n");
	{
			
		mm_dbg_init
		mm_dbg_action(write)

		u64 *ptr = (u64 *)target_get_pages(vo, 0);
		u64* orig_pg = ptr;
		u64 pattern = 0xAB;
		int errors = 0;
		pr_crit("ptr %px allocated\n ",ptr);
		ptr = virt_to_tgva(ptr,vo);
		pr_crit("ptr translated remote at %px\n ",ptr);



		// Write pattern to entire page
		for (i = 0; i < PAGE_SIZE/8; i++) {
			orig_pg[i] = pattern;
		}
		pr_crit("  Written pattern 0x%02llx to %lu bytes\n", pattern, PAGE_SIZE);

		// Read and verify
		for (i = 0; i < PAGE_SIZE/8; i++) {
			mm_dbg_action(read)
			mm_dbg_question(&ptr[i])
			pr_crit("waiting read %px %d/%ld\n ",&ptr[i],i,PAGE_SIZE/8);
			mm_dbg_sub_and_wait
			if (mm_dbg_answer != pattern) {
				errors++;
				if (errors <= 5) {
					pr_crit("  Mismatch at offset %d: expected 0x%02llx, got remote 0x%02llx vs Local 0x%02llx\n",
						i, pattern, mm_dbg_answer,orig_pg[i]);
				}
			}
		}

		if (errors == 0) {
			pr_crit("[PASS] Write remote read verification successful for order 0\n");
			test_passed++;
		} else {
			pr_crit("[FAIL] Write remote read verification failed with %d errors\n", errors);
			test_failed++;
		}
		target_put_pages(vo, orig_pg);
	}

	pr_crit("----- Test 14 : target_remap_range validation test -----\n");
	{
		// Allocate a single page
		void *pg = target_get_pages(vo, 0);
		if (!pg) {
			pr_crit("[FAIL] Failed to allocate page for test 14\n");
			test_failed++;
			goto test_15;
		}

		struct remote_alloc_entry *entry = find_remote_alloc_entry(pg);
		if (!entry) {
			pr_crit("[FAIL] Failed to find allocated page in remote alloc list\n");
			test_failed++;
			target_put_pages(vo, pg);
			goto test_15;
		}

		// Write a unique value to the page
		unsigned long test_value = 0xDEADBEEF12345678UL;
		((unsigned long *)pg)[0] = test_value;
		pr_crit("Written test value 0x%lx to page at %px (tgva)\n",
			test_value, pg);

		int errors = 0;

		// Phase 1: Read from original location using debugger
		unsigned long pg_tgva = virt_to_tgva((u64)pg, vo);
		pr_crit("Phase 1: Reading from original tgva address 0x%lx\n",
			pg_tgva);

		mm_dbg_init

			mm_dbg_action(read)

				mm_dbg_question((u64 *)pg_tgva)

					mm_dbg_sub_and_wait

						pr_crit("Value read from original location: 0x%llx\n",
							mm_dbg_answer);
		if (mm_dbg_answer != test_value) {
			errors++;
			pr_crit("[ERROR] Original location read mismatch: expected 0x%lx, got 0x%llx\n",
				test_value, mm_dbg_answer);
		} else {
			pr_crit("[OK] Original location read successful\n");
		}

		// Phase 2: Perform the remap using target_remap_range
		// Use address far from kernel text to avoid huge pages
		unsigned long remap_addr =
			START_KERNEL_MAP_TARGET - 0x4000; // -4MB
		pr_crit("Phase 2: Remapping page to address 0x%lx\n",
			remap_addr);
		int remap_ret =
			target_remap_range(vo, entry, remap_addr, PAGE_SIZE);
		if (remap_ret != 0) {
			pr_crit("[FAIL] target_remap_range failed with error %d\n",
				remap_ret);
			errors++;
			target_put_pages(vo, pg);
			goto test_14_end;
		}
		pr_crit("[OK] Remap completed successfully\n");

		// Phase 3: Read from remapped location
		pr_crit("Phase 3: Reading from remapped address 0x%lx\n",
			remap_addr);

		mm_dbg_action(read)

			mm_dbg_question((u64 *)remap_addr)

				mm_dbg_sub_and_wait

					pr_crit("Value read from remapped location: 0x%llx\n",
						mm_dbg_answer);
		if (mm_dbg_answer != test_value) {
			errors++;
			pr_crit("[ERROR] Remapped location read mismatch: expected 0x%lx, got 0x%llx\n",
				test_value, mm_dbg_answer);
		} else {
			pr_crit("[OK] Remapped location read successful - page table walk worked!\n");
		}

test_14_end:
		if (errors == 0) {
			pr_crit("[PASS] target_remap_range validation successful\n");
			test_passed++;
		} else {
			pr_crit("[FAIL] target_remap_range validation failed with %d errors\n",
				errors);
			test_failed++;
		}

		target_put_pages(vo, pg);
	}

test_15:
	pr_crit("----- Test 15 : REMOTE mapping with target_remap_range -----\n");
	{
		//pg1 will contain data to be mapped
		void *pg1 = target_get_pages(vo, 0);
		//pg2 for additional test
		void *pg2 = target_get_pages(vo, 0);

		pr_crit("%s: pages allocated pg1 %px pg2 %px \n", __func__, pg1,
			pg2);

		struct remote_alloc_entry *entry1 =
			find_remote_alloc_entry(pg1);
		struct remote_alloc_entry *entry2 =
			find_remote_alloc_entry(pg2);

		if (entry1 == NULL || entry2 == NULL) {
			pr_crit("%s: failed to find allocated pages in remote alloc list\n",
				__func__);
			test_failed++;
			goto test_16;
		}

		//avant le segment text kernel
		unsigned long virt_start = START_KERNEL_MAP_TARGET - 0x3000;

		pr_crit("all pages allocated\n");

		//	on met une value
		((unsigned long *)pg1)[0] = 621;
		((unsigned long *)pg2)[0] = 622;
		int errors = 0;
		pr_crit("We write in the first page 621, second page 622\n");

		pr_crit("we map the range using target_remap_range\n");

		// Map pg1 at virt_start
		if (target_remap_range(vo, entry1, virt_start, PAGE_SIZE) !=
		    0) {
			pr_crit("[FAIL] Failed to remap pg1\n");
			errors++;
			goto test_15_cleanup;
		}
		// Map pg2 at virt_start + PAGE_SIZE
		if (target_remap_range(vo, entry2, virt_start + PAGE_SIZE,
				       PAGE_SIZE) != 0) {
			pr_crit("[FAIL] Failed to remap pg2\n");
			errors++;
			goto test_15_cleanup;
		}

		pr_crit("We check if the value is correct afterwards\n");
		mm_dbg_init

			mm_dbg_action(read)
			//Read first page
			mm_dbg_question((u64 *)(virt_start))
				pr_crit("We read at the virt_start addr %px\n",
					(u64 *)(virt_start));
		mm_dbg_sub_and_wait pr_crit(
			"Value read from first page: %lld\n", mm_dbg_answer);
		if (mm_dbg_answer != 621) {
			errors++;
			pr_crit("[ERROR] First page should contain 621, got %lld\n",
				mm_dbg_answer);
		} else {
			pr_crit("[OK] First page read successful\n");
		}

		// Read second page
		mm_dbg_action(read)
			mm_dbg_question((u64 *)(virt_start + PAGE_SIZE))
				pr_crit("We read at the second page addr %px\n",
					(u64 *)(virt_start + PAGE_SIZE));
		mm_dbg_sub_and_wait pr_crit(
			"Value read from second page: %lld\n", mm_dbg_answer);
		if (mm_dbg_answer != 622) {
			errors++;
			pr_crit("[ERROR] Second page should contain 622, got %lld\n",
				mm_dbg_answer);
		} else {
			pr_crit("[OK] Second page read successful\n");
		}

test_15_cleanup:
		if (errors == 0) {
			pr_crit("[PASS] remote mapping with target_remap_range successful\n");
			test_passed++;
		} else {
			pr_crit("[FAIL] remote mapping failed with %d errors\n",
				errors);
			test_failed++;
		}
		target_put_pages(vo, pg1);
		target_put_pages(vo, pg2);
	}

test_16:
	pr_crit("----- Test 16 : target_get_pages_remap and target_put_pages_remap -----\n");
	{
		// Test addresses for remapping
		unsigned long remap_addr1 = START_KERNEL_MAP_TARGET - 0x10000;
		unsigned long remap_addr2 = START_KERNEL_MAP_TARGET - 0x11000;

		// Allocate and remap pg1
		void *pg1 =
			target_get_pages_remap(vo, 0, remap_addr1, PAGE_SIZE);
		if (!pg1) {
			pr_crit("[FAIL] Failed to allocate and remap page 1\n");
			test_failed++;
			goto test_end;
		}
		pr_crit("[OK] Allocated and remapped pg1 at %px -> 0x%lx\n",
			pg1, remap_addr1);

		// Allocate and remap pg2
		void *pg2 =
			target_get_pages_remap(vo, 0, remap_addr2, PAGE_SIZE);
		if (!pg2) {
			pr_crit("[FAIL] Failed to allocate and remap page 2\n");
			test_failed++;
			target_put_pages_remap(vo, pg1, remap_addr1, PAGE_SIZE);
			goto test_end;
		}
		pr_crit("[OK] Allocated and remapped pg2 at %px -> 0x%lx\n",
			pg2, remap_addr2);

		// Write test values
		unsigned long test_val1 = 0xCAFEBABE11111111UL;
		unsigned long test_val2 = 0xDEADC0DE22222222UL;
		((unsigned long *)pg1)[0] = test_val1;
		((unsigned long *)pg2)[0] = test_val2;
		pr_crit("Written test values: pg1=0x%lx, pg2=0x%lx\n",
			test_val1, test_val2);

		int errors = 0;

		// Read from remapped address 1
		pr_crit("Reading from remapped address 1: 0x%lx\n",
			remap_addr1);
		mm_dbg_init mm_dbg_action(read) mm_dbg_question(
			(u64 *)remap_addr1)
			mm_dbg_sub_and_wait pr_crit(
				"Value read from remapped addr1: 0x%llx\n",
				mm_dbg_answer);
		if (mm_dbg_answer != test_val1) {
			errors++;
			pr_crit("[ERROR] Expected 0x%lx, got 0x%llx\n",
				test_val1, mm_dbg_answer);
		} else {
			pr_crit("[OK] Remapped address 1 read successful\n");
		}

		// Read from remapped address 2
		pr_crit("Reading from remapped address 2: 0x%lx\n",
			remap_addr2);
		mm_dbg_action(read) mm_dbg_question((u64 *)remap_addr2)
			mm_dbg_sub_and_wait pr_crit(
				"Value read from remapped addr2: 0x%llx\n",
				mm_dbg_answer);
		if (mm_dbg_answer != test_val2) {
			errors++;
			pr_crit("[ERROR] Expected 0x%lx, got 0x%llx\n",
				test_val2, mm_dbg_answer);
		} else {
			pr_crit("[OK] Remapped address 2 read successful\n");
		}

		// Test target_put_pages_remap (unmaps and frees)
		pr_crit("Calling target_put_pages_remap for pg1\n");
		if (target_put_pages_remap(vo, pg1, remap_addr1, PAGE_SIZE) !=
		    0) {
			pr_crit("[ERROR] target_put_pages_remap failed for pg1\n");
			errors++;
		} else {
			pr_crit("[OK] target_put_pages_remap successful for pg1\n");
		}

		pr_crit("Calling target_put_pages_remap for pg2\n");
		if (target_put_pages_remap(vo, pg2, remap_addr2, PAGE_SIZE) !=
		    0) {
			pr_crit("[ERROR] target_put_pages_remap failed for pg2\n");
			errors++;
		} else {
			pr_crit("[OK] target_put_pages_remap successful for pg2\n");
		}
		if (errors == 0) {
			pr_crit("[PASS] target_get_pages_remap and target_put_pages_remap test successful\n");
			test_passed++;
		} else {
			pr_crit("[FAIL] test failed with %d errors\n", errors);
			test_failed++;
		}
	}

test_end:
	pr_crit("\n=======================================================\n");
	pr_crit("                    TEST SUMMARY\n");
	pr_crit("=======================================================\n");
	pr_crit("  Tests passed: %d\n", test_passed);
	pr_crit("  Tests failed: %d\n", test_failed);
	pr_crit("  Total tests:  %d\n", test_passed + test_failed);
	pr_crit("=======================================================\n");

	cheesy_craft_tramp(vo);

	return test_failed > 0 ? -1 : 0;
}