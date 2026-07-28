
use std::collections::HashMap;
use std::any::Any;
use std::sync::{Arc, Mutex, Barrier, atomic::AtomicU32, RwLock};
use std::sync::mpsc::{channel, Receiver, Sender};
use std::thread;
use seccompiler::BpfThreadMap;
use utils::vm_memory::AtomicBitmap;
use std::io::Write;

use crate::logger::{info, error};
use crate::{FcExitCode, MembraneConfig, VMObserver, Vmm, vmm_config};
use crate::{InstanceInfo, EventManager};
use crate::{BuildFromJsonError};
use crate::resources::{VmResources, VmObsRessources, ObsRole, Dom0Error};
use crate::observer::utils::{ObserverMemoryRegionDescriptor, TargetMemoryRegionDescriptor};
use crate::builder::{build_and_boot_observer_vm_from_json, build_and_boot_target_vm_from_json};
use crate::vmm_config::machine_config::ObserverLaunchPolicy;

///Error's related to the membrane
#[derive(Debug, thiserror::Error, displaydoc::Display)]
pub enum MembraneError{
    /// MicroVMStopped without an error: {0:?}
    Shutdown(FcExitCode),
    /// Failed to build MicroVM from Json: {0}
    BuildMicroVMFromJson(BuildFromJsonError),
    /// Dom0 related error
    Dom0(Dom0Error),
}

/// Struct Holding all object's project
pub struct Membrane{
    // Var
    killswitch: Arc<RwLock<bool>>,
    channels: MembraneChannel,

    // Target
    target: Arc<Mutex<Vmm>>,
    target_args: Arc<TargetArgs>,
    // target_mem_desc: TargetMemoryRegionDescriptor,
    // target_resources: Option<Arc<Mutex<VmResources>>>, // add these in the vmm
    
    // Observer
    observers: Mutex<HashMap<u32, Arc<Mutex<VMObserver>>>>, 
    observer_last_id: AtomicU32,

    // Event manager
    // curently not used, will be the same for all vm's
    // pub event_manager: EventManager,

    // Reboot watcher
    from_observer_to_api: Receiver<u8>

}

struct TargetArgs{
    instance_info: InstanceInfo, // change this
    vm_resources: Arc<Mutex<VmResources>>,
    seccomp_filters: BpfThreadMap,
    barrier: Arc<Barrier>,
    // from_obs_req: Arc<Receiver<Box<dyn Any + Send + Sync>>>, // unused by the vm should remove
    // to_obs_req: Sender<Box<dyn Any + Send + Sync>>,
    target_mem_desc: Arc<Mutex<TargetMemoryRegionDescriptor>>,
    res_before_build_barrier_vmm: Arc<Barrier>,
    observer_console : bool,
    observer_launch_policy: ObserverLaunchPolicy,
    obs_probe_to_api_arc: Arc<Mutex<Sender<u8>>>
}
struct MembraneChannel{
}

