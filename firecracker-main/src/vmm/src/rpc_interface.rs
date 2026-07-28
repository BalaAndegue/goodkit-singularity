// Copyright 2019 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0

use std::any::Any;
use std::fmt::{self, Debug};
use std::rc::Rc;
use std::sync::mpsc::{Receiver, Sender};
use std::sync::{Arc, Barrier, Mutex, MutexGuard};

use seccompiler::BpfThreadMap;
use semver::Op;
use serde_json::Value;
use utils::vm_memory::map_memory_region;
/* #[cfg(test)]
use tests::{
    build_and_boot_microvm, create_snapshot, restore_from_snapshot, MockVmRes as VmResources,
    MockVmm as Vmm,
}; */

use super::VmmError;
//#[cfg(not(test))]
use super::{
   persist::create_snapshot, persist::restore_from_snapshot,
    resources::VmResources, Vmm,
};
use crate::builder::{build_and_boot_observer_vm, build_and_boot_target_vm, StartMicrovmError};
use crate::cpu_config::templates::{CustomCpuTemplate, GuestConfigError};
use crate::logger::{error, info, warn, LoggerConfig, *};
use crate::mmds::data_store::{self, Mmds};
use crate::observer::utils::{ObserverMemoryRegionDescriptor, TargetMemoryDescriptor, TargetMemoryRegionDescriptor};
use crate::persist::{CreateSnapshotError, RestoreFromSnapshotError, VmInfo};
use crate::resources::VmmConfig;
use crate::version_map::VERSION_MAP;
use crate::vmm_config::balloon::{
    BalloonConfigError, BalloonDeviceConfig, BalloonStats, BalloonUpdateConfig,
    BalloonUpdateStatsConfig,
};
use crate::vmm_config::boot_source::{BootSourceConfig, BootSourceConfigError};
use crate::vmm_config::drive::{BlockDeviceConfig, BlockDeviceUpdateConfig, DriveError};
use crate::vmm_config::entropy::{EntropyDeviceConfig, EntropyDeviceError};
use crate::vmm_config::instance_info::InstanceInfo;
use crate::vmm_config::machine_config::{MachineConfig, MachineConfigUpdate, ObserverLaunchPolicy, VmConfigError};
use crate::vmm_config::metrics::{MetricsConfig, MetricsConfigError};
use crate::vmm_config::mmds::{MmdsConfig, MmdsConfigError};
use crate::vmm_config::net::{
    NetworkInterfaceConfig, NetworkInterfaceError, NetworkInterfaceUpdateConfig,
};
use crate::vmm_config::observer::{ObsTransporterConfigFromAPI, TransporterDeviceConfigError};
use crate::vmm_config::observer_target::ObsTargetConfigFromAPI;
use crate::vmm_config::snapshot::{CreateSnapshotParams, LoadSnapshotParams, SnapshotType};
use crate::vmm_config::vsock::{VsockConfigError, VsockDeviceConfig};
use crate::vmm_config::{self, RateLimiterUpdate};
use crate::{EventManager, FcExitCode, VMObserver};

/// This enum represents the public interface of the VMM. Each action contains various
/// bits of information (ids, paths, etc.).
#[derive(Debug, PartialEq, Eq)]
pub enum VmmAction {
    /// Configure the boot source of the microVM using as input the `ConfigureBootSource`. This
    /// action can only be called before the microVM has booted.
    ConfigureBootSource(BootSourceConfig),
    /// Configure the boot source of the observer using as input the `ConfigureObserverBootSource`. This
    /// action can only be called before the observer has booted.
    ConfigureObserverBootSource(BootSourceConfig),
    /// Configure the logger using as input the `LoggerConfig`. This action can only be called
    /// before the microVM has booted.
    ConfigureLogger(LoggerConfig),
    /// Configure the metrics using as input the `MetricsConfig`. This action can only be called
    /// before the microVM has booted.
    ConfigureMetrics(MetricsConfig),
    /// Create a snapshot using as input the `CreateSnapshotParams`. This action can only be called
    /// after the microVM has booted and only when the microVM is in `Paused` state.
    CreateSnapshot(CreateSnapshotParams),
    /// Get the balloon device configuration.
    GetBalloonConfig,
    /// Get the ballon device latest statistics.
    GetBalloonStats,
    /// Get complete microVM configuration in JSON format.
    GetFullVmConfig,
    /// Get MMDS contents.
    GetMMDS,
    /// Get the machine configuration of the microVM.
    GetVmMachineConfig,
    /// Get the machine configuration of the observer.
    GetObserverMachineConfig,
    /// Get microVM instance information.
    GetVmInstanceInfo,
    /// Get microVM version.
    GetVmmVersion,
    /// Flush the metrics. This action can only be called after the logger has been configured.
    FlushMetrics,
    /// Add a new block device or update one that already exists using the `BlockDeviceConfig` as
    /// input. This action can only be called before the microVM has booted.
    InsertBlockDevice(BlockDeviceConfig),
    /// Add a new block device or update one that already exists using the `BlockDeviceConfig` as
    /// input. This action can only be called before the observer has booted.
    InsertObserverBlockDevice(BlockDeviceConfig),
    /// Add a new transporter device for the observer. This is about creating a device for 
    /// it to be used as a transporter to handle observer's requests
    InsertObsTransporterDevice(ObsTransporterConfigFromAPI),
    /// Add a new network interface config or update one that already exists using the
    /// `NetworkInterfaceConfig` as input. This action can only be called before the microVM has
    /// booted.
    InsertNetworkDevice(NetworkInterfaceConfig),
    /// Load the microVM state using as input the `LoadSnapshotParams`. This action can only be
    /// called before the microVM has booted. If this action is successful, the loaded microVM will
    /// be in `Paused` state. Should change this state to `Resumed` for the microVM to run.
    LoadSnapshot(LoadSnapshotParams),
    /// Partial update of the MMDS contents.
    PatchMMDS(Value),
    /// Pause the guest, by pausing the microVM VCPUs.
    Pause,
    /// Repopulate the MMDS contents.
    PutMMDS(Value),
    /// Configure the guest vCPU features.
    PutCpuConfiguration(CustomCpuTemplate),
    /// Configure the observer vCPU features
    PutObserverCpuConfiguration(CustomCpuTemplate),
    /// Resume the guest, by resuming the microVM VCPUs.
    Resume,
    /// Set the balloon device or update the one that already exists using the
    /// `BalloonDeviceConfig` as input. This action can only be called before the microVM
    /// has booted.
    SetBalloonDevice(BalloonDeviceConfig),
    /// Set the MMDS configuration.
    SetMmdsConfiguration(MmdsConfig),
    /// Set the vsock device or update the one that already exists using the
    /// `VsockDeviceConfig` as input. This action can only be called before the microVM has
    /// booted.
    SetVsockDevice(VsockDeviceConfig),
    /// Set the entropy device using `EntropyDeviceConfig` as input. This action can only be called
    /// before the microVM has booted.
    SetEntropyDevice(EntropyDeviceConfig),
    /// Launch the microVM. This action can only be called before the microVM has booted.
    StartMicroVm,
    /// Send CTRL+ALT+DEL to the microVM, using the i8042 keyboard function. If an AT-keyboard
    /// driver is listening on the guest end, this can be used to shut down the microVM gracefully.
    #[cfg(target_arch = "x86_64")]
    SendCtrlAltDel,
    /// Update the balloon size, after microVM start.
    UpdateBalloon(BalloonUpdateConfig),
    /// Update the balloon statistics polling interval, after microVM start.
    UpdateBalloonStatistics(BalloonUpdateStatsConfig),
    /// Update existing block device properties such as `path_on_host` or `rate_limiter`.
    UpdateBlockDevice(BlockDeviceUpdateConfig),
    /// Update existing block device properties such as `path_on_host` or `rate_limiter`.
    UpdateObserverBlockDevice(BlockDeviceUpdateConfig),
    /// Update a network interface, after microVM start. Currently, the only updatable properties
    /// are the RX and TX rate limiters.
    UpdateNetworkInterface(NetworkInterfaceUpdateConfig),
    /// Update the microVM configuration (memory & vcpu) using `VmUpdateConfig` as input. This
    /// action can only be called before the microVM has booted.
    UpdateVmConfiguration(MachineConfigUpdate),
    /// Update the observer configuration (memory & vcpu) using `VmUpdateConfig` as input. This
    /// action can only be called before the observer has booted.
    UpdateObserverConfiguration(MachineConfigUpdate),
}

