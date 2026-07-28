// Copyright 2019 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0

use core::option::Option::Some;
use std::os::unix::io::AsRawFd;
use std::path::PathBuf;
use std::rc::Rc;
use std::sync::mpsc::{channel, Receiver, Sender, TryRecvError};
use std::sync::{Arc, Barrier, Mutex};
use std::thread;

use api_server::{ApiServer, HttpServer, ServerError};
use event_manager::{EventOps, EventSet, Events, MutEventSubscriber, SubscriberOps};
use seccompiler::BpfThreadMap;
use vmm::logger::{error, warn, ProcessTimeReporter};
use vmm::observer::utils::TargetMemoryRegionDescriptor;
use vmm::resources::VmResources;
use vmm::rpc_interface::{
    ApiRequest, ApiResponse, PrebootApiController, RuntimeApiController, VmmAction,
};
use vmm::vmm_config::instance_info::InstanceInfo;
use vmm::{EventManager, FcExitCode, VMObserver, Vmm};
use vmm::vmm_config::machine_config::ObserverLaunchPolicy;
use vmm_sys_util::eventfd::EventFd;

#[derive(Debug, thiserror::Error, displaydoc::Display)]
pub enum ApiServerError {
    /// MicroVMStopped without an error: {0:?}
    MicroVMStoppedWithoutError(FcExitCode),
    /// MicroVMStopped with an error: {0:?}
    MicroVMStoppedWithError(FcExitCode),
    /// Failed to open the API socket at: {0}. Check that it is not already used.
    FailedToBindSocket(String),
    /// Failed to bind and run the HTTP server: {0}
    FailedToBindAndRunHttpServer(ServerError),
    /// Failed to build MicroVM from Json: {0}
    BuildFromJson(crate::BuildFromJsonError),
}

#[derive(Debug)]
struct ApiServerAdapter {
    api_event_fd: EventFd,
    from_api: Rc<Receiver<ApiRequest>>,
    to_api: Sender<ApiResponse>,
    controller: RuntimeApiController,
}

impl ApiServerAdapter {

    /// Runs the observer to completion while arising control events are deferred to a `RuntimeApiController`.
    fn run_microvm_observer(
        /*         api_event_fd: EventFd,
                   from_api: Receiver<ApiRequest>,
                   to_api: Sender<ApiResponse>, */
        observer: Arc<Mutex<VMObserver>>,
        observer_event_manager: &mut EventManager,
    ) -> Result<(), FcExitCode> {
        loop {
            observer_event_manager
                .run()
                .expect("EventManager events driver fatal error");

            match observer.lock().unwrap().shutdown_exit_code() {
                Some(FcExitCode::Ok) => break,
                Some(exit_code) => return Err(exit_code),
                None => continue,
            }
        }
        Ok(())
    }

    /// Runs the vmm to completion, while any arising control events are deferred
    /// to a `RuntimeApiController`.
    fn run_microvm_target(
        api_event_fd: EventFd,
        from_api: Rc<Receiver<ApiRequest>>,
        to_api: Sender<ApiResponse>,
        vm_resources: Arc<Mutex<VmResources>>,
        vmm: Arc<Mutex<Vmm>>,
        event_manager: &mut EventManager,
    ) -> Result<(), FcExitCode> {
        let api_adapter = Arc::new(Mutex::new(Self {
            api_event_fd,
            from_api,
            to_api,
            controller: RuntimeApiController::new(vm_resources, vmm.clone()),
        }));
        event_manager.add_subscriber(api_adapter);
        loop {
            event_manager.run().expect("EventManager events driver fatal error");
            match vmm.lock().unwrap().shutdown_exit_code() {
                Some(FcExitCode::Ok) => break,
                Some(exit_code) => return Err(exit_code),
                None => continue,
            }
        }
        /* crossbeam::thread::scope(|s| {
           s.spawn(|_| {
           Ok( loop {
           observer_event_manager
           .run()
           .expect("EventManager events driver fatal error");

           match vmm.lock().unwrap().vm_observer.as_ref().unwrap().lock().unwrap().shutdown_exit_code() {
           Some(FcExitCode::Ok) => break,
           Some(exit_code) => return Err(exit_code),
           None => continue,
           }
           })
           });
           }   
           ); */
        Ok(())
    }