impl Membrane{
    /// Creating the structure
    pub fn new(
        seccomp_filters: &BpfThreadMap,
        config_yaml: Option<String>,
        instance_info: InstanceInfo, 
        boot_timer_enabled: bool,
        mmds_size_limit: usize, 
        metadata_json: Option<&str>, 
        observer_console: bool,
    ) -> Self{

        let timer = std::time::Instant::now();
        /// Extracting Resources and Memory
        let (mut ressource_target, mut resources_observers):(VmResources,Vec<VmObsRessources>) =
        MembraneConfig::from_yaml(config_yaml.as_ref().unwrap(), &instance_info, mmds_size_limit, metadata_json)
            .map_err(BuildFromJsonError::ParseFromJson)
            .map_err(MembraneError::BuildMicroVMFromJson)
            .expect("Failed to parse membrane config");

        ressource_target.boot_timer = boot_timer_enabled;
        let vm_resources = Arc::new(Mutex::new(ressource_target));
        // TODO make this a local function
        let (observer_mem_desc, target_mem_desc) = super::utils::get_memory_descriptors(&vm_resources,&resources_observers);

        let n = resources_observers.len() + 1; // vmm + observers

        let barrier = Arc::new(Barrier::new(n));
        let res_before_build_barrier = Arc::new(Barrier::new(n));//barrierre wait demarage target ? 


        /// Creating Chanels
        // Dig more, these are were used by the REST API (usefull for the new api)

        // to_vmm_req should be given to the observer but curently is None
        // from_observer_req given for the creation of the target but never used
        let (to_vmm_req, from_observer_req) = channel::<Box<dyn Any + Send + Sync>>();
        // to_obs_req given to the target, used for reboot?
        // from_vmm_req should be given to the observer this is used by the Conf Probe and is the receiver side
        let (to_obs_req, from_vmm_req) = channel::<Box<dyn Any + Send + Sync>>();
        // obs_probe_to_api attached to the observer's Conf Probe -> used for requesting reboot from the observer side
        // is also used in the main code to signal that target has finished
        // from_observer_to_api -> used in the main code in the reboot watcher to exit the reboot watcher
        let (obs_probe_to_api, from_observer_to_api) = channel::<u8>();
        let obs_probe_to_api_arc = Arc::new(Mutex::new(obs_probe_to_api.clone()));
        // let (observer_sender, observer_receiver) = channel::<Arc<Mutex<VMObserver>>>(); //stop start Observer
        

        println!("Parsed VM resources from JSON in {} µs", timer.elapsed().as_micros());
        assert_eq!(observer_mem_desc.len(),resources_observers.len());

        // Extract the observer_launch_policy from the first observer
        // This is the authoritative value that will be used by all threads
        let observer_launch_policy = resources_observers.first()
        .expect("At least one observer required")
        .observer.vm_config.observer_launch_policy;

        /// Spawn the Target
        let target_args = Arc::new(TargetArgs{
            instance_info: instance_info, // change this
            vm_resources: vm_resources.clone(),
            seccomp_filters: seccomp_filters.clone(),
            barrier: barrier.clone(),
            // from_obs_req: Arc::new(from_observer_req),
            // to_obs_req: to_obs_req,
            target_mem_desc: Arc::new(Mutex::new(target_mem_desc)),
            res_before_build_barrier_vmm: res_before_build_barrier,
            observer_console : observer_console,
            observer_launch_policy: observer_launch_policy,
            obs_probe_to_api_arc: obs_probe_to_api_arc.clone(),
        });

        let vmm_timer = std::time::Instant::now();
        let target = 
            Membrane::spawn_target(target_args.clone(), observer_launch_policy);
        let target_boot_time_us = vmm_timer.elapsed().as_micros();
        println!("[FIRECRACKER] Target VM built in {} µs", target_boot_time_us);

        // let vmm = match vmm_res {
            // Ok(vmm) => vmm,
            // Err(e) => {
                // error!("Failed to build microVM from JSON: {:?}", e);
                // return Err(e);
            // }
        // };

        // Write target boot time to file (only on first boot, not on reboot)
        match std::fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open("/tmp/goodkit_firecracker_boot_time.txt") {
            Ok(mut file) => {
                if let Err(e) = writeln!(file, "Target: {} µs", target_boot_time_us) {
                    error!("Failed to write target boot time: {:?}", e);
                }
                if let Err(e) = file.flush() {
                    error!("Failed to flush target boot time: {:?}", e);
                }
            },
            Err(e) => error!("Failed to open boot time file for target: {:?}", e),
        }

        /// Creating the Membrane
        let mut membrane = Membrane {
            killswitch: Arc::new(RwLock::new(false)),
            channels: MembraneChannel{
                //if needed add the channels
            },
            observers: Mutex::new(HashMap::new()),
            target: target.unwrap(),
            target_args: target_args.clone(),
            observer_last_id: 0.into(),
            from_observer_to_api,
            // event_manager: EventManager::new().expect("Unable to create EventManager"),
        };
        

        /// Spawn Reboot watcher
        // thread::spawn(move ||{membrane.reboot_watcher(from_observer_to_api);});

        ///Creating Observers
        // POC
        // first observer is Dom0
        // other are client
        // init memory linking 
        // Might remove it later if we dont need Dom0
        // TODO check if this realy usefull
        println!("Before linking Observer mem descriptor : {:#x?}, and target mem descriptor : {:#x?}",observer_mem_desc, target_mem_desc);
        ObsRole::link_memory(&mut resources_observers).map_err(MembraneError::Dom0).expect("Failed to assign Dom0 role");;



        // making sure we have as much mem_desc as resources
        for (i,(mut resources_observer, obs_mem_desc)) in resources_observers.into_iter().zip(observer_mem_desc).enumerate() {
            // must remove this
            resources_observer.observer_launch_policy = observer_launch_policy;
            
            membrane.spawn_observer(
                    resources_observer,
                    seccomp_filters.clone(),
                    // None,
                    // None,
                    Some(obs_probe_to_api_arc.clone()), //Should not be none
                    obs_mem_desc,
                    target_mem_desc,
                    vm_resources.clone(),
                    barrier.clone(),
                    observer_console,
            )
            .unwrap();//crosbeam block + debuging
        }
        
        /// Return the Membrane value
        membrane
    }