/// Wrapper for all errors associated with VMM actions.
#[derive(Debug, thiserror::Error, displaydoc::Display, derive_more::From)]
pub enum VmmActionError {
    /// {0}
    BalloonConfig(BalloonConfigError),
    /// {0}
    BootSource(BootSourceConfigError),
    /// {0}
    CreateSnapshot(CreateSnapshotError),
    /// {0}
    ObsTransporterError(TransporterDeviceConfigError),
    /// {0}
    ConfigureCpu(GuestConfigError),
    /// {0}
    DriveConfig(DriveError),
    /// {0}
    EntropyDevice(EntropyDeviceError),
    /// Internal Vmm error: {0}
    InternalVmm(VmmError),
    /// Load microVM snapshot error: {0}
    LoadSnapshot(LoadSnapshotError),
    /// {0}
    Logger(crate::logger::LoggerUpdateError),
    /// {0}
    MachineConfig(VmConfigError),
    /// {0}
    Metrics(MetricsConfigError),
    #[from(ignore)]
    /// {0}
    Mmds(data_store::Error),
    /// {0}
    MmdsConfig(MmdsConfigError),
    #[from(ignore)]
    /// {0}
    MmdsLimitExceeded(data_store::Error),
    /// {0}
    NetworkConfig(NetworkInterfaceError),
    /// The requested operation is not supported: {0}
    NotSupported(String),
    /// The requested operation is not supported after starting the microVM.
    OperationNotSupportedPostBoot,
    /// The requested operation is not supported before starting the microVM.
    OperationNotSupportedPreBoot,
    /// {0}
    StartMicrovm(StartMicrovmError),
    /// {0}
    VsockConfig(VsockConfigError),
}

/// The enum represents the response sent by the VMM in case of success. The response is either
/// empty, when no data needs to be sent, or an internal VMM structure.
#[allow(clippy::large_enum_variant)]
#[derive(Debug, PartialEq, Eq)]
pub enum VmmData {
    /// The balloon device configuration.
    BalloonConfig(BalloonDeviceConfig),
    /// The latest balloon device statistics.
    BalloonStats(BalloonStats),
    /// No data is sent on the channel.
    Empty,
    /// The complete microVM configuration in JSON format.
    FullVmConfig(VmmConfig),
    /// The microVM configuration represented by `VmConfig`.
    MachineConfiguration(MachineConfig),
    /// The observer configuration represented by `VmConfig`.
    ObserverMachineConfiguration(MachineConfig),
    /// Mmds contents.
    MmdsValue(serde_json::Value),
    /// The microVM instance information.
    InstanceInformation(InstanceInfo),
    /// The microVM version.
    VmmVersion(String),
}

/// Trait used for deduplicating the MMDS request handling across the two ApiControllers.
/// The methods get a mutable reference to self because the methods should initialise the data
/// store with the defaults if it's not already initialised.
trait MmdsRequestHandler {
    fn mmds(&mut self) -> MutexGuard<'_, Mmds>;

    fn get_mmds(&mut self) -> Result<VmmData, VmmActionError> {
        Ok(VmmData::MmdsValue(self.mmds().data_store_value()))
    }

    fn patch_mmds(&mut self, value: serde_json::Value) -> Result<VmmData, VmmActionError> {
        self.mmds()
            .patch_data(value)
            .map(|()| VmmData::Empty)
            .map_err(|err| match err {
                data_store::Error::DataStoreLimitExceeded => {
                    VmmActionError::MmdsLimitExceeded(data_store::Error::DataStoreLimitExceeded)
                }
                _ => VmmActionError::Mmds(err),
            })
    }

    fn put_mmds(&mut self, value: serde_json::Value) -> Result<VmmData, VmmActionError> {
        self.mmds()
            .put_data(value)
            .map(|()| VmmData::Empty)
            .map_err(|err| match err {
                data_store::Error::DataStoreLimitExceeded => {
                    VmmActionError::MmdsLimitExceeded(data_store::Error::DataStoreLimitExceeded)
                }
                _ => VmmActionError::Mmds(err),
            })
    }
}

//TODO consider modifying it if needed for the observer. maybe for resources for the libOS
/// Enables pre-boot setup and instantiation of a Firecracker VMM.
pub struct PrebootApiController<'a> {
    seccomp_filters: &'a BpfThreadMap,
    instance_info: InstanceInfo,
    //pub vm_resources: &'a mut VmResources,
    ///VM resources arc mutex shared between the observer and the target
    pub vm_resources: VmResources,
    ///EventManager for the target/Observer. In fact the event manager for the involved VM
    pub event_manager: &'a mut EventManager,
    ///Option for the sender of the target memory descriptor
    pub to_vmm_req : Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
    ///Option for the receiver of the target memory descriptor
    pub from_vmm : Option<Arc<Mutex<Receiver<Box<dyn Any + Send + Sync>>>>>,
    ///Sending requests to the API from observer probes
    pub obs_probe_to_api:Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
    ///Field that is not used
    pub observer_event_manager: Option<&'a mut EventManager>,
    built_observer: Option<Arc<Mutex<VMObserver>>>,
    built_vmm: Option<Arc<Mutex<Vmm>>>,
    // Configuring boot specific resources will set this to true.
    // Loading from snapshot will not be allowed once this is true.
    boot_path: bool,
    // Some PrebootApiRequest errors are irrecoverable and Firecracker
    // should cleanly teardown if they occur.
    fatal_error: Option<FcExitCode>,
    /// Memory region descriptor for the observer.
    pub observer_mem_desc: ObserverMemoryRegionDescriptor,
    /// Memory region descriptor for the target.
    pub target_mem_desc: Arc<Mutex<TargetMemoryRegionDescriptor>>,
    /// Barrier used to synchronize the observer and target VMMs.
    pub observer_barrier: Option<Arc<Barrier>>,
    /// Barrier for post resources building.
    pub res_before_build_barrier: Option<Arc<Barrier>>,
    /// Show the console of either the Target or the Observer VM
    observer_console: bool,
}

