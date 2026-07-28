use std::sync::{Arc, Mutex};
use utils::vm_memory::map_memory_region;

use crate::resources::{VmResources, VmObsRessources, ObsRole, Dom0Error};
use crate::observer::utils::{ObserverMemoryRegionDescriptor, TargetMemoryRegionDescriptor};





/// This function performs a memory mapping for the memory of the target and the observer.
pub fn get_memory_descriptors(vm_resources: &Arc<Mutex<VmResources>>,vm_obsresources: &Vec<VmObsRessources>) -> (Vec<ObserverMemoryRegionDescriptor>, TargetMemoryRegionDescriptor) {
    let vmr = vm_resources.lock().unwrap();
    let guard_size: u64 = 4096;

    //Mapping Target memory
    let target_mem_size: u64 = vmr.vm_config.mem_size_mib as u64;
    let target_mapping_size =  guard_size + target_mem_size * 1024 * 1024 + guard_size;

    // mmap and retrieve the pointer for this memory region
    let targuet_memmap = map_memory_region(target_mapping_size as usize)
        .expect("Failed to map memory region for observer and target");

    let target_region = TargetMemoryRegionDescriptor {
        start: targuet_memmap as u64 + guard_size,
        size: target_mem_size * (1024 * 1024),
        flags: libc::MAP_NORESERVE | libc::MAP_PRIVATE,
    };

    println!("Target memory size: {}MBytes Region: Start = {:#x}, Size = {} bytes",target_mem_size,target_region.start, target_region.size);


    //allocate Observer memory
    let mut observer_regions =  Vec::<ObserverMemoryRegionDescriptor>::with_capacity(vm_obsresources.len());
    for obsressource in vm_obsresources  {
        observer_regions.push(get_obs_memory_descriptor(obsressource));
    }

    (observer_regions, target_region)
}

/// This function performs a memory mapping for the memory of the observer.
pub fn get_obs_memory_descriptor(vm_obsresource: &VmObsRessources)->ObserverMemoryRegionDescriptor{
    let guard_size: u64 = 4096;


    let observer_mem_size: u64 = vm_obsresource.observer.vm_config.mem_size_mib as u64;

    let observer_mapping_size =  guard_size + (observer_mem_size) * 1024 * 1024 + guard_size;
    let observer_memmap = map_memory_region(observer_mapping_size as usize)
        .expect("Failed to map memory region for observer and target");


    let observer_region = ObserverMemoryRegionDescriptor {
        start: observer_memmap as u64 + guard_size,
        size: observer_mem_size * (1024 * 1024),
        flags: libc::MAP_NORESERVE | libc::MAP_PRIVATE,
    }; 

    println!("Observer memory size: {}MBytes Region Start = {:#x}, Size = {} bytes",observer_mem_size,observer_region.start, observer_region.size);

    observer_region
}