    /// Spawn Observer and run it
    // TODO check if the return type really needed
    pub fn spawn_observer(
        &self,
        vm_resources: VmObsRessources,                                              // created with the config yaml
        seccomp_filters: BpfThreadMap,                                             // created in the main
        // to_vmm_req : Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,        // Set to None for now
        // from_vmm_req : Option<Arc<Mutex<Receiver<Box<dyn Any + Send + Sync>>>>>,    // Set to None for now
        observer_to_probe_api: Option<Arc<Mutex<Sender<u8>>>>,                      // Same for all observers
        observer_mem_desc: ObserverMemoryRegionDescriptor,                          // extracted same time as the resources
        target_mem_desc: TargetMemoryRegionDescriptor,                              // target vm resources
        block: Arc<Mutex<VmResources>>,                                             
        barrier: Arc<Barrier>,
        observer_console: bool,
    ) -> Result<Arc<Mutex<VMObserver>>, MembraneError>{
        // this channel is necessary since the self cant have its ownership transfered in a thread
        let (send, recv) = channel::<Arc<Mutex<VMObserver>>>();
        let obs_id = self.next_id();
        let killswitch = self.killswitch.clone();
        thread::spawn(move ||{
            let killswitch = killswitch.clone();
            let observer_timer = std::time::Instant::now();
            let mut observer_event_manager = EventManager::new().expect("Unable to create EventManager");
            
            let instance_info = InstanceInfo {
                id: format!("Observer_n°{obs_id}"),
                state: crate::VmState::NotStarted,
                vmm_version: env!("CARGO_PKG_VERSION").to_string(),
                app_name: "Firecracker".to_string(),
            };
            let observer_launch_policy = vm_resources.observer_launch_policy;
            let observer = build_and_boot_observer_vm_from_json(
                &instance_info,
                vm_resources,
                &mut observer_event_manager,
                &seccomp_filters.clone(),
                send,
                None,
                None,
                observer_to_probe_api.clone(),
                observer_mem_desc,
                target_mem_desc,
                block,
                barrier.clone(),
                observer_console
            ).map_err(BuildFromJsonError::StartMicroVM)
            .map_err(MembraneError::BuildMicroVMFromJson)
            .expect("error creating observer");

            
            //TODO check that the right policy is here
            match observer_launch_policy {
                ObserverLaunchPolicy::ObserverAfterTarget => {
                    // Already waited in builder
                },
                ObserverLaunchPolicy::ObserverBeforeTarget => {
                    barrier.clone().wait();
                },
                ObserverLaunchPolicy::ObserverWithTarget => {
                    // Do nothing for now
                },
            }
            info!("Successfully started microvm that was configured from one single json");
            let observer_boot_time_us = observer_timer.elapsed().as_micros();
            println!("[FIRECRACKER] Observer {} built in {} µs", obs_id, observer_boot_time_us);

            // Write observer boot time to file
            match std::fs::OpenOptions::new()
                .create(true)
                .append(true)
                .open("/tmp/goodkit_firecracker_boot_time.txt") {
                Ok(mut file) => {
                    if let Err(e) = writeln!(file, "Observer_n°{}: {} µs", obs_id, observer_boot_time_us) {
                        error!("Failed to write observer {} boot time: {:?}", obs_id, e);
                    }
                    if let Err(e) = file.flush() {
                        error!("Failed to flush observer {} boot time: {:?}", obs_id, e);
                    }
                },
                Err(e) => error!("Failed to open boot time file for observer {}: {:?}", obs_id, e),
            }
            loop {
                observer_event_manager
                    .run()
                    .expect("Failed to start the observer event manager");

                // println!("OBSERVER => {} get VMEXIT",i);    
                // observer.lock().unwrap().stop(FcExitCode::Ok);
                if *killswitch.read().unwrap() {break}
                match observer.lock().unwrap().shutdown_exit_code() {
                    Some(FcExitCode::Ok) => {break},
                    Some(exit_code) => return Err(MembraneError::Shutdown(exit_code)),
                    None => continue,
                }
            }
            Ok(())
        });
        let observer = recv.recv().expect("Unnable to retrieve the observer from the channel");
        let mut list = self.observers.lock().unwrap();
        list.insert(obs_id, observer.clone());
        Ok(observer)
    }