// TODO Remove when `EventManager` implements `std::fmt::Debug`.
impl<'a> fmt::Debug for PrebootApiController<'a> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("PrebootApiController")
            .field("seccomp_filters", &self.seccomp_filters)
            .field("instance_info", &self.instance_info)
            .field("vm_resources", &self.vm_resources)
            .field("event_manager", &"?")
            //.field("observer_event_manager", &"?")
            .field("built_vmm", &self.built_vmm)
            .field("boot_path", &self.boot_path)
            .field("fatal_error", &self.fatal_error)
            .finish()
    }
}

/* impl MmdsRequestHandler for PrebootApiController<'_> {
    fn mmds(&mut self) -> MutexGuard<'_, Mmds> {
        self.vm_resources.locked_mmds_or_default()
    }
} */

/// Error type for [`PrebootApiController::load_snapshot`]
#[derive(Debug, thiserror::Error, displaydoc::Display)]
pub enum LoadSnapshotError {
    /// Loading a microVM snapshot not allowed after configuring boot-specific resources.
    LoadSnapshotNotAllowed,
    /// Failed to restore from snapshot: {0}
    RestoreFromSnapshot(#[from] RestoreFromSnapshotError),
    /// Failed to resume microVM: {0}
    ResumeMicrovm(#[from] VmmError),
}

/// Shorthand type for a request containing a boxed VmmAction.
pub type ApiRequest = Box<VmmAction>;
/// Shorthand type for a response containing a boxed Result.
pub type ApiResponse = Box<std::result::Result<VmmData, VmmActionError>>;

impl<'a> PrebootApiController<'a> {
    /// Constructor for the PrebootApiController.
    pub fn new(
        seccomp_filters: &'a BpfThreadMap,
        instance_info: InstanceInfo,
        vm_resources: Arc<Mutex<VmResources>>,
        event_manager: &'a mut EventManager,
        observer_event_manager: Option<&'a mut EventManager>,
        to_vmm_req : Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
        from_vmm : Option<Arc<Mutex<Receiver<Box<dyn Any + Send + Sync>>>>>,
        obs_probe_to_api: Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
        target_mem_desc: Arc<Mutex<TargetMemoryRegionDescriptor>>,
        res_before_build_barrier: Option<Arc<Barrier>>,
        observer_console : bool,
    ) -> Self {
        // Self {
        //     observer_mem_desc: ObserverMemoryRegionDescriptor::default(),
        //     target_mem_desc,
        //     seccomp_filters,
        //     instance_info,
        //     vm_resources,
        //     event_manager,
        //     observer_event_manager,
        //     built_vmm: None,
        //     boot_path: false,
        //     fatal_error: None,
        //     built_observer: None,
        //     to_vmm_req,
        //     from_vmm,
        //     obs_probe_to_api,
        //     observer_barrier:None,
        //     res_before_build_barrier,
        //     observer_console,
        // }
        todo!()
    }
    ///Init the VM resources that will be shared between the observer and the target
    pub fn init_vm_resources(
        metadata_json: Option<&str>,
        boot_timer_enabled: bool,
        mmds_size_limit: usize,
    )
    -> Arc<Mutex<VmResources>> {
        let mut vm_resources = VmResources::default();
        vm_resources.reboot_target = false;
        vm_resources.is_reboot = false;  
        vm_resources.reboot_target = false;    
        // Silence false clippy warning. Clippy suggests using
        // VmResources { boot_timer: boot_timer_enabled, ..Default::default() }; but this will
        // generate build errors because VmResources contains private fields.
        #[allow(clippy::field_reassign_with_default)]
        {
            vm_resources.mmds_size_limit = mmds_size_limit;
            vm_resources.boot_timer = boot_timer_enabled;
        }

        // Init the data store from file, if present.
        if let Some(data) = metadata_json {
            vm_resources
                .locked_mmds_or_default()
                .put_data(
                    serde_json::from_str(data)
                        .expect("MMDS error: metadata provided not valid json"),
                )
                .map_err(|err| {
                    error!("Populating MMDS from file failed: {:?}", err);
                    crate::FcExitCode::GenericError
                });

            info!("Successfully added metadata to mmds from file");
        };
        Arc::new(Mutex::new(vm_resources))
    }

    ///Launching target after the observer function
    pub fn build_micro_vm_from_requests_target(
        seccomp_filters: &BpfThreadMap,
        event_manager: &mut EventManager,
        observer_event_manager: Option<&mut EventManager>,
        instance_info: InstanceInfo,
        vm_resources: Arc<Mutex<VmResources>>,
        vmm_barrier: Arc<Barrier>, 
        from_observer: Rc<Receiver<Box<dyn Any + Send + Sync>>>,
        to_observer: Sender<Box<dyn Any + Send + Sync>>,
        target_mem_desc: Arc<Mutex<TargetMemoryRegionDescriptor>>,
        res_before_build_barrier: Arc<Barrier>,
        observer_console : bool,
       // mut preboot_controller: PrebootApiController<'a>,
    ) -> Result<Arc<Mutex<Vmm>>, FcExitCode> {

        let mut preboot_controller = PrebootApiController::new(
            seccomp_filters,
            instance_info,
            vm_resources,
            event_manager,
            observer_event_manager,
            None,
            None,
            None,
            target_mem_desc,
            None,
            observer_console,
        );
        preboot_controller.start_target_vm(vmm_barrier, res_before_build_barrier, from_observer, to_observer);
        if let Some(exit_code) = preboot_controller.fatal_error {
            return Err(exit_code);
        }
        // Safe to unwrap.
        let vmm = preboot_controller.built_vmm.unwrap();
        Ok(vmm)
    }
    /// Default implementation for the function that builds and starts a microVM.
    /// 
    /// Returns a populated `VmResources` object and a running `Vmm` object.
    #[allow(clippy::too_many_arguments)]
    pub fn build_micro_vm_from_requests_observer(
        seccomp_filters: &BpfThreadMap,
        event_manager: &mut EventManager,
        observer_event_manager: Option<&mut EventManager>,
        instance_info: InstanceInfo,
        vm_resources: Arc<Mutex<VmResources>>,
        from_api: &std::sync::mpsc::Receiver<ApiRequest>,
        to_api: &std::sync::mpsc::Sender<ApiResponse>,
        api_event_fd: &utils::eventfd::EventFd,
        to_vmm : Sender<Box<dyn Any + Send + Sync>>,
        from_vmm : Receiver<Box<dyn Any + Send + Sync>>,
        observer_to_api: Sender<Box<dyn Any + Send + Sync>>,
        target_mem_desc: Arc<Mutex<TargetMemoryRegionDescriptor>>,
        observer_barrier: Option<Arc<Barrier>>,
        res_before_build_barrier: Option<Arc<Barrier>>,
        observer_console : bool,
       // mut controller: PrebootApiController<'a>,
    ) -> Result<Arc<Mutex<VMObserver>>, FcExitCode> {

        let to_vmm_req = Arc::new(Mutex::new(to_vmm));
        let from_vmm_req = Arc::new(Mutex::new(from_vmm));
        let obs_probe_to_api = Arc::new(Mutex::new(observer_to_api));
        let mut controller = PrebootApiController::new(
            seccomp_filters,
            instance_info,
            vm_resources,
            event_manager,
            observer_event_manager,
            Some(to_vmm_req),
            Some(from_vmm_req),
            Some(obs_probe_to_api),
            target_mem_desc,
            res_before_build_barrier,
            observer_console,
        );
        controller.observer_barrier = observer_barrier;
        // Configure and start microVM through successive API calls.
        // Iterate through API calls to configure microVm.
        // The loop breaks when a microVM is successfully started, and a running Vmm is built.
        while controller.built_observer.is_none() {
            // Get request
            let req = from_api
                .recv()
                .expect("The channel's sending half was disconnected. Cannot receive data.");

            // Also consume the API event along with the message. It is safe to unwrap()
            // because this event_fd is blocking.
            api_event_fd
                .read()
                .expect("VMM: Failed to read the API event_fd");
            //TODO # build everything and start_micro_vm
            // Process the request.
            let res = controller.handle_preboot_request_observer(*req);

            // Send back the response.
            to_api.send(Box::new(res)).expect("one-shot channel closed");

            // If any fatal errors were encountered, break the loop.
            if let Some(exit_code) = controller.fatal_error {
                return Err(exit_code);
            }
        }

        // Safe to unwrap because previous loop cannot end on None.
        let observer = controller.built_observer.unwrap();
        //let vmm = controller.built_vmm.unwrap();
        Ok((observer ))
    }
    

    /// Handles the incoming preboot request and provides a response for it.
    /// Returns a built/running `Vmm` after handling a successful `StartMicroVm` request.
    pub fn handle_preboot_request_observer(
        &mut self,
        request: VmmAction,
    ) -> Result<VmmData, VmmActionError> {
        use self::VmmAction::*;

        match request {
            // Supported operations allowed pre-boot.
            ConfigureBootSource(config) => self.set_boot_source(config),
            ConfigureLogger(logger_cfg) => crate::logger::LOGGER
                .update(logger_cfg)
                .map(|()| VmmData::Empty)
                .map_err(VmmActionError::Logger),
            ConfigureMetrics(metrics_cfg) => vmm_config::metrics::init_metrics(metrics_cfg)
                .map(|()| VmmData::Empty)
                .map_err(VmmActionError::Metrics),
            GetBalloonConfig => self.balloon_config(),
            GetFullVmConfig => {
                warn!(
                    "If the VM was restored from snapshot, boot-source, machine-config.smt, and \
                     machine-config.cpu_template will all be empty."
                );
                Ok(VmmData::FullVmConfig((&self.vm_resources).into()))
            }
            //GetMMDS => self.get_mmds(),
            GetVmMachineConfig => Ok(VmmData::MachineConfiguration(MachineConfig::from(
                &self.vm_resources.vm_config,
            ))),
            GetVmInstanceInfo => Ok(VmmData::InstanceInformation(self.instance_info.clone())),
            GetVmmVersion => Ok(VmmData::VmmVersion(self.instance_info.vmm_version.clone())),
            InsertBlockDevice(config) => self.insert_block_device(config),
            InsertNetworkDevice(config) => self.insert_net_device(config),
            LoadSnapshot(config) => 
                
                // self
                // .load_snapshot(&config)
                // .map_err(VmmActionError::LoadSnapshot)
                todo!("load_snapshot with api not implemented")
                ,
            //PatchMMDS(value) => self.patch_mmds(value),
            PutCpuConfiguration(custom_cpu_template) => {
                self.set_custom_cpu_template(custom_cpu_template)
            }
            //PutMMDS(value) => self.put_mmds(value),
            SetBalloonDevice(config) => self.set_balloon_device(config),
            SetVsockDevice(config) => self.set_vsock_device(config),
            SetMmdsConfiguration(config) => self.set_mmds_config(config),
            StartMicroVm => self.start_observer_vm(),
            UpdateVmConfiguration(config) => self.update_vm_config(config),
            SetEntropyDevice(config) => self.set_entropy_device(config),
            // Operations not allowed pre-boot.
            CreateSnapshot(_)
            | FlushMetrics
            | Pause
            | Resume
            | GetBalloonStats
            | UpdateBalloon(_)
            | UpdateBalloonStatistics(_)
            | UpdateBlockDevice(_)
            | PatchMMDS(_)
            | PutMMDS(_)
            | GetMMDS
            | UpdateNetworkInterface(_) => Err(VmmActionError::OperationNotSupportedPreBoot),
            #[cfg(target_arch = "x86_64")]
            SendCtrlAltDel => Err(VmmActionError::OperationNotSupportedPreBoot),
            ConfigureObserverBootSource(config) => self.set_boot_source_observer(config),
            GetObserverMachineConfig => 
            
/*             Ok(VmmData::ObserverMachineConfiguration(MachineConfig::from(
                &self.vm_resources.observer_config,
            ))) */
            todo!(),
            InsertObserverBlockDevice(config) => self.insert_block_device_observer(config),
            PutObserverCpuConfiguration(custom_cpu_template) => {
                self.set_custom_cpu_template_observer(custom_cpu_template)
            }
            UpdateObserverBlockDevice(_) => Err(VmmActionError::OperationNotSupportedPreBoot),
            UpdateObserverConfiguration(config) => self.update_vm_config_observer(config),
            InsertObsTransporterDevice(config) => self.insert_observer_transporter(config),
        }
    }
    

    /// Handles the incoming preboot request and provides a response for it.
    /// Returns a built/running `Vmm` after handling a successful `StartMicroVm` request.
    pub fn handle_preboot_request(
        &mut self,
        request: VmmAction,
    ) -> Result<VmmData, VmmActionError> {
        use self::VmmAction::*;

        match request {
            // Supported operations allowed pre-boot.
            ConfigureBootSource(config) => self.set_boot_source(config),
            ConfigureLogger(logger_cfg) => crate::logger::LOGGER
                .update(logger_cfg)
                .map(|()| VmmData::Empty)
                .map_err(VmmActionError::Logger),
            ConfigureMetrics(metrics_cfg) => vmm_config::metrics::init_metrics(metrics_cfg)
                .map(|()| VmmData::Empty)
                .map_err(VmmActionError::Metrics),
            GetBalloonConfig => self.balloon_config(),
            GetFullVmConfig => {
                warn!(
                    "If the VM was restored from snapshot, boot-source, machine-config.smt, and \
                     machine-config.cpu_template will all be empty."
                );
                Ok(VmmData::FullVmConfig((&self.vm_resources).into()))
                //Ok(VmmData::FullVmConfig((&*self.vm_resources).into()))
            }
            //GetMMDS => self.get_mmds(),
            GetVmMachineConfig => Ok(VmmData::MachineConfiguration(MachineConfig::from(
                &self.vm_resources.vm_config,
            ))),
            GetVmInstanceInfo => Ok(VmmData::InstanceInformation(self.instance_info.clone())),
            GetVmmVersion => Ok(VmmData::VmmVersion(self.instance_info.vmm_version.clone())),
            InsertBlockDevice(config) => self.insert_block_device(config),
            InsertNetworkDevice(config) => self.insert_net_device(config),
            LoadSnapshot(config) => 
            // self
            //     .load_snapshot(&config)
            //     .map_err(VmmActionError::LoadSnapshot)
                todo!()
                ,
            //PatchMMDS(value) => self.patch_mmds(value),
            PutCpuConfiguration(custom_cpu_template) => {
                self.set_custom_cpu_template(custom_cpu_template)
            }
            //PutMMDS(value) => self.put_mmds(value),
            SetBalloonDevice(config) => self.set_balloon_device(config),
            SetVsockDevice(config) => self.set_vsock_device(config),
            SetMmdsConfiguration(config) => self.set_mmds_config(config),
            StartMicroVm => self.start_microvm(),
            UpdateVmConfiguration(config) => self.update_vm_config(config),
            SetEntropyDevice(config) => self.set_entropy_device(config),
            // Operations not allowed pre-boot.
            CreateSnapshot(_)
            | FlushMetrics
            | Pause
            | Resume
            | GetBalloonStats
            | UpdateBalloon(_)
            | UpdateBalloonStatistics(_)
            | UpdateBlockDevice(_)
            | PatchMMDS(_)
            | PutMMDS(_)
            | GetMMDS
            | UpdateNetworkInterface(_) => Err(VmmActionError::OperationNotSupportedPreBoot),
            #[cfg(target_arch = "x86_64")]
            SendCtrlAltDel => Err(VmmActionError::OperationNotSupportedPreBoot),
            ConfigureObserverBootSource(config) => self.set_boot_source_observer(config),
            GetObserverMachineConfig =>
            
            //  Ok(VmmData::ObserverMachineConfiguration(MachineConfig::from(
            //     &self.vm_resources.observer_config,
            // )))
            todo!()
            ,
            InsertObserverBlockDevice(config) => self.insert_block_device_observer(config),
            PutObserverCpuConfiguration(custom_cpu_template) => {
                self.set_custom_cpu_template_observer(custom_cpu_template)
            }
            UpdateObserverBlockDevice(_) => Err(VmmActionError::OperationNotSupportedPreBoot),
            UpdateObserverConfiguration(config) => self.update_vm_config_observer(config),
            InsertObsTransporterDevice(config) => self.insert_observer_transporter(config),
        }
    }

    fn balloon_config(&mut self) -> Result<VmmData, VmmActionError> {
        self.vm_resources
            .balloon
            .get_config()
            .map(VmmData::BalloonConfig)
            .map_err(VmmActionError::BalloonConfig)
    }

    fn insert_block_device(&mut self, cfg: BlockDeviceConfig) -> Result<VmmData, VmmActionError> {
        self.boot_path = true;
        {
            self.vm_resources
                .block_config_backup.push(cfg.clone());
        }
        self.vm_resources
            .set_block_device(cfg)
            .map(|()| VmmData::Empty)
            .map_err(VmmActionError::DriveConfig)
    }

    //insert_block_device for observer
    fn insert_block_device_observer(&mut self, cfg: BlockDeviceConfig) -> Result<VmmData, VmmActionError> {
        // self.boot_path = true;
        // self.vm_resources
        //     .set_block_device_observer(cfg)
        //     .map(|()| VmmData::Empty)
        //     .map_err(VmmActionError::DriveConfig)
        todo!()
    }

    fn insert_observer_transporter(&mut self, cfg : ObsTransporterConfigFromAPI) ->  Result<VmmData, VmmActionError> {
        self.boot_path = true;
        let cfg2 = ObsTargetConfigFromAPI {
            reserved: cfg.reserved,
        };
        //TODO add observer to the target too.
        // self.vm_resources.set_observer_target(cfg2)
        // .map(|()| VmmData::Empty);
        // self.vm_resources.set_observer_transporter(cfg)
        // .map(|()| VmmData::Empty )
        // .map_err(VmmActionError::ObsTransporterError)
        todo!()
    }

    fn insert_net_device(
        &mut self,
        cfg: NetworkInterfaceConfig,
    ) -> Result<VmmData, VmmActionError> {
        self.boot_path = true;
        self.vm_resources
            .build_net_device(cfg)
            .map(|()| VmmData::Empty)
            .map_err(VmmActionError::NetworkConfig)
    }

    fn set_balloon_device(&mut self, cfg: BalloonDeviceConfig) -> Result<VmmData, VmmActionError> {
        self.boot_path = true;
        self.vm_resources
            .set_balloon_device(cfg)
            .map(|()| VmmData::Empty)
            .map_err(VmmActionError::BalloonConfig)
    }

    fn set_boot_source(&mut self, cfg: BootSourceConfig) -> Result<VmmData, VmmActionError> {
        println!("Setting boot source");
        self.boot_path = true;
        self.vm_resources
            .build_boot_source(cfg)
            .map(|()| VmmData::Empty)
            .map_err(VmmActionError::BootSource)
    }
    //set_boot_source for the observer
    fn set_boot_source_observer(&mut self, cfg: BootSourceConfig) -> Result<VmmData, VmmActionError> {
        // self.boot_path = true;
        // self.vm_resources
        //     .build_boot_source_observer(cfg)
        //     .map(|()| VmmData::Empty)
        //     .map_err(VmmActionError::BootSource)
        todo!()
    }

    fn set_mmds_config(&mut self, cfg: MmdsConfig) -> Result<VmmData, VmmActionError> {
        self.boot_path = true;
        self.vm_resources
            .set_mmds_config(cfg, &self.instance_info.id)
            .map(|()| VmmData::Empty)
            .map_err(VmmActionError::MmdsConfig)
    }

    fn update_vm_config(&mut self, cfg: MachineConfigUpdate) -> Result<VmmData, VmmActionError> {
        self.boot_path = true;
        self.vm_resources
            .update_vm_config(&cfg)
            .map(|()| VmmData::Empty)
            .map_err(VmmActionError::MachineConfig)
    }
    fn update_vm_config_observer(&mut self, cfg: MachineConfigUpdate) -> Result<VmmData, VmmActionError> {
        self.boot_path = true;
        self.vm_resources
            .update_vm_config_observer(&cfg)
            .map(|()| VmmData::Empty)
            .map_err(VmmActionError::MachineConfig)
    }
    fn set_custom_cpu_template(
        &mut self,
        cpu_template: CustomCpuTemplate,
    ) -> Result<VmmData, VmmActionError> {
        self.vm_resources.set_custom_cpu_template(cpu_template);
        Ok(VmmData::Empty)
    }

    fn set_custom_cpu_template_observer(
        &mut self,
        cpu_template: CustomCpuTemplate,
    ) -> Result<VmmData, VmmActionError> {
        // self.vm_resources.set_custom_cpu_template_observer(cpu_template);
        // Ok(VmmData::Empty)
        todo!()
    }

    fn set_vsock_device(&mut self, cfg: VsockDeviceConfig) -> Result<VmmData, VmmActionError> {
        self.boot_path = true;
        self.vm_resources
            .set_vsock_device(cfg)
            .map(|()| VmmData::Empty)
            .map_err(VmmActionError::VsockConfig)
    }

    fn set_entropy_device(&mut self, cfg: EntropyDeviceConfig) -> Result<VmmData, VmmActionError> {
        self.boot_path = true;
        self.vm_resources.build_entropy_device(cfg)?;
        Ok(VmmData::Empty)
    }

    // On success, this command will end the pre-boot stage and this controller
    // will be replaced by a runtime controller.
    fn start_microvm(&mut self) -> Result<VmmData, VmmActionError> {
        Err(VmmActionError::StartMicrovm(StartMicrovmError::ExpectedObserver))
        /* build_and_boot_microvm(
            &self.instance_info,
            self.vm_resources.clone(),
            self.event_manager,
            self.observer_event_manager.unwrap(),
            self.seccomp_filters,
        )
        .map(|vmm| {
            self.built_vmm = Some(vmm);
            VmmData::Empty
        })
        .map_err(VmmActionError::StartMicrovm) */
    }
 // On success, this command will end the pre-boot stage and this controller
    // will be replaced by a runtime controller.
    fn start_observer_vm(&mut self) -> Result<VmmData, VmmActionError> {
        let new_to_vmm = self.to_vmm_req.take();
        let new_from_vmm = self.from_vmm.take();
        let new_observer_to_api = self.obs_probe_to_api.take();

        //VM resources have been already initialized in the PrebootApiController::new so we can do the mmap now

         //Mapping the target and observer memory
         let guard_size: u64 = 4096;
         let observer_mem_size: u64 = todo!(); // self.vm_resources.observer_config.mem_size_mib as u64;
         let target_mem_size: u64 = self.vm_resources.vm_config.mem_size_mib as u64;
         let total_mapping_size = (3 * guard_size) + (observer_mem_size + target_mem_size) * 1024 * 1024; // 3 guards + observer + target memory sizes in bytes
         //let total_mapping_size_mib = total_mapping_size / (1024 * 1024);
         println!(
             "Observer memory size: {} Bytes",
             observer_mem_size * (1024 * 1024)
         );
            println!(
                "Target memory size: {} Bytes",
                target_mem_size * (1024 * 1024)
            );
         println!(
             "Total mapping size: {} Bytes ({} MiB)",
             total_mapping_size,
             total_mapping_size / (1024 * 1024)
         );
         let mut memmap = map_memory_region(total_mapping_size as usize)
             .expect("Failed to map memory region for observer and target");
         let observer_region = ObserverMemoryRegionDescriptor {
             start: memmap as u64 + guard_size,
             size: observer_mem_size * (1024 * 1024),
             flags: libc::MAP_NORESERVE | libc::MAP_PRIVATE,
         }; 

         let target_region = TargetMemoryRegionDescriptor {
             start: memmap as u64 + guard_size + observer_mem_size * (1024 * 1024) + guard_size,
             size: target_mem_size * (1024 * 1024),
             flags: libc::MAP_NORESERVE | libc::MAP_PRIVATE,
         };
          // Print the regions for debugging
         println!(
             "Observer Region: Start = {:#x}, Size = {} bytes",
             observer_region.start, observer_region.size
         );
         println!(
             "Target Region: Start = {:#x}, Size = {} bytes",
             target_region.start, target_region.size
         ); 

         self.target_mem_desc.lock().unwrap().start = target_region.start;
         self.target_mem_desc.lock().unwrap().size = target_region.size;
         self.target_mem_desc.lock().unwrap().flags = target_region.flags;
         self.res_before_build_barrier.take().unwrap().wait();
         let obs_launch_policy = todo!();//self.vm_resources.observer_config.observer_launch_policy;

         match obs_launch_policy {
            ObserverLaunchPolicy::ObserverAfterTarget => {
                // Wait for the target to be built
                 println!("Observer waiting for target to be built blibli");
                
                println!("Observer waiting for target to be built blabla");
                self.observer_barrier.take().unwrap().wait();
                 println!("Observer waiting for target to be built bloblo");
            }
            ObserverLaunchPolicy::ObserverWithTarget => {
                // Wait for the target to be built
                //self.observer_barrier.take().unwrap().wait();
            }
            ObserverLaunchPolicy::ObserverBeforeTarget => {
                // We still need to wait for the resources to be fully built for both
                //self.res_before_build_barrier.take().unwrap().wait();
            }
         }

    /*     if ObserverLaunchPolicy::ObserverAfterTarget == launch_policy {
             //wait for the target to be built
             target_launch_policy_barrier.wait();
        }
 */

         todo!("build_and_boot_observer_vm")
        // build_and_boot_observer_vm(
        //     &self.instance_info,
        //     self.vm_resources,
        //     self.event_manager,
        //     self.seccomp_filters,
        //     new_to_vmm,
        //     new_from_vmm,
        //     new_observer_to_api,
        //     observer_region,
        //     target_region,
        //     self.observer_console,
        // )
        // .map(|observer| {
        //     self.built_observer = Some(observer);
        //     VmmData::Empty
        // })
        // .map_err(VmmActionError::StartMicrovm)
    }

    fn start_target_vm(&mut self, vmm_barrier: Arc<Barrier>, res_before_build_barrier: Arc<Barrier>, from_observer: Rc<Receiver<Box<dyn Any + Send + Sync>>>, to_observer: Sender<Box<dyn Any + Send + Sync>>) -> Result<VmmData, VmmActionError> {
        return todo!("start_target_vm api migration");
/*         build_and_boot_target_vm(
            &self.instance_info,
            self.vm_resources.clone(),
            self.event_manager,
            self.seccomp_filters,
            vmm_barrier,
            from_observer,
            to_observer,
            self.target_mem_desc.clone(),
            res_before_build_barrier,
            self.observer_console,
        )
        .map(|vmm| {
            self.built_vmm = Some(vmm);
            VmmData::Empty
        })
        .map_err(|err| {
            println!("Error starting target VM {}", err);
            VmmActionError::StartMicrovm(err)
        })
    }
    // On success, this command will end the pre-boot stage and this controller
    // will be replaced by a runtime controller.
    fn load_snapshot(
        &mut self,
        load_params: &LoadSnapshotParams,
    ) -> Result<VmmData, LoadSnapshotError> {
        log_dev_preview_warning("Virtual machine snapshots", Option::None);

        let load_start_us = utils::time::get_time_us(utils::time::ClockType::Monotonic);

        if self.boot_path {
            let err = LoadSnapshotError::LoadSnapshotNotAllowed;
            info!("{}", err);
            return Err(err);
        }

        if load_params.enable_diff_snapshots {
            self.vm_resources.set_track_dirty_pages(true);
        }

        // Restore VM from snapshot
        let vmm = restore_from_snapshot(
            &self.instance_info,
            self.event_manager,
            //self.observer_event_manager,
            self.seccomp_filters,
            load_params,
            VERSION_MAP.clone(),
            self.vm_resources.clone(),
            self.observer_console,
        )
        .map_err(|err| {
            // If restore fails, we consider the process is too dirty to recover.
            self.fatal_error = Some(FcExitCode::BadConfiguration);
            err
        })?;
        // Resume VM
        if load_params.resume_vm {
            vmm.lock()
                .expect("Poisoned lock")
                .resume_vm()
                .map_err(|err| {
                    // If resume fails, we consider the process is too dirty to recover.
                    self.fatal_error = Some(FcExitCode::BadConfiguration);
                    err
                })?;
        }
        // Set the VM
        self.built_vmm = Some(vmm);

        log_dev_preview_warning(
            "Virtual machine snapshots",
            Some(format!(
                "'load snapshot' VMM action took {} us.",
                update_metric_with_elapsed_time(
                    &METRICS.latencies_us.vmm_load_snapshot,
                    load_start_us
                )
            )),
        );

        Ok(VmmData::Empty) */
    }
}

/// Enables RPC interaction with a running Firecracker VMM.
#[derive(Debug)]
pub struct RuntimeApiController {
    vmm: Arc<Mutex<Vmm>>,
    vm_resources: Arc<Mutex<VmResources>>,
}

/* impl MmdsRequestHandler for RuntimeApiController {
    fn mmds(&mut self) -> MutexGuard<'_, Mmds> {
        self.vm_resources.locked_mmds_or_default()
    }
} */

impl RuntimeApiController {
    /// Handles the incoming runtime `VmmAction` request and provides a response for it.
    pub fn handle_request(&mut self, request: VmmAction) -> Result<VmmData, VmmActionError> {
        use self::VmmAction::*;
        match request {
            // Supported operations allowed post-boot.
            CreateSnapshot(snapshot_create_cfg) => self.create_snapshot(&snapshot_create_cfg),
            FlushMetrics => self.flush_metrics(),
            GetBalloonConfig => self
                .vmm
                .lock()
                .expect("Poisoned lock")
                .balloon_config()
                .map(|state| VmmData::BalloonConfig(BalloonDeviceConfig::from(state)))
                .map_err(|err| VmmActionError::BalloonConfig(BalloonConfigError::from(err))),
            GetBalloonStats => self
                .vmm
                .lock()
                .expect("Poisoned lock")
                .latest_balloon_stats()
                .map(VmmData::BalloonStats)
                .map_err(|err| VmmActionError::BalloonConfig(BalloonConfigError::from(err))),
            GetFullVmConfig => todo!()
            // Ok(VmmData::FullVmConfig((&self.vm_resources).into()))
            ,
            //GetMMDS => self.get_mmds(),
            GetVmMachineConfig =>todo!()
            //  Ok(VmmData::MachineConfiguration(MachineConfig::from(
                // &self.vm_resources.vm_config,
            // )))
            ,
            GetVmInstanceInfo => Ok(VmmData::InstanceInformation(
                self.vmm.lock().expect("Poisoned lock").instance_info(),
            )),
            GetVmmVersion => Ok(VmmData::VmmVersion(
                self.vmm.lock().expect("Poisoned lock").version(),
            )),
            //PatchMMDS(value) => self.patch_mmds(value),
            Pause => self.pause(),
            //PutMMDS(value) => self.put_mmds(value),
            Resume => self.resume(),
            #[cfg(target_arch = "x86_64")]
            SendCtrlAltDel => self.send_ctrl_alt_del(),
            UpdateBalloon(balloon_update) => self
                .vmm
                .lock()
                .expect("Poisoned lock")
                .update_balloon_config(balloon_update.amount_mib)
                .map(|_| VmmData::Empty)
                .map_err(|err| VmmActionError::BalloonConfig(BalloonConfigError::from(err))),
            UpdateBalloonStatistics(balloon_stats_update) => self
                .vmm
                .lock()
                .expect("Poisoned lock")
                .update_balloon_stats_config(balloon_stats_update.stats_polling_interval_s)
                .map(|_| VmmData::Empty)
                .map_err(|err| VmmActionError::BalloonConfig(BalloonConfigError::from(err))),
            UpdateBlockDevice(new_cfg) => self.update_block_device(new_cfg),
            UpdateNetworkInterface(netif_update) => self.update_net_rate_limiters(netif_update),
            GetObserverMachineConfig => todo!()
            
            //  Ok(VmmData::ObserverMachineConfiguration(MachineConfig::from(
                // &self.vm_resources.observer_config,
            // )))
            ,
            UpdateObserverBlockDevice(new_cfg) => self.update_block_device_observer(new_cfg),
            // Operations not allowed post-boot.
            ConfigureBootSource(_)
            | ConfigureLogger(_)
            | ConfigureMetrics(_)
            | InsertBlockDevice(_)
            | InsertNetworkDevice(_)
            | LoadSnapshot(_)
            | PutCpuConfiguration(_)
            | SetBalloonDevice(_)
            | SetVsockDevice(_)
            | SetMmdsConfiguration(_)
            | SetEntropyDevice(_)
            | GetMMDS
            | StartMicroVm
            | ConfigureObserverBootSource(_)
            | InsertObserverBlockDevice(_)
            | PutObserverCpuConfiguration(_)
            | UpdateObserverConfiguration(_)
            | InsertObsTransporterDevice(_)
            | PatchMMDS(_)
            | PutMMDS(_)
            | UpdateVmConfiguration(_) => Err(VmmActionError::OperationNotSupportedPostBoot),
            
            
            
        }
    }

    /// Creates a new `RuntimeApiController`.
    pub fn new(vm_resources: Arc<Mutex<VmResources>>, vmm: Arc<Mutex<Vmm>>) -> Self {
        Self { vmm, vm_resources }
    }

    /// Pauses the microVM by pausing the vCPUs.
    pub fn pause(&mut self) -> Result<VmmData, VmmActionError> {
        let pause_start_us = utils::time::get_time_us(utils::time::ClockType::Monotonic);

        self.vmm.lock().expect("Poisoned lock").pause_vm()?;

        let elapsed_time_us =
            update_metric_with_elapsed_time(&METRICS.latencies_us.vmm_pause_vm, pause_start_us);
        info!("'pause vm' VMM action took {} us.", elapsed_time_us);

        Ok(VmmData::Empty)
    }

    /// Resumes the microVM by resuming the vCPUs.
    pub fn resume(&mut self) -> Result<VmmData, VmmActionError> {
        let resume_start_us = utils::time::get_time_us(utils::time::ClockType::Monotonic);

        self.vmm.lock().expect("Poisoned lock").resume_vm()?;

        let elapsed_time_us =
            update_metric_with_elapsed_time(&METRICS.latencies_us.vmm_resume_vm, resume_start_us);
        info!("'resume vm' VMM action took {} us.", elapsed_time_us);

        Ok(VmmData::Empty)
    }

    /// Write the metrics on user demand (flush). We use the word `flush` here to highlight the fact
    /// that the metrics will be written immediately.
    /// Defer to inner Vmm. We'll move to a variant where the Vmm simply exposes functionality like
    /// getting the dirty pages, and then we'll have the metrics flushing logic entirely on the
    /// outside.
    fn flush_metrics(&mut self) -> Result<VmmData, VmmActionError> {
        // FIXME: we're losing the bool saying whether metrics were actually written.
        METRICS
            .write()
            .map(|_| VmmData::Empty)
            .map_err(super::VmmError::Metrics)
            .map_err(VmmActionError::InternalVmm)
    }

    /// Injects CTRL+ALT+DEL keystroke combo to the inner Vmm (if present).
    #[cfg(target_arch = "x86_64")]
    fn send_ctrl_alt_del(&mut self) -> Result<VmmData, VmmActionError> {
        self.vmm
            .lock()
            .expect("Poisoned lock")
            .send_ctrl_alt_del()
            .map(|()| VmmData::Empty)
            .map_err(VmmActionError::InternalVmm)
    }

    fn create_snapshot(
        &mut self,
        create_params: &CreateSnapshotParams,
    ) -> Result<VmmData, VmmActionError> {
        log_dev_preview_warning("Virtual machine snapshots", None);

        todo!("implement this if");
        // if create_params.snapshot_type == SnapshotType::Diff
        //     &&  !self.vm_resources.track_dirty_pages()
        // {
        //     return Err(VmmActionError::NotSupported(
        //         "Diff snapshots are not allowed on uVMs with dirty page tracking disabled."
        //             .to_string(),
        //     ));
        // }

        let mut locked_vmm = self.vmm.lock().unwrap();
        let vm_info = todo!();// VmInfo::from(&self.vm_resources);
        let create_start_us = utils::time::get_time_us(utils::time::ClockType::Monotonic);

        create_snapshot(
            &mut locked_vmm,
            &vm_info,
            create_params,
            VERSION_MAP.clone(),
        )?;

        match create_params.snapshot_type {
            SnapshotType::Full => {
                let elapsed_time_us = update_metric_with_elapsed_time(
                    &METRICS.latencies_us.vmm_full_create_snapshot,
                    create_start_us,
                );
                info!(
                    "'create full snapshot' VMM action took {} us.",
                    elapsed_time_us
                );
            }
            SnapshotType::Diff => {
                let elapsed_time_us = update_metric_with_elapsed_time(
                    &METRICS.latencies_us.vmm_diff_create_snapshot,
                    create_start_us,
                );
                info!(
                    "'create diff snapshot' VMM action took {} us.",
                    elapsed_time_us
                );
            }
        }
        Ok(VmmData::Empty)
    }

    /// Updates block device properties:
    ///  - path of the host file backing the emulated block device, update the disk image on the
    ///    device and its virtio configuration
    ///  - rate limiter configuration.
    fn update_block_device(
        &mut self,
        new_cfg: BlockDeviceUpdateConfig,
    ) -> Result<VmmData, VmmActionError> {
        let mut vmm = self.vmm.lock().expect("Poisoned lock");
        if let Some(new_path) = new_cfg.path_on_host {
            vmm.update_block_device_path(&new_cfg.drive_id, new_path)
                .map(|()| VmmData::Empty)
                .map_err(DriveError::DeviceUpdate)?;
        }
        if new_cfg.rate_limiter.is_some() {
            vmm.update_block_rate_limiter(
                &new_cfg.drive_id,
                RateLimiterUpdate::from(new_cfg.rate_limiter).bandwidth,
                RateLimiterUpdate::from(new_cfg.rate_limiter).ops,
            )
            .map(|()| VmmData::Empty)
            .map_err(DriveError::DeviceUpdate)?;
        }
        Ok(VmmData::Empty)
    }

    //update_block_device_observer from update_block_device
    fn update_block_device_observer(
        &mut self,
        new_cfg: BlockDeviceUpdateConfig,
    ) -> Result<VmmData, VmmActionError> {
        let mut vmm = self.vmm.lock().expect("Poisoned lock");
        if let Some(mut obs) = vmm.vm_observer.as_ref() {
            if let Some(new_path) = new_cfg.path_on_host {
                obs.lock().expect("Poisened lock").update_block_device_path(&new_cfg.drive_id, new_path)
                    .map(|()| VmmData::Empty)
                    .map_err(DriveError::DeviceUpdate)?;
            }
            if new_cfg.rate_limiter.is_some() {
                obs.lock().expect("Poisened lock").update_block_rate_limiter(
                    &new_cfg.drive_id,
                    RateLimiterUpdate::from(new_cfg.rate_limiter).bandwidth,
                    RateLimiterUpdate::from(new_cfg.rate_limiter).ops,
                )
                .map(|()| VmmData::Empty)
                .map_err(DriveError::DeviceUpdate)?;
            }

        }
        Ok(VmmData::Empty)
    }

    /// Updates configuration for an emulated net device as described in `new_cfg`.
    fn update_net_rate_limiters(
        &mut self,
        new_cfg: NetworkInterfaceUpdateConfig,
    ) -> Result<VmmData, VmmActionError> {
        self.vmm
            .lock()
            .expect("Poisoned lock")
            .update_net_rate_limiters(
                &new_cfg.iface_id,
                RateLimiterUpdate::from(new_cfg.rx_rate_limiter).bandwidth,
                RateLimiterUpdate::from(new_cfg.rx_rate_limiter).ops,
                RateLimiterUpdate::from(new_cfg.tx_rate_limiter).bandwidth,
                RateLimiterUpdate::from(new_cfg.tx_rate_limiter).ops,
            )
            .map(|()| VmmData::Empty)
            .map_err(NetworkInterfaceError::DeviceUpdate)
            .map_err(VmmActionError::NetworkConfig)
    }
}