    /// Runs the vmm to completion, while any arising control events are deferred
    /// to a `RuntimeApiController`.
   /*  fn run_microvm(
        api_event_fd: EventFd,
        from_api: Receiver<ApiRequest>,
        to_api: Sender<ApiResponse>,
        vm_resources: Arc<Mutex<VmResources>>,
        vmm: Arc<Mutex<Vmm>>,
        event_manager: &mut EventManager,
        event_manager_observer: &mut EventManager,
    ) -> Result<(), FcExitCode> {
        let api_adapter = Arc::new(Mutex::new(Self {
            api_event_fd,
            from_api,
            to_api,
            controller: RuntimeApiController::new(vm_resources, vmm.clone()),
        }));
        event_manager.add_subscriber(api_adapter);
        loop {

            event_manager.run_with_timeout(3).expect("EventManager events driver fatal error");
            event_manager_observer.run_with_timeout(3).expect("EventManager events driver fatal error");
            match vmm.lock().unwrap().shutdown_exit_code() {
                Some(FcExitCode::Ok) => break,
                Some(exit_code) => return Err(exit_code),
                None => continue,
            }
        }
       
        Ok(())
    } */

    fn handle_request(&mut self, req_action: VmmAction) {
        let response = self.controller.handle_request(req_action);
        // Send back the result.
        self.to_api
            .send(Box::new(response))
            .map_err(|_| ())
            .expect("one-shot channel closed");
    }
}
impl MutEventSubscriber for ApiServerAdapter {
    /// Handle a read event (EPOLLIN).
    fn process(&mut self, event: Events, _: &mut EventOps) {
        let source = event.fd();
        let event_set = event.event_set();

        if source == self.api_event_fd.as_raw_fd() && event_set == EventSet::IN {
            let _ = self.api_event_fd.read();
            println!("Got an event from the API thread");
            match self.from_api.try_recv() {
                Ok(api_request) => {
                    let request_is_pause = *api_request == VmmAction::Pause;
                    self.handle_request(*api_request);

                    // If the latest req is a pause request, temporarily switch to a mode where we
                    // do blocking `recv`s on the `from_api` receiver in a loop, until we get
                    // unpaused. The device emulation is implicitly paused since we do not
                    // relinquish control to the event manager because we're not returning from
                    // `process`.
                    if request_is_pause {
                        // This loop only attempts to process API requests, so things like the
                        // metric flush timerfd handling are frozen as well.
                        loop {
                            let req = self.from_api.recv().expect("Error receiving API request.");
                            let req_is_resume = *req == VmmAction::Resume;
                            self.handle_request(*req);
                            if req_is_resume {
                                break;
                            }
                        }
                    }
                }
                Err(TryRecvError::Empty) => {
                    warn!("Got a spurious notification from api thread");
                }
                Err(TryRecvError::Disconnected) => {
                    panic!("The channel's sending half was disconnected. Cannot receive data.");
                }
            };
        } else {
            error!("Spurious EventManager event for handler: ApiServerAdapter");
        }
    }