    fn reboot_target(&mut self) {
        // maybe check if is_reboot still at true before creating new target
        let new_target = Membrane::spawn_target(
            self.target_args.clone(),
            ObserverLaunchPolicy::ObserverWithTarget
        );
        {self.target_args.vm_resources.lock().unwrap().is_reboot = false;} //givup ownership of this lock
        self.target = new_target.unwrap();
    }
    /// Create the Target Vm and run it
    // TODO maybe rather than returning the vmm return the thread to join on it in the reboot watcher?
    fn spawn_target(args: Arc<TargetArgs>, observer_launch_policy: ObserverLaunchPolicy,) -> Result<Arc<Mutex<Vmm>>, MembraneError> {
        let (send, recv) = channel::<Arc<Mutex<Vmm>>>();
        thread::spawn(move||{
            // if target.is_some(){panic!("Membrane cannot handle more than one target for now");}
            let vm_resources_vmm = args.vm_resources.clone();
            let mut event_manager = EventManager::new().expect("Unable to create EventManager");
            
            // TODO check if these two line really important because impossible to import the PeriodicMetrics type to here unless making it public
            // let firecracker_metrics = Arc::new(Mutex::new(metrics::PeriodicMetrics::new()));
                    
            let mut reboot_timer = std::time::Instant::now();
            

            let vmm_res = build_and_boot_target_vm_from_json(
                &args.instance_info,
                vm_resources_vmm.clone(),
                &mut event_manager,
                &args.seccomp_filters,
                args.barrier.clone(),
                // args.from_obs_req,
                // args.to_obs_req.clone(),
                args.target_mem_desc.clone(),
                args.res_before_build_barrier_vmm.clone(),
                args.observer_console,
                observer_launch_policy,
            ).map_err(BuildFromJsonError::StartMicroVM).map_err(MembraneError::BuildMicroVMFromJson).expect("Unnbale to create target");
            send.send(vmm_res.clone());
            // TODO handle Err in case build fails
            info!("Successfully built and booted target");
            let policy = observer_launch_policy;
            println!("TARGET POLICY {:?}", policy);
            match policy {
                ObserverLaunchPolicy::ObserverAfterTarget => {args.barrier.clone().wait();},
                ObserverLaunchPolicy::ObserverWithTarget => {/*Do nothing for now*/},
                ObserverLaunchPolicy::ObserverBeforeTarget => {/*Already waited in builder*/},
            }
            
            //Running the VM
            println!("[FIRECRACKER] VMM thread: Reboot timer: {} µs", reboot_timer.elapsed().as_micros());
            
            loop {
                event_manager
                    .run()
                    .expect("Failed to start the event manager");
        
                match vmm_res.lock().unwrap().shutdown_exit_code() {
                    Some(FcExitCode::Ok) => {break},
                    Some(exit_code) => {
                        args.obs_probe_to_api_arc.lock().unwrap().send(1_u8).unwrap(); // Shutdown the observers 
                        return Err(MembraneError::Shutdown(exit_code))
                    },
                    None => continue,
                }
            }
            if vm_resources_vmm.lock().unwrap().reboot_target {
                reboot_timer = std::time::Instant::now();
                vm_resources_vmm.lock().unwrap().reboot_target = false;
                vm_resources_vmm.lock().unwrap().is_reboot = true;
                //TODO generalize this to all devices in a prepare_reboot function
                //discard all the block devices already registered and reinitialize new ones
                let block_configs = vm_resources_vmm.lock().unwrap().block.configs();
                vm_resources_vmm.lock().unwrap().block.list.clear();

                for block_config in block_configs {
                    vm_resources_vmm.lock().unwrap().set_block_device(block_config)
                    .map_err( |e| {
                        error!("[FIRECRACKER] Failed to set block device for reboot: {:?}", e);
                    });
                }
                //clear the block devices 
                //println!("BLOCKS AFTER FROM API {:?}", vm_resources3.lock().unwrap().block.list);
                //send Ctrl alt del to the target to shutdown it will reboot in the loop
                
                //notify reboot_target to start the reboot
                println!("[FIRECRACKER] VMM thread: Notifying the reboot watcher to launch the new Target");
                args.obs_probe_to_api_arc.lock().unwrap().send(2_u8).unwrap(); //send start reboot
            } else {
                println!("[FIRECRACKER] VMM thread: Stopping target from API");
                args.obs_probe_to_api_arc.lock().unwrap().send(1_u8).unwrap(); //shutdown cleanly
            }
            Ok(())
        });
        let vmm_res = recv.recv().expect("Unnable to retrieve Vmm from channel");
        Ok(vmm_res)
        
    }


