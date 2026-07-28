* Define the different operations that an observer should be able to perform
* Define these operations and create many levels of observation : 
	* In Guest observation (for guest)
	* Guest related data structures and resources in the VMM
	* Guest related data structures and resources in the hypervisor
* Determine the output of the framework (a custom virtual machine) assembled (read the dune paper to have an idea).
	* OS based virtual machine (an observer composed of a full guest with a specific orientation)
	* Program based virtual machine (an obserer composed of a program which is launched as a virtual machine, running using the basic provided blocks)
* Design the flow of the framework : 
	* What do we take at entry level from the developer
	* How is the input processed?
	* What is the final result? (How is the result VM built)
* From these operations, determine the different constraints for each observable 
* Determine exactly what could be observed for each observable
* Determine the basic tools that could be used to build an observer for the given observable
* Determine the interface that is presented to the developer to build an observer for the given observable
gcc --std=c99 host_hello.c -o host_hello2 `dpu-pkg-config --cflags --libs dpu`
components of libdune

page table manager : handles the management of a user handled  page table. That page table translates the guest virtual addresses to guest physical ones. The next translation is done from the EPT.

an elf loader 

simple page allocator : useful for memory management. 

routines that assists user programs in managing exceptions and syscalls. 

bootstrapping : 

load GDT for flat segmentation
load IDT for hardware exceptions handling
sets the separate stack in the TSS for double fault
configure the GS segment base for per thread data.


mimic : 
dune.h
dune layout 
dune trap config 
structs for registers