    fn init(&mut self, ops: &mut EventOps) {
        if let Err(err) = ops.add(Events::new(&self.api_event_fd, EventSet::IN)) {
            error!("Failed to register activate event: {}", err);
        }
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn run_with_api_observer(
    seccomp_filters: &mut BpfThreadMap,
    observer_seccomp_filters: &mut BpfThreadMap,
    vmm_seccomp_filters: &mut BpfThreadMap,
    _config_json: Option<String>,
    bind_path: PathBuf,
    instance_info: InstanceInfo,
    process_time_reporter: ProcessTimeReporter,
    boot_timer_enabled: bool,
    api_payload_limit: usize,
    mmds_size_limit: usize,
    metadata_json: Option<&str>,
    observer_console: bool,
) -> Result<(), ApiServerError> {
    // FD to notify of API events. This is a blocking eventfd by design.
    // It is used in the config/pre-boot loop which is a simple blocking loop
    // which only consumes API events.
    let api_event_fd = EventFd::new(libc::EFD_SEMAPHORE).expect("Cannot create API Eventfd.");
    // FD used to signal API thread to stop/shutdown.
    let api_kill_switch = EventFd::new(libc::EFD_NONBLOCK).expect("Cannot create API kill switch.");

    // Channels for both directions between Vmm and Api threads.
    let (to_observer, from_api) = channel();
    let (to_api, from_observer) = channel();

    //copies of channels for both directions between Vmm and Api threads. (now for observer)
    let (to_vmm, copy_from_api) = channel();
    let copy_to_api = to_api.clone();
    let observer_runtime_req = to_vmm.clone();

    let to_observer_event_fd = api_event_fd
        .try_clone()
        .expect("Failed to clone API event FD");
    let api_event_fd_clone = api_event_fd
        .try_clone()
        .expect("Failed to clone API event FD for build");

    let api_seccomp_filter = seccomp_filters
        .remove("api")
        .expect("Missing seccomp filter for API thread.");

    let mut server = match HttpServer::new(&bind_path) {
        Ok(s) => s,
        Err(ServerError::IOError(inner)) if inner.kind() == std::io::ErrorKind::AddrInUse => {
            let sock_path = bind_path.display().to_string();
            return Err(ApiServerError::FailedToBindSocket(sock_path));
        }
        Err(err) => {
            return Err(ApiServerError::FailedToBindAndRunHttpServer(err));
        }
    };

    let api_kill_switch_clone = api_kill_switch
        .try_clone()
        .expect("Failed to clone API kill switch");

    server
        .add_kill_switch(api_kill_switch_clone)
        .expect("Cannot add HTTP server kill switch");

    // Start the separate API thread.
    let api_thread = thread::Builder::new()
        .name("fc_api".to_owned())
        .spawn(move || {
            ApiServer::new(to_observer, from_observer,to_observer_event_fd).run(
                server,
                process_time_reporter,
                &api_seccomp_filter,
                api_payload_limit,
            );
        })
    .expect("API thread spawn failed.");
    //TODO when do we effectively use the event_manager?



    // Configure, build and start the microVM.
    let vm_resources = PrebootApiController::init_vm_resources(metadata_json, true/* boot_timer_enabled */, mmds_size_limit);
     
            let _ = crossbeam::thread::scope(|s| {
                let n = 2;
                let barrier = Arc::new(Barrier::new(n));
                let res_before_build_barrier = Arc::new(Barrier::new(n));
                let (to_vmm_req, from_observer_req) = channel();
                let (to_obs_req, from_vmm_req) = channel();
                let (obs_probe_to_api, from_observer_to_api) = channel();
                let barrier_observer = barrier.clone();
                let barrier_vmm = barrier.clone();
                let obs_res_before_build_barrier = res_before_build_barrier.clone();
                let target_res_before_build_barrier = res_before_build_barrier.clone();
                let instance_info2 = instance_info.clone();
                let instance_info3 = instance_info.clone();
                let vm_resources2 = vm_resources.clone();
                let vm_resources3 = vm_resources.clone();
                let vm_resources4 = vm_resources.clone();
                let api_event_fd_reboot = api_event_fd
                    .try_clone()
                    .expect("Failed to clone API event FD for build");

                let target_region = TargetMemoryRegionDescriptor::default();
                let target_region_arc = Arc::new(Mutex::new(target_region));
                let target_region_arc2 = target_region_arc.clone();
                // let mut launch_policy;
                // {
                    todo!();
                    // launch_policy = vm_resources2.lock().unwrap().observer_config.observer_launch_policy;
                // }
                // we get the size of the target and the size of observers

        let observer_thread = s.spawn(move |_| {
                    let time_measure = std::time::Instant::now();

                    let mut observer_event_manager = EventManager::new().expect("Unable to create EventManager");

                    
                    let build_result = PrebootApiController::build_micro_vm_from_requests_observer(observer_seccomp_filters, &mut observer_event_manager, None, instance_info2, vm_resources2, &from_api, &to_api, todo!(), to_vmm_req, from_vmm_req, obs_probe_to_api, target_region_arc2, Some(obs_res_before_build_barrier.clone()), Some(barrier_observer.clone()), observer_console);


                    
                    let result = build_result.map(|observer| {
                        let policy = todo!();// vm_resources.clone().lock().unwrap().observer_config.observer_launch_policy;
                        if ObserverLaunchPolicy::ObserverBeforeTarget == policy {
                            //wait for the target to be built
                            barrier_observer.clone().wait();
                        }
                        println!("[FIRECRACKER] VMM thread: Time to build observer microvm {:?}", time_measure.elapsed().as_micros());

                        ApiServerAdapter::run_microvm_observer(
                            observer,
                            &mut observer_event_manager,
                        )
                    });
                    match result {
                        Ok(Ok(())) => Ok(()),
                        Ok(Err(exit_code)) => Err(ApiServerError::MicroVMStoppedWithoutError(exit_code)),
                        Err(exit_error) => Err(ApiServerError::MicroVMStoppedWithError(exit_error)),
                    } 
                });
                let reboot_watcher = s.spawn(move |_| {
                    loop {
                        from_observer_to_api.recv().expect("Error receiving API request.");
                        println!("[FIRECRACKER] Rebooting target from API");
                        vm_resources4.lock().unwrap().reboot_target = true;
                        api_event_fd_reboot.write(1).unwrap();
                        let ctrl_alt_del_signal = VmmAction::SendCtrlAltDel;
                        observer_runtime_req.send(Box::new(ctrl_alt_del_signal)).expect("Error sending CtrlAltDel signal");
                    }
                });
                let vmm_thread = s.spawn(move |_| {
                    /* match launch_policy {
                        ObserverLaunchPolicy::ObserverBeforeTarget => {
                            //wait for the observer to be built
                             barrier_vmm.clone().wait();
                        },
                        _ => {}
                    } */
                    //barrier_vmm.wait();
                    let mut result_vmm: Result<Result<(), FcExitCode>, FcExitCode>;


                    let from_observer_req_rc = Rc::new(from_observer_req);
                    let copy_from_api_rc = Rc::new(copy_from_api);
                    let mut reboot_time = std::time::Instant::now();
                    let mut time_measure = std::time::Instant::now();
                    
                    loop {
                        time_measure = std::time::Instant::now();
                        let mut event_manager = EventManager::new().expect("Unable to create EventManager");
                        // Create the firecracker metrics object responsible for periodically printing metrics.
                        let firecracker_metrics = Arc::new(Mutex::new(super::metrics::PeriodicMetrics::new()));
                        event_manager.add_subscriber(firecracker_metrics.clone());
                        //TODO write other versions of build_micro_vm_from_requests_target and run_microvm_target
                        let build_result_vmm = PrebootApiController::build_micro_vm_from_requests_target(
                            vmm_seccomp_filters, &mut event_manager, None, instance_info3.clone(),vm_resources3.clone(),
                        barrier_vmm.clone(), from_observer_req_rc.clone(), to_obs_req.clone(),target_region_arc.clone(),target_res_before_build_barrier.clone(), observer_console);

                        result_vmm = build_result_vmm.map(|vmm| {
                        firecracker_metrics
                                .lock()
                                .expect("Poisoned lock")
                                .start(super::metrics::WRITE_METRICS_PERIOD_MS); 
                        
                        let is_reboot = vm_resources3.lock().unwrap().is_reboot;
                        let policy = todo!();// vm_resources3.lock().unwrap().observer_config.observer_launch_policy;
                        if !is_reboot && ObserverLaunchPolicy::ObserverAfterTarget == policy {
                            //wait for the observer to be built
                            barrier_vmm.clone().wait();
                            vm_resources3.lock().unwrap().is_reboot = false;
                        }
                        println!("[FIRECRACKER] VMM thread: Time to build target microvm {:?}", time_measure.elapsed().as_micros());

                            ApiServerAdapter::run_microvm_target(
                                api_event_fd.try_clone().unwrap(),
                                copy_from_api_rc.clone(),
                                copy_to_api.clone(),
                                vm_resources3.clone(),
                                vmm,
                                &mut event_manager,
                                
                            )
                        });
                        reboot_time = std::time::Instant::now();
                        if vm_resources3.lock().unwrap().reboot_target {
                            vm_resources3.lock().unwrap().reboot_target = false;
                            vm_resources3.lock().unwrap().is_reboot = true;
                            //TODO generalize this to all devices in a prepare_reboot function
                            //discard all the block devices already registered and reinitialize new ones
                            let block_configs = vm_resources3.lock().unwrap().block.configs();
                            vm_resources3.lock().unwrap().block.list.clear();

                            for block_config in block_configs {
                                vm_resources3.lock().unwrap().set_block_device(block_config)
                                .map_err( |e| {
                                    error!("[FIRECRACKER] Failed to set block device for reboot: {:?}", e);
                                });
                            }
                            //clear the block devices 
                            //println!("BLOCKS AFTER FROM API {:?}", vm_resources3.lock().unwrap().block.list);
                            //send Ctrl alt del to the target to shutdown it will reboot in the loop

                            continue;
                        } else {
                            println!("[FIRECRACKER] VMM thread: Stopping target from API");
                            break;
                        }
                    }
                    match result_vmm {
                        Ok(Ok(())) => Ok(()),
                        Ok(Err(exit_code)) => Err(ApiServerError::MicroVMStoppedWithoutError(exit_code)),
                        Err(exit_error) => Err(ApiServerError::MicroVMStoppedWithError(exit_error)),
                    }
                });
               /*  let vmm_thread = s.spawn(move |_| {
                    let mut event_manager = EventManager::new().expect("Unable to create EventManager");
                    // Create the firecracker metrics object responsible for periodically printing metrics.
                    let firecracker_metrics = Arc::new(Mutex::new(super::metrics::PeriodicMetrics::new()));
                    event_manager.add_subscriber(firecracker_metrics.clone());
                    //barrier_vmm.wait();
                    println!("VMM THREAD STARTED");
                    let build_result_vmm = PrebootApiController::build_micro_vm_from_requests_target(
                        vmm_seccomp_filters, &mut event_manager, None, instance_info3,vm_resources3.clone(),
                    barrier_vmm, from_observer_req, to_obs_req);
            
                    let result_vmm = build_result_vmm.map(|vmm| {
                    firecracker_metrics
                            .lock()
                            .expect("Poisoned lock")
                            .start(super::metrics::WRITE_METRICS_PERIOD_MS); 
            
                        ApiServerAdapter::run_microvm_target(
                            api_event_fd,
                            copy_from_api,
                            copy_to_api,
                            vm_resources3.clone(),
                            vmm,
                            &mut event_manager,
                            
                        )
                    });
                    match result_vmm {
                        Ok(Ok(())) => Ok(()),
                        Ok(Err(exit_code)) => Err(ApiServerError::MicroVMStoppedWithoutError(exit_code)),
                        Err(exit_error) => Err(ApiServerError::MicroVMStoppedWithError(exit_error)),
                    } 
                });
 */
                let _ = observer_thread.join().expect("Observer thread should join");
                let _ = vmm_thread.join().expect("Vmm thread should join");
                //print the errors here
                
            }   
        );
          
    //observer thread   

    /* 
       let build_result = PrebootApiController::build_micro_vm_from_requests_observer(
       seccomp_filters, &mut observer_event_manager, None, instance_info.clone(),vm_resources.clone(),
       &from_api, &to_api, &api_event_fd_clone);

       let result = build_result.map(|(observer)| {
       ApiServerAdapter::run_microvm_observer(
       observer,
       &mut observer_event_manager,
       )
       });
       */
    // end of observer thread

    /*  let build_result_vmm = PrebootApiController::build_micro_vm_from_requests_target(
        seccomp_filters, &mut observer_event_manager, None, instance_info.clone(),vm_resources.clone()/* , preboot_controller2.clone() */);

    let result_vmm = build_result_vmm.map(|(vmm)| {
        firecracker_metrics
            .lock()
            .expect("Poisoned lock")
            .start(super::metrics::WRITE_METRICS_PERIOD_MS); 

        ApiServerAdapter::run_microvm_target(
            api_event_fd,
            from_api,
            to_api,
            vm_resources.clone(),
            vmm,
            &mut event_manager,

        )
    }); */
    //end of vmm thread 
    api_kill_switch.write(1).unwrap();
    // This call to thread::join() should block until the API thread has processed the
    // shutdown-internal and returns from its function.
    api_thread.join().expect("Api thread should join");

    //TODO checkout the error handling
    Ok(())
}

/* #[allow(clippy::too_many_arguments)]
   pub(crate) fn run_with_api(
   seccomp_filters: &mut BpfThreadMap,
   config_json: Option<String>,
   bind_path: PathBuf,
   instance_info: InstanceInfo,
   process_time_reporter: ProcessTimeReporter,
   boot_timer_enabled: bool,
   api_payload_limit: usize,
   mmds_size_limit: usize,
   metadata_json: Option<&str>,
   ) -> Result<(), ApiServerError> {
// FD to notify of API events. This is a blocking eventfd by design.
// It is used in the config/pre-boot loop which is a simple blocking loop
// which only consumes API events.
let api_event_fd = EventFd::new(libc::EFD_SEMAPHORE).expect("Cannot create API Eventfd.");
// FD used to signal API thread to stop/shutdown.
let api_kill_switch = EventFd::new(libc::EFD_NONBLOCK).expect("Cannot create API kill switch.");

// Channels for both directions between Vmm and Api threads.
let (to_vmm, from_api) = channel();
let (to_api, from_vmm) = channel();

let to_vmm_event_fd = api_event_fd
.try_clone()
.expect("Failed to clone API event FD");
let api_seccomp_filter = seccomp_filters
.remove("api")
.expect("Missing seccomp filter for API thread.");

let mut server = match HttpServer::new(&bind_path) {
Ok(s) => s,
Err(ServerError::IOError(inner)) if inner.kind() == std::io::ErrorKind::AddrInUse => {
let sock_path = bind_path.display().to_string();
return Err(ApiServerError::FailedToBindSocket(sock_path));
}
Err(err) => {
return Err(ApiServerError::FailedToBindAndRunHttpServer(err));
}
};

let api_kill_switch_clone = api_kill_switch
.try_clone()
.expect("Failed to clone API kill switch");

server
.add_kill_switch(api_kill_switch_clone)
.expect("Cannot add HTTP server kill switch");

// Start the separate API thread.
let api_thread = thread::Builder::new()
.name("fc_api".to_owned())
.spawn(move || {
ApiServer::new(to_vmm, from_vmm, to_vmm_event_fd).run(
server,
process_time_reporter,
&api_seccomp_filter,
api_payload_limit,
);
})
.expect("API thread spawn failed.");
//TODO when do we effectively use the event_manager?
let mut event_manager = EventManager::new().expect("Unable to create EventManager");
let mut observer_event_manager = EventManager::new().expect("Unable to create EventManager");

// Create the firecracker metrics object responsible for periodically printing metrics.
let firecracker_metrics = Arc::new(Mutex::new(super::metrics::PeriodicMetrics::new()));
event_manager.add_subscriber(firecracker_metrics.clone());

// Configure, build and start the microVM.
let build_result = match config_json {
Some(json) => super::build_microvm_from_json(
    seccomp_filters,
    &mut event_manager,
    &mut observer_event_manager,
    json,
    instance_info,
    boot_timer_enabled,
    mmds_size_limit,
    metadata_json,
)
.map_err(ApiServerError::BuildFromJson),
    None => PrebootApiController::build_microvm_from_requests(
        seccomp_filters,
        &mut event_manager,
        &mut observer_event_manager,
        instance_info,
        &from_api,
        &to_api,
        &api_event_fd,
        boot_timer_enabled,
        mmds_size_limit,
        metadata_json,
    )
    .map_err(ApiServerError::MicroVMStoppedWithError),
    };

let result = build_result.map(|(vm_resources, vmm)| {
    firecracker_metrics
        .lock()
        .expect("Poisoned lock")
        .start(super::metrics::WRITE_METRICS_PERIOD_MS);

    ApiServerAdapter::run_microvm(
        api_event_fd,
        from_api,
        to_api,
        vm_resources,
        vmm,
        &mut event_manager,
        &mut observer_event_manager
    )
});

api_kill_switch.write(1).unwrap();
// This call to thread::join() should block until the API thread has processed the
// shutdown-internal and returns from its function.
api_thread.join().expect("Api thread should join");

match result {
    Ok(Ok(())) => Ok(()),
    Ok(Err(exit_code)) => Err(ApiServerError::MicroVMStoppedWithoutError(exit_code)),
    Err(exit_error) => Err(exit_error),
}
}
*/