    /// Reboot watcher
    /// must be executed after spawn_target
    pub fn reboot_watcher(&mut self, /*from_observer_to_api: Receiver<u8>,*/) -> Result<(), MembraneError> {
        let vmm_arc = self.target.clone();
        let target_args = self.target_args.clone();
        loop {
            // Wait to receive a reboot command from an observer
            if self.from_observer_to_api.recv().unwrap() == 1 { self.shutdown(); break; } //1 is global shutdown 0 asked from observer
            info!("Reboot request received from observer!");
            
            vmm_arc
                .lock()
                .expect("Poisoned lock")
                .send_ctrl_alt_del()
                .expect("Error sending Ctrl+Alt+Del signal to VMM");
            target_args.vm_resources.lock().unwrap().reboot_target = true; // Set flag for VMM's main loop
            loop{
                // ignore all messages except from the target to restart
                // if an other observer asks for a reboot we must ignore
                // target will not ask for the reboot watcher to stop while rebooting?
                if self.from_observer_to_api.recv().unwrap() == 2 { self.reboot_target(); break; }
            }
        }
        Ok(())
    }

    /// Returns the old value and increments by 1 in one atomic step
    fn next_id(&self) -> u32 {
        self.observer_last_id.fetch_add(1, std::sync::atomic::Ordering::SeqCst)
    }

    /// Turns off all observer if not turned off yet
    pub fn shutdown_obs(&self) -> Result<(), MembraneError>{
        info!("Shuting down observers");
        let observers = self.observers.lock().unwrap();
        for (id,vmobs) in &*observers{
            let mut observer = vmobs.lock().unwrap();
            if(observer.shutdown_exit_code.is_none()) {observer.stop(crate::FcExitCode::Ok);}
            // else {info!("observer already shutdown")}
        }
        Ok(())
    }

    /// Updating the exit membrane field to true
    pub fn shutdown(&self) -> Result<bool, MembraneError> {
        info!("setting membrane exit field to true");
        let mut killswitch = self.killswitch.write().unwrap();
        let old = *killswitch;
        *killswitch = true;
        Ok(old)
    }

    // /// Getter for the exit field
    // fn exit(&self) -> bool{
    //     let val = *self.killswitch.read().unwrap();
    //     val
    // }

    /// Main Membrane loop handling the event manager
    pub fn loop_membrane(&self){
        loop {
            // self.event_manager
            //     .run()
            //     .expect("Failed to start the observer event manager");
            
            if *self.killswitch.read().unwrap() {break}
            // loop on all vmm and stop if all stoped
            // for((&id, &observer) in self.observers.lock().unwrap().iter()){
            //     match observer.lock().unwrap().shutdown_exit_code() {
            //         Some(exit_code) => ,
            //         None => continue,
            //     }
            // }
        }
    }
    
}

