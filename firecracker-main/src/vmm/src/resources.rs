// Copyright 2019 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0

use std::convert::From;
use std::ffi::{CString, NulError};
use std::io::Error;
use std::path::PathBuf;
use std::sync::{Arc, Mutex, MutexGuard};

use linux_loader::loader::Cmdline;
use serde::{Deserialize, Serialize};
use utils::net::ipv4addr::is_link_local_valid;
use utils::vm_memory::{Address, GuestAddress, map_memory_region};

use crate::arch::PAGE_SIZE;
use crate::cpu_config::templates::CustomCpuTemplate;
use crate::device_manager::persist::SharedDeviceType;
use crate::logger::info;
use crate::mmds;
use crate::mmds::data_store::{Mmds, MmdsVersion};
use crate::mmds::ns::MmdsNetworkStack;
use crate::observer::utils::TargetMemoryDescriptor;
use crate::vmm_config::balloon::*;
use crate::vmm_config::boot_source::{
    BootConfig, BootSource, BootSourceConfig, BootSourceConfigError,
};
use crate::vmm_config::observer::*;
use crate::vmm_config::drive::*;
use crate::vmm_config::entropy::*;
use crate::vmm_config::instance_info::InstanceInfo;
use crate::vmm_config::machine_config::{
    MachineConfig, MachineConfigUpdate, ObserverLaunchPolicy, VmConfig, VmConfigError
};
use crate::vmm_config::metrics::{init_metrics, MetricsConfig, MetricsConfigError};
use crate::vmm_config::mmds::{MmdsConfig, MmdsConfigError};
use crate::vmm_config::net::*;
use crate::vmm_config::vsock::*;

/// Errors encountered when configuring microVM resources.
#[derive(Debug, thiserror::Error, displaydoc::Display, derive_more::From)]
pub enum ResourcesError {
    /// Balloon device error: {0}
    BalloonDevice(BalloonConfigError),
    /// Block device error: {0}
    BlockDevice(DriveError),
    /// Observation transporter error
    ObsTransporter(TransporterDeviceConfigError),
    /// Boot source error: {0}
    BootSource(BootSourceConfigError),
    /// File operation error: {0}
    File(std::io::Error),
    /// Invalid JSON: {0}
    InvalidJson(serde_json::Error),
    /// Invalid YAML: {0}
    InvalidYaml(serde_yaml::Error),
    /// Logger error: {0}
    Logger(crate::logger::LoggerUpdateError),
    /// Metrics error: {0}
    Metrics(MetricsConfigError),
    /// MMDS error: {0}
    Mmds(mmds::data_store::Error),
    /// MMDS config error: {0}
    MmdsConfig(MmdsConfigError),
    /// Network device error: {0}
    NetDevice(NetworkInterfaceError),
    /// VM config error: {0}
    VmConfig(VmConfigError),
    /// Vsock device error: {0}
    VsockDevice(VsockConfigError),
    /// Entropy device error: {0}
    EntropyDevice(EntropyDeviceError),
    /// A allowed function contain a \0: {0} 
    FunctionWhitlist(NulError),
}

/// Used for describing a guest vm and the constelation of observer
#[derive(Debug, Default, PartialEq, Eq, Deserialize, Serialize)]
pub struct MembraneConfig {
    #[serde(flatten)] 
    guest:VmmConfig,
    observers:Vec<VmmObsConfig>,
}
// TODO the serde is not working as intended, some fields are not where they are supposed to be (ex VmmConfig.observer_launch_policy is set to default everytime)
// temp fix manually changing the value in the main
impl  MembraneConfig{
    /// deserialize json to a guest and multiple observer
    pub fn from_json(
        config_json: &str,
        instance_info: &InstanceInfo,
        mmds_size_limit: usize,
        metadata_json: Option<&str>,
    )-> Result<(VmResources,Vec<VmObsRessources>),ResourcesError>{
        let vmm_config:MembraneConfig = serde_json::from_str::<MembraneConfig>(config_json)?;

        let guest = VmResources::from_vmconfig(vmm_config.guest, instance_info, mmds_size_limit, metadata_json);
        let observers = vmm_config.observers.into_iter().map(|x| x.into_vmobsressource(instance_info, mmds_size_limit, metadata_json)).collect::<Result<_, _>>()?;

        Ok((guest?,observers))
    }
    /// do yaml
    pub fn from_yaml(
        config_yaml: &str,
        instance_info: &InstanceInfo,
        mmds_size_limit: usize,
        metadata_json: Option<&str>,
    )-> Result<(VmResources,Vec<VmObsRessources>),ResourcesError>{
        let vmm_config:MembraneConfig = serde_yaml::from_str::<MembraneConfig>(config_yaml)?;
        let guest = VmResources::from_vmconfig(vmm_config.guest, instance_info, mmds_size_limit, metadata_json);
        let observers: Vec<VmObsRessources> = vmm_config.observers.into_iter().map(|x| x.into_vmobsressource(instance_info, mmds_size_limit, metadata_json)).collect::<Result<_, _>>()?;
        Ok((guest?,observers))
    }
}

fn get_def_trans()->Vec<ObsTransporterConfigFromAPI>{
    vec![Default::default()]
}
fn get_default_memregion()->Vec<MemoryRegion>{
    vec![]
}

/// needed by serd to make a default function
fn get_true()->bool{true}

/// Observable guest memory range region passed to observer 
#[derive(Debug, Default,Deserialize,Serialize,PartialEq,Eq)]
pub struct MemoryRegion{
    /// gpa start
    pub start: usize,
    /// gpa end
    pub end: usize,
    /// does it can be writtten 
    #[serde(default="get_true")]
    pub rw: bool,
}

/// *description*: per observer enabled probe + (optional todo config)
/// 
/// #### Assumption 
/// multiple same probe with different configuration settings
///
/// #### TODO
/// make VMMProbeManager .create a vec of ProbConf
/// 
/// add context configuration option for some probe ?
/// 
#[derive(Debug, Default, PartialEq, Eq, Deserialize, Serialize)]
 pub enum ProbesConf {
    /// demo probe that does nothings
    Dummy,
    #[default] //all obs need a configuration ? right
    /// probe used for observer passing VO
    Configuration,
    /// probe for doing block access analysis
    Block,
 }
/// Role of the observer in the in the constellation
#[derive(Serialize,Debug,PartialEq, Eq,Deserialize)]
pub enum RoleObsConfig {
    /// default behavior
    Default,
    ///Client side observer
    Client,
    ///Mutualizer observer
    Server,
}

impl Default for RoleObsConfig{
    fn default() -> Self {
        Self::Default
    }
}

/// Used for configuring a vmm from one single json passed to the Firecracker process.
#[derive(Debug, Default, PartialEq, Eq, Deserialize, Serialize)]
pub struct VmmObsConfig {
    #[serde(flatten)] 
    observer:VmmConfig,
    #[serde(rename = "observer-transporter",default="get_def_trans")]
    observer_transporter: Vec<ObsTransporterConfigFromAPI>,

    /// observer view maping of the GPA
    #[serde(rename = "memory-region",default="get_default_memregion")]
    pub memory_region:Vec<MemoryRegion>,

    /// observer view maping of the GPA
    #[serde(rename = "probes-configuration",default)]
    pub probes_configuration: Option<Vec<ProbesConf>>,

    /// The launch policy of the observer.
    #[serde(rename = "observer-launch-policy",default)]
    pub observer_launch_policy: ObserverLaunchPolicy,


    /// white list fuction allowed to be used by the observer
    /// to deny all add inexisting function
    #[serde(rename = "allowed-function",default)]
    pub allowed_function: Option<Vec<String>>, //todo better ?

    /// white list fuction allowed to be used by the observer
    #[serde(rename = "allowed-symbol",default)]
    pub allowed_symbol: Option<Vec<String>>, //todo better ?

    /// if specified what dom0 role tu use
    #[serde(rename = "dom0-role",default)]
    pub dom0_role: RoleObsConfig,
    

    //todo
    //security context
    //probe context
}



impl VmmObsConfig{
    /// convert config observer en une ressource observer
    pub fn into_vmobsressource(self,instance_info: &InstanceInfo,mmds_size_limit: usize,metadata_json: Option<&str>,)-> Result<VmObsRessources, ResourcesError>{
        // do vm stuff
        let observer = VmResources::from_vmconfig(self.observer, instance_info, mmds_size_limit, metadata_json)?;

        // do observer stuff
        let mut transporter:ObserverDeviceBuilder = ObserverDeviceBuilder::new();
        for transporter_cfg in self.observer_transporter.into_iter() {
            transporter.insert(transporter_cfg)?;
        }
        
        // TODO !
        // todo!("memregion check overlap allignement max bound ");

        // TODO check probe configuration ?

        // TODO check user correctness function list
        let allowed_function: Option<Vec<CString>> = if let Some(somthing) = self.allowed_function {
            Some(somthing.into_iter().map(CString::new).collect::<Result<_, _>>()?)
        } else{
            None
        };
        //todo check symbol ? len ect

        let role = match self.dom0_role{
            RoleObsConfig::Server => ObsRole::Dom0 { ring: None, sleep:  map_memory_region(1).unwrap() as u64},
            RoleObsConfig::Client => ObsRole::Client { ring: map_memory_region(1).unwrap() as u64, sleep: None },
            RoleObsConfig::Default => ObsRole::Default,
        };

        Ok(VmObsRessources{observer,transporter,observer_launch_policy:self.observer_launch_policy,memory_region:self.memory_region,probes_policies:self.probes_configuration,allowed_function,allowed_symbol:self.allowed_symbol,role})
    }
}

/// ## Role of the observer:
/// 
/// this is used for the creation of the kvm memory slot because the creation context is only aware of argument ingest in (too much arg rn) and his own structure
/// so we need a way to store in the observer data of other vm (without refering them) for the creation
/// 
/// dom0 allocate his sleep zone used by client to know if need to manualy woke by using the probe
/// 
/// also dom0 have a copy of the allocated memory mmap of all client ring buffer used between client and dom to communicate request/answer
/// 
/// on the other side Client have the common know sleep region
#[derive(Debug,PartialEq, Eq)]
pub enum ObsRole {
    /// observer that proxy observation
    Dom0{
        /// region allouer par le client
        ring:Option<Vec<u64>>,
        /// region allouer par dom0
        sleep:u64
    },
    /// link to Dom0 that use proxy
    Client{
        /// region allouer par client
        ring:u64,
        /// region allouer par dom0 
        sleep:Option<u64>,
    },
    /// default beahavior
    Default
}

/// dom0 related error
#[derive(Debug, thiserror::Error, displaydoc::Display)]
pub enum Dom0Error {
    /// too much or too less Dom0 
    Dom0Count,
    /// only one dom is allowed (yet)
    DomUninit,
    /// sleep zone of dom0 missing
    ClientUninit,
}

impl ObsRole{
    /// generate memory region
    /// 
    /// modify the kernel command line to put needed memmap
    /// 
    /// increase skip to the number of created region
    pub fn memory_region(&self,mut start:usize,cmd:&mut Cmdline) -> Result<Option<Vec<(u64, GuestAddress, usize)>>,Dom0Error>{
        let region = match self {
            crate::resources::ObsRole::Dom0 { ring, sleep } => {
                cmd.insert("virtio_observer_transporter.dom0_role","1" ).expect("memmap incorrect key");
                let ring = ring.as_ref().ok_or(Dom0Error::DomUninit)?;
                let mut vec = vec![(*sleep,GuestAddress::new(start as u64),PAGE_SIZE)];
                for r in ring.iter(){
                    start+=PAGE_SIZE;
                    vec.push((r.clone(),GuestAddress::new(start as u64),PAGE_SIZE));
                }
                Some(vec)
        },
            crate::resources::ObsRole::Client { ring, sleep } => {
                let sleep = sleep.ok_or(Dom0Error::ClientUninit)?;
                cmd.insert("virtio_observer_transporter.dom0_role","2" ).expect("memmap incorrect key");

                Some(vec![
                    (sleep,GuestAddress::new(start as u64),PAGE_SIZE), //fist page at end sleep page
                    (*ring,GuestAddress::new((start + PAGE_SIZE) as u64),PAGE_SIZE)])// segond page at end ring page
            },
            crate::resources::ObsRole::Default =>None,
        };

        if let Some(v) = &region {
            let mut ranges = vec![];
            for (_,addr,_) in v  {
                ranges.push(format!("0x{:x}$0x{:x}",PAGE_SIZE,addr.0));
            }
            let u:Vec<&str> =  ranges.iter().map(|s|s.as_str()).collect();
            cmd.insert_multiple("memmap",&u ).expect("memmap incorrect key");//todo error handling
        }

        info!("boot command {:?}",cmd);
        info!("region: {:?}\n",region);

        Ok(region)
    }

    /// todo rewrite this function
    /// complete the optional field of all observer
    pub fn link_memory( observers: &mut Vec<VmObsRessources>) -> Result<(),Dom0Error> {

        // let mut dom0 = vec![];
        let mut dom0_sleep_zone = 0;//lololol
        let mut client_ring = vec![];

        // let a = (observers.iter()
        // .map(|obs| &obs.role)
        // .filter(|r| matches!(r,ObsRole::Dom0 { .. })).map(|o| o).count() != 1).then_some(||0).ok_or(Dom0Error::Dom0Count)?;


        //find the observer
        for observer in observers.iter().clone(){//trash
            match &observer.role {
                ObsRole::Default => {}
                ObsRole::Client { ring, sleep:_ } => {client_ring.push(ring.clone());}
                ObsRole::Dom0 { ring:_, sleep } =>{dom0_sleep_zone=sleep.clone(); }//dom0.push(observer);
            }
        }


        //link the memory
        let azerazer = Some(dom0_sleep_zone);
        for observer in observers.iter_mut(){
            match &mut observer.role {
                ObsRole::Default => {}
                ObsRole::Client { ring:_,ref mut sleep } => {*sleep = azerazer}
                ObsRole::Dom0 { ref mut ring, sleep:_ } =>{*ring= Some(client_ring.clone())}
            }
        }

        // let (dom0,client):(Vec<ObsRole>,Vec<ObsRole> ) = observers.iter().collect();
        // resources_observers.get_mut(1..).expect("need at least 2 observer").iter_mut().enumerate().for_each(|(i,vm)|vm.role=vmm::resources::ObsRole::Client { ring: store[i+1], sleep: store[0]});
        // resources_observers[0].role = vmm::resources::ObsRole::Dom0 { ring: store[1..].into(), sleep: store[0] };

        // todo!();
        Ok(())
    }
}

impl Default for ObsRole{
    fn default() -> Self {
        Self::Default
    }
}

/// used for representing observer ressource initialize
#[derive(Debug)]
pub struct VmObsRessources{
    /// observer vm ressource
    pub observer:VmResources,
    /// The observer transporter device
    pub transporter : ObserverDeviceBuilder,
    /// observer view maping of the GPA
    pub memory_region : Vec<MemoryRegion>,
    /// probes that need to be attached to the observer
    pub probes_policies: Option<Vec<ProbesConf>>,
    /// The launch policy of the observer.
    pub observer_launch_policy: ObserverLaunchPolicy,
    /// function allowed to be used by observer
    pub allowed_function: Option<Vec<CString>>,
    /// allowed exported symbol to be used by observer
    pub allowed_symbol: Option<Vec<String>>,
    /// simple observer or dom0 or dom0-client
    pub role: ObsRole,
}


impl VmObsRessources {
    /// if we need to add custom device to our observer 
    pub fn update_from_restored_device_observer(&mut self, device: SharedDeviceType) {
        match device {
            SharedDeviceType::ObserverTransporter(transporter) => {
                self.transporter.add_device(transporter);
            }
            // device that is not custom so fallback to our guest implementation
            normal_device => self.observer.update_from_restored_device(normal_device),
        }
    }

    /// create and set a transporter for the observer
    pub fn set_observer_transporter(
        &mut self,
        config: ObsTransporterConfigFromAPI
    ) -> Result<(), TransporterDeviceConfigError> {
        self.transporter.insert(config)
    }

    // create and set an observer module for the guest
    // pub fn set_observer_target(
    //     &mut self,
    //     config: ObsTargetConfigFromAPI
    // ) -> Result<(), TargetDeviceConfigError> {
    //     self.observer_target.insert(config)
    // }
}


impl <'a>From<&'a VmObsRessources> for &'a VmResources{
    fn from(resources: &'a VmObsRessources) -> Self {
        &resources.observer
    }
}

/// Used for configuring a vmm from one single json passed to the Firecracker process.
#[derive(Debug, Default, PartialEq, Eq, Deserialize, Serialize)]
pub struct VmmConfig {
    #[serde(rename = "balloon")]
    balloon_device: Option<BalloonDeviceConfig>,
    #[serde(rename = "drives")]
    block_devices: Vec<BlockDeviceConfig>,
    #[serde(rename = "boot-source")]
    boot_source: BootSourceConfig,
    #[serde(rename = "cpu-config")]
    cpu_config: Option<PathBuf>,
    #[serde(rename = "logger")]
    logger: Option<crate::logger::LoggerConfig>,
    #[serde(rename = "machine-config")]
    machine_config: Option<MachineConfig>,
    #[serde(rename = "metrics")]
    metrics: Option<MetricsConfig>,
    #[serde(rename = "mmds-config")]
    mmds_config: Option<MmdsConfig>,
    #[serde(rename = "network-interfaces", default)]
    net_devices: Vec<NetworkInterfaceConfig>,
    #[serde(rename = "vsock")]
    vsock_device: Option<VsockDeviceConfig>,
    #[serde(rename = "entropy")]
    entropy_device: Option<EntropyDeviceConfig>,
}

/// Data structure that held data needed to create a vm
/// See VmObsRessource for Observer extra ressource
/// the curent version mix Obs and Guest => for API compatibility
#[derive(Debug, Default)]
pub struct VmResources {
    /// The vCpu and memory configuration for this microVM.
    pub vm_config: VmConfig,
    /// The boot source spec (contains both config and builder) for this microVM.
    boot_source: BootSource,
    /// The block devices.
    pub block: BlockBuilder,
    /// Should we reboot the target
    pub reboot_target: bool, //?
    /// Is this a reboot
    pub is_reboot: bool,
    /// devices_config_backup backup configs for block devices
    pub block_config_backup: Vec<BlockDeviceConfig>,
    /// The entry address for the kernel in memory
    pub target_entry_addr: GuestAddress,
    /// Target memory descriptor in observer,
    pub target_memory_desc: Option<TargetMemoryDescriptor>,
    /// The vsock device.
    pub vsock: VsockBuilder,
    /// The balloon device.
    pub balloon: BalloonBuilder,
    /// The network devices builder.
    pub net_builder: NetBuilder,
    /// The entropy device builder.
    pub entropy: EntropyDeviceBuilder,
    /// The optional Mmds data store.
    // This is initialised on demand (if ever used), so that we don't allocate it unless it's
    // actually used.
    pub mmds: Option<Arc<Mutex<Mmds>>>,
    /// Data store limit for the mmds.
    pub mmds_size_limit: usize,
    /// Whether or not to load boot timer device.
    pub boot_timer: bool,
    /// This has been created from a json
    pub from_json: bool,
}

impl VmResources {
    fn from_vmconfig(vmm_config:VmmConfig,instance_info: &InstanceInfo,mmds_size_limit: usize,metadata_json: Option<&str>,)-> Result<Self, ResourcesError>{
        if let Some(logger_config) = vmm_config.logger {
            crate::logger::LOGGER.update(logger_config)?;
        }

        if let Some(metrics) = vmm_config.metrics {
            init_metrics(metrics)?;
        }

        let mut resources: Self = Self {
            mmds_size_limit,
            ..Default::default()
        };
        resources.from_json = true;

        if let Some(machine_config) = vmm_config.machine_config {
            let machine_config = MachineConfigUpdate::from(machine_config);
            resources.update_vm_config(&machine_config)?;
        }

        if let Some(cpu_config) = vmm_config.cpu_config {
            let cpu_config_json =
                std::fs::read_to_string(cpu_config).map_err(ResourcesError::File)?;
            let cpu_template = CustomCpuTemplate::try_from(cpu_config_json.as_str())?;
            resources.set_custom_cpu_template(cpu_template);
        }
        resources.build_boot_source(vmm_config.boot_source)?;

        for drive_config in vmm_config.block_devices.into_iter() {
            resources.set_block_device(drive_config)?;
        }


        for net_config in vmm_config.net_devices.into_iter() {
            resources.build_net_device(net_config)?;
        }

        if let Some(vsock_config) = vmm_config.vsock_device {
            resources.set_vsock_device(vsock_config)?;
        }

        if let Some(balloon_config) = vmm_config.balloon_device {
            resources.set_balloon_device(balloon_config)?;
        }

        

        // Init the data store from file, if present.
        if let Some(data) = metadata_json {
            resources.locked_mmds_or_default().put_data(
                serde_json::from_str(data).expect("MMDS error: metadata provided not valid json"),
            )?;
            info!("Successfully added metadata to mmds from file");
        }

        if let Some(mmds_config) = vmm_config.mmds_config {
            resources.set_mmds_config(mmds_config, &instance_info.id)?;
        }

        if let Some(entropy_device_config) = vmm_config.entropy_device {
            resources.build_entropy_device(entropy_device_config)?;
        }
        Ok(resources)

    }

    /// Configures Vmm resources as described by the `config_json` param.
    pub fn from_json(
        config_json: &str,
        instance_info: &InstanceInfo,
        mmds_size_limit: usize,
        metadata_json: Option<&str>,
    ) -> Result<Self, ResourcesError> {
        let vmm_config:VmmConfig = serde_json::from_str::<VmmConfig>(config_json)?;
        Self::from_vmconfig(vmm_config,instance_info,mmds_size_limit,metadata_json)
    }


    /// If not initialised, create the mmds data store with the default config.
    pub fn mmds_or_default(&mut self) -> &Arc<Mutex<Mmds>> {
        self.mmds
            .get_or_insert(Arc::new(Mutex::new(Mmds::default_with_limit(
                self.mmds_size_limit,
            ))))
    }

    /// If not initialised, create the mmds data store with the default config.
    pub fn locked_mmds_or_default(&mut self) -> MutexGuard<'_, Mmds> {
        let mmds = self.mmds_or_default();
        mmds.lock().expect("Poisoned lock")
    }

    /// Updates the resources from a restored device (used for configuring resources when
    /// restoring from a snapshot).
    pub fn update_from_restored_device(&mut self, device: SharedDeviceType) {
        match device {
            SharedDeviceType::Block(block) => {
                self.block.add_device(block);
            }

            SharedDeviceType::Network(network) => {
                self.net_builder.add_device(network);
            }

            SharedDeviceType::Balloon(balloon) => {
                self.balloon.set_device(balloon);
            }
            SharedDeviceType::Vsock(vsock) => {
                self.vsock.set_device(vsock);
            }
            SharedDeviceType::Entropy(entropy) => {
                self.entropy.set_device(entropy);
            }
            _ => todo!("ObserverTransporter but bug we are on guest")
        }
    }

    /// Returns whether dirty page tracking is enabled or not.
    pub fn track_dirty_pages(&self) -> bool {
        self.vm_config.track_dirty_pages
    }

    /// Configures the dirty page tracking functionality of the microVM.
    pub fn set_track_dirty_pages(&mut self, dirty_page_tracking: bool) {
        self.vm_config.track_dirty_pages = dirty_page_tracking;
    }

    /// Add a custom CPU template to the VM resources
    /// to configure vCPUs.
    pub fn set_custom_cpu_template(&mut self, cpu_template: CustomCpuTemplate) {
        self.vm_config.set_custom_cpu_template(cpu_template);
    }

    /// Updates the configuration of the microVM.
    pub fn update_vm_config(&mut self, update: &MachineConfigUpdate) -> Result<(), VmConfigError> {
        self.vm_config.update(update)?;

        // The VM cannot have a memory size smaller than the target size
        // of the balloon device, if present.
        if self.balloon.get().is_some()
            && self.vm_config.mem_size_mib
                < self
                    .balloon
                    .get_config()
                    .map_err(|_| VmConfigError::InvalidVmState)?
                    .amount_mib as usize
        {
            return Err(VmConfigError::IncompatibleBalloonSize);
        }

        Ok(())
    }

    //to delete
        ///Update configuration for the observer update_vm_config
        pub fn update_vm_config_observer(
            &mut self,
            update: &MachineConfigUpdate,
        ) -> Result<(), VmConfigError> {
            return todo!("for API => move it to VmObsRessource");
            // self.observer_config.update(update)?;

            /* // The VM cannot have a memory size smaller than the target size
            // of the balloon device, if present.
            if self.balloon.get().is_some()
                && self.observer_config.mem_size_mib
                    < self
                        .balloon
                        .get_config()
                        .map_err(|_| VmConfigError::InvalidVmState)?
                        .amount_mib as usize
            {
                return Err(VmConfigError::IncompatibleBalloonSize);
            } */
            //TODO check if needed for we don't use balloon
    
            Ok(())
        }

    // Repopulate the MmdsConfig based on information from the data store
    // and the associated net devices.
    fn mmds_config(&self) -> Option<MmdsConfig> {
        // If the data store is not initialised, we can be sure that the user did not configure
        // mmds.
        let mmds = self.mmds.as_ref()?;

        let mut mmds_config = None;
        let net_devs_with_mmds: Vec<_> = self
            .net_builder
            .iter()
            .filter(|net| net.lock().expect("Poisoned lock").mmds_ns().is_some())
            .collect();

        if !net_devs_with_mmds.is_empty() {
            let mut inner_mmds_config = MmdsConfig {
                version: mmds.lock().expect("Poisoned lock").version(),
                network_interfaces: vec![],
                ipv4_address: None,
            };

            for net_dev in net_devs_with_mmds {
                let net = net_dev.lock().unwrap();
                inner_mmds_config.network_interfaces.push(net.id().clone());
                // Only need to get one ip address, as they will all be equal.
                if inner_mmds_config.ipv4_address.is_none() {
                    // Safe to unwrap the mmds_ns as the filter() explicitly checks for
                    // its existence.
                    inner_mmds_config.ipv4_address = Some(net.mmds_ns().unwrap().ipv4_addr());
                }
            }

            mmds_config = Some(inner_mmds_config);
        }

        mmds_config
    }

    /// Gets a reference to the boot source configuration.
    pub fn boot_source_config(&self) -> &BootSourceConfig {
        &self.boot_source.config
    }
   

    /// Gets a reference to the boot source builder.
    pub fn boot_source_builder(&self) -> Option<&BootConfig> {
        self.boot_source.builder.as_ref()
    }


    /// Sets a balloon device to be attached when the VM starts.
    pub fn set_balloon_device(
        &mut self,
        config: BalloonDeviceConfig,
    ) -> Result<(), BalloonConfigError> {
        // The balloon cannot have a target size greater than the size of
        // the guest memory.
        if config.amount_mib as usize > self.vm_config.mem_size_mib {
            return Err(BalloonConfigError::TooManyPagesRequested);
        }

        self.balloon.set(config)
    }



    /// Obtains the boot source hooks (kernel fd, command line creation and validation).
    pub fn build_boot_source(
        &mut self,
        boot_source_cfg: BootSourceConfig,
    ) -> Result<(), BootSourceConfigError> {
        self.set_boot_source_config(boot_source_cfg);
        self.boot_source.builder = Some(BootConfig::new(self.boot_source_config())?);
        Ok(())
    }

    /// Set the boot source configuration (contains raw kernel config details).
    pub fn set_boot_source_config(&mut self, boot_source_cfg: BootSourceConfig) {
        self.boot_source.config = boot_source_cfg;
    }

    /// Inserts a block to be attached when the VM starts.
    // Only call this function as part of user configuration.
    // If the drive_id does not exist, a new Block Device Config is added to the list.
    pub fn set_block_device(
        &mut self,
        block_device_config: BlockDeviceConfig,
    ) -> Result<(), DriveError> {
        self.block.insert(block_device_config)
    }

    /// Builds a network device to be attached when the VM starts.
    pub fn build_net_device(
        &mut self,
        body: NetworkInterfaceConfig,
    ) -> Result<(), NetworkInterfaceError> {
        let _ = self.net_builder.build(body)?;
        Ok(())
    }

    /// Sets a vsock device to be attached when the VM starts.
    pub fn set_vsock_device(&mut self, config: VsockDeviceConfig) -> Result<(), VsockConfigError> {
        self.vsock.insert(config)
    }

    /// Builds an entropy device to be attached when the VM starts.
    pub fn build_entropy_device(
        &mut self,
        body: EntropyDeviceConfig,
    ) -> Result<(), EntropyDeviceError> {
        self.entropy.insert(body)
    }

    /// Setter for mmds config.
    pub fn set_mmds_config(
        &mut self,
        config: MmdsConfig,
        instance_id: &str,
    ) -> Result<(), MmdsConfigError> {
        self.set_mmds_network_stack_config(&config)?;
        self.set_mmds_version(config.version, instance_id)?;

        Ok(())
    }

    /// Updates MMDS version.
    pub fn set_mmds_version(
        &mut self,
        version: MmdsVersion,
        instance_id: &str,
    ) -> Result<(), MmdsConfigError> {
        let mut mmds_guard = self.locked_mmds_or_default();
        mmds_guard
            .set_version(version)
            .map_err(|err| MmdsConfigError::MmdsVersion(version, err))?;
        mmds_guard.set_aad(instance_id);

        Ok(())
    }

    // Updates MMDS Network Stack for network interfaces to allow forwarding
    // requests to MMDS (or not).
    fn set_mmds_network_stack_config(
        &mut self,
        config: &MmdsConfig,
    ) -> Result<(), MmdsConfigError> {
        // Check IPv4 address validity.
        let ipv4_addr = match config.ipv4_addr() {
            Some(ipv4_addr) if is_link_local_valid(ipv4_addr) => Ok(ipv4_addr),
            None => Ok(MmdsNetworkStack::default_ipv4_addr()),
            _ => Err(MmdsConfigError::InvalidIpv4Addr),
        }?;

        let network_interfaces = config.network_interfaces();
        // Ensure that at least one network ID is specified.
        if network_interfaces.is_empty() {
            return Err(MmdsConfigError::EmptyNetworkIfaceList);
        }

        // Ensure all interface IDs specified correspond to existing net devices.
        if !network_interfaces.iter().all(|id| {
            self.net_builder
                .iter()
                .map(|device| device.lock().expect("Poisoned lock").id().clone())
                .any(|x| &x == id)
        }) {
            return Err(MmdsConfigError::InvalidNetworkInterfaceId);
        }

        // Safe to unwrap because we've just made sure that it's initialised.
        let mmds = self.mmds_or_default().clone();

        // Create `MmdsNetworkStack` and configure the IPv4 address for
        // existing built network devices whose names are defined in the
        // network interface ID list.
        for net_device in self.net_builder.iter_mut() {
            let mut net_device_lock = net_device.lock().expect("Poisoned lock");
            if network_interfaces.contains(net_device_lock.id()) {
                net_device_lock.configure_mmds_network_stack(ipv4_addr, mmds.clone());
            } else {
                net_device_lock.disable_mmds_network_stack();
            }
        }

        Ok(())
    }
}

impl From<&VmResources> for VmmConfig {
    fn from(resources: &VmResources) -> Self {
        VmmConfig {
            balloon_device: resources.balloon.get_config().ok(),
            block_devices: resources.block.configs(),
            boot_source: resources.boot_source_config().clone(),
            cpu_config: None,
            logger: None,
            machine_config: Some(MachineConfig::from(&resources.vm_config)),
            metrics: None,
            mmds_config: resources.mmds_config(),
            net_devices: resources.net_builder.configs(),
            vsock_device: resources.vsock.config(),
            entropy_device: resources.entropy.config(),

            // block_devices_observer: resources.observer_block.configs(),
            // boot_source_observer: resources.boot_source_config_observer().clone(),
            // cpu_config_observer: None,
            // machine_config_observer: Some(MachineConfig::from(&resources.observer_config)),
            // observer_transporter: resources.observer_transporter.configs(),
        }
    }
}
impl From<&MutexGuard<'_, VmResources>> for VmmConfig {
    fn from(resources: &MutexGuard<'_, VmResources>) -> Self {
        VmmConfig {
            balloon_device: resources.balloon.get_config().ok(),
            block_devices: resources.block.configs(),
            boot_source: resources.boot_source_config().clone(),
            cpu_config: None,
            logger: None,
            machine_config: Some(MachineConfig::from(&resources.vm_config)),
            metrics: None,
            mmds_config: resources.mmds_config(),
            net_devices: resources.net_builder.configs(),
            vsock_device: resources.vsock.config(),
            entropy_device: resources.entropy.config(),


            // block_devices_observer: resources.observer_block.configs(),
            // boot_source_observer: resources.boot_source_config_observer().clone(),
            // cpu_config_observer: None,
            // machine_config_observer: Some(MachineConfig::from(&resources.observer_config)),
            // observer_transporter: resources.observer_transporter.configs(),
        }
    }
}
#[cfg(test)]
mod tests {
    use std::fs::File;
    use std::io::Write;
    use std::os::linux::fs::MetadataExt;
    use std::str::FromStr;

    use serde_json::{Map, Value};
    use utils::net::mac::MacAddr;
    use utils::tempfile::TempFile;

    use super::*;
    use crate::cpu_config::templates::{CpuTemplateType, StaticCpuTemplate};
    use crate::devices::virtio::vsock::VSOCK_DEV_ID;
    use crate::resources::VmResources;
    use crate::vmm_config::boot_source::{
        BootConfig, BootSource, BootSourceConfig, DEFAULT_KERNEL_CMDLINE,
    };
    use crate::vmm_config::drive::{BlockBuilder, BlockDeviceConfig, FileEngineType};
    use crate::vmm_config::machine_config::{MachineConfig, VmConfigError};
    use crate::vmm_config::net::{NetBuilder, NetworkInterfaceConfig};
    use crate::vmm_config::vsock::tests::default_config;
    use crate::vmm_config::RateLimiterConfig;
    use crate::HTTP_MAX_PAYLOAD_SIZE;

    fn default_net_cfg() -> NetworkInterfaceConfig {
        NetworkInterfaceConfig {
            iface_id: "net_if1".to_string(),
            // TempFile::new_with_prefix("") generates a random file name used as random net_if
            // name.
            host_dev_name: TempFile::new_with_prefix("")
                .unwrap()
                .as_path()
                .to_str()
                .unwrap()
                .to_string(),
            guest_mac: Some(MacAddr::from_str("01:23:45:67:89:0a").unwrap()),
            rx_rate_limiter: Some(RateLimiterConfig::default()),
            tx_rate_limiter: Some(RateLimiterConfig::default()),
        }
    }

    fn default_net_builder() -> NetBuilder {
        let mut net_builder = NetBuilder::new();
        net_builder.build(default_net_cfg()).unwrap();

        net_builder
    }

    fn default_obs_transporter_cfg() -> ObsTransporterConfigFromAPI {
        ObsTransporterConfigFromAPI {
            reserved:0
        }
    }

    fn default_obs_transporter_builder() -> ObserverDeviceBuilder {
        let mut builder = ObserverDeviceBuilder::new();
        let _ = builder.insert(default_obs_transporter_cfg());
        builder
    }
    
    fn default_block_cfg() -> (BlockDeviceConfig, TempFile) {
        let tmp_file = TempFile::new().unwrap();
        (
            BlockDeviceConfig {
                drive_id: "block1".to_string(),
                path_on_host: tmp_file.as_path().to_str().unwrap().to_string(),
                is_root_device: false,
                partuuid: Some("0eaa91a0-01".to_string()),
                cache_type: CacheType::Unsafe,
                is_read_only: false,
                rate_limiter: Some(RateLimiterConfig::default()),
                file_engine_type: FileEngineType::default(),
            },
            tmp_file,
        )
    }

    fn default_blocks() -> BlockBuilder {
        let mut blocks = BlockBuilder::new();
        let (cfg, _file) = default_block_cfg();
        blocks.insert(cfg).unwrap();
        blocks
    }

    fn default_boot_cfg() -> BootSource {
        let kernel_cmdline =
            linux_loader::cmdline::Cmdline::try_from(DEFAULT_KERNEL_CMDLINE, 4096).unwrap();
        let tmp_file = TempFile::new().unwrap();
        BootSource {
            config: BootSourceConfig::default(),
            builder: Some(BootConfig {
                cmdline: kernel_cmdline,
                kernel_file: File::open(tmp_file.as_path()).unwrap(),
                initrd_file: Some(File::open(tmp_file.as_path()).unwrap()),
            }),
        }
    }

    fn default_vm_resources() -> VmResources {
        VmResources {
            vm_config: VmConfig::default(),
            boot_source: default_boot_cfg(),
            block: default_blocks(),
            vsock: Default::default(),
            balloon: Default::default(),
            net_builder: default_net_builder(),
            mmds: None,
            boot_timer: false,
            mmds_size_limit: HTTP_MAX_PAYLOAD_SIZE,
            entropy: Default::default(),
            ..Default::default()//Bad?
            // observer_config: VmConfig::default(),
            // observer_boot_source: default_boot_cfg(),
            // has_observer: true,
            // observer_block: default_blocks(),
            // observer_transporter: default_obs_transporter_builder(),
        }
    }

    impl PartialEq for BootConfig {
        fn eq(&self, other: &Self) -> bool {
            self.cmdline.eq(&other.cmdline)
                && self.kernel_file.metadata().unwrap().st_ino()
                    == other.kernel_file.metadata().unwrap().st_ino()
                && self
                    .initrd_file
                    .as_ref()
                    .unwrap()
                    .metadata()
                    .unwrap()
                    .st_ino()
                    == other
                        .initrd_file
                        .as_ref()
                        .unwrap()
                        .metadata()
                        .unwrap()
                        .st_ino()
        }
    }

    #[test]
    fn test_from_json() {
        let kernel_file = TempFile::new().unwrap();
        let rootfs_file = TempFile::new().unwrap();
        let default_instance_info = InstanceInfo::default();

        // We will test different scenarios with invalid resources configuration and
        // check the expected errors. We include configuration for the kernel and rootfs
        // in every json because they are mandatory fields. If we don't configure
        // these resources, it is considered an invalid json and the test will crash.

        // Invalid JSON string must yield a `serde_json` error.
        match VmResources::from_json(r#"}"#, &default_instance_info, HTTP_MAX_PAYLOAD_SIZE, None) {
            Err(ResourcesError::InvalidJson(_)) => (),
            _ => unreachable!(),
        }

        // Valid JSON string without the configuration for kernel or rootfs
        // result in an invalid JSON error.
        match VmResources::from_json(r#"{}"#, &default_instance_info, HTTP_MAX_PAYLOAD_SIZE, None) {
            Err(ResourcesError::InvalidJson(_)) => (),
            _ => unreachable!(),
        }

        // Invalid kernel path.
        let mut json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "/invalid/path",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ]
            }}"#,
            rootfs_file.as_path().to_str().unwrap()
        );

        match VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None,
        ) {
            Err(ResourcesError::BootSource(BootSourceConfigError::InvalidKernelPath(_))) => (),
            _ => unreachable!(),
        }

        // Invalid rootfs path.
        json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "/invalid/path",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ]
            }}"#,
            kernel_file.as_path().to_str().unwrap()
        );

        match VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None,
        ) {
            Err(ResourcesError::BlockDevice(DriveError::InvalidBlockDevicePath(_))) => (),
            _ => unreachable!(),
        }

        // Invalid vCPU number.
        json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "machine-config": {{
                        "vcpu_count": 0,
                        "mem_size_mib": 1024
                    }}
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap()
        );

        match VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None,
        ) {
            Err(ResourcesError::InvalidJson(_)) => (),
            _ => unreachable!(),
        }

        // Valid config for x86 but invalid on aarch64 because smt is not available.
        json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "machine-config": {{
                        "vcpu_count": 2,
                        "mem_size_mib": 1024,
                        "smt": true
                    }}
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap()
        );

        #[cfg(target_arch = "x86_64")]
        assert!(VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None
        )
        .is_ok());
        #[cfg(target_arch = "aarch64")]
        assert!(VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None
        )
        .is_err());

        // Valid config for x86 but invalid on aarch64 since it uses cpu_template.
        json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "machine-config": {{
                        "vcpu_count": 2,
                        "mem_size_mib": 1024,
                        "cpu_template": "C3"
                    }}
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap()
        );
        #[cfg(target_arch = "x86_64")]
        assert!(VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None
        )
        .is_ok());
        #[cfg(target_arch = "aarch64")]
        assert!(VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None
        )
        .is_err());

        // Invalid memory size.
        json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "machine-config": {{
                        "vcpu_count": 2,
                        "mem_size_mib": 0
                    }}
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap()
        );

        match VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None,
        ) {
            Err(ResourcesError::VmConfig(VmConfigError::InvalidMemorySize)) => (),
            _ => unreachable!(),
        }

        // Invalid path for logger pipe.
        json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "logger": {{
	                    "log_path": "/invalid/path"
                    }}
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap()
        );

        match VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None,
        ) {
            Err(ResourcesError::Logger(crate::logger::LoggerUpdateError(_))) => (),
            _ => unreachable!(),
        }

        // Invalid path for metrics pipe.
        json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "metrics": {{
	                    "metrics_path": "/invalid/path"
                    }}
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap()
        );

        match VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None,
        ) {
            Err(ResourcesError::Metrics(MetricsConfigError::InitializationFailure { .. })) => (),
            _ => unreachable!(),
        }

        // Reuse of a host name.
        json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "network-interfaces": [
                        {{
                            "iface_id": "netif1",
                            "host_dev_name": "hostname7"
                        }},
                        {{
                            "iface_id": "netif2",
                            "host_dev_name": "hostname7"
                        }}
                    ]
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap()
        );

        match VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None,
        ) {
            Err(ResourcesError::NetDevice(NetworkInterfaceError::CreateNetworkDevice(
                crate::devices::virtio::net::NetError::TapOpen { .. },
            ))) => (),
            _ => unreachable!(),
        }

        // Let's try now passing a valid configuration. We won't include any logger
        // or metrics configuration because these were already initialized in other
        // tests of this module and the reinitialization of them will cause crashing.
        json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "network-interfaces": [
                        {{
                            "iface_id": "netif",
                            "host_dev_name": "hostname8"
                        }}
                    ],
                    "machine-config": {{
                        "vcpu_count": 2,
                        "mem_size_mib": 1024,
                        "smt": false
                    }},
                    "mmds-config": {{
                        "version": "V2",
                        "ipv4_address": "169.254.170.2",
                        "network_interfaces": ["netif"]
                    }}
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap(),
        );
        assert!(VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None
        )
        .is_ok());

        // Test all configuration, this time trying to set default configuration
        // for version and IPv4 address.
        let kernel_file = TempFile::new().unwrap();
        json = format!(
            r#"{{
                    "balloon": {{
                        "amount_mib": 0,
                        "deflate_on_oom": false,
                        "stats_polling_interval_s": 0
                    }},
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "network-interfaces": [
                        {{
                            "iface_id": "netif",
                            "host_dev_name": "hostname9"
                        }}
                    ],
                    "machine-config": {{
                        "vcpu_count": 2,
                        "mem_size_mib": 1024,
                        "smt": false
                    }},
                    "mmds-config": {{
                        "network_interfaces": ["netif"],
                        "ipv4_address": "169.254.1.1"
                    }}
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap(),
        );
        let resources = VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            1200,
            Some(r#"{"key": "value"}"#),
        )
        .unwrap();
        let mut map = Map::new();
        map.insert("key".to_string(), Value::String("value".to_string()));
        assert_eq!(
            resources.mmds.unwrap().lock().unwrap().data_store_value(),
            Value::Object(map)
        );
    }

    #[test]
    fn test_cpu_config_from_invalid_json() {
        // Invalid cpu config file path.
        // `VmResources::from_json()` should fail with `Error::File`.
        let kernel_file = TempFile::new().unwrap();
        let rootfs_file = TempFile::new().unwrap();
        let default_instance_info = InstanceInfo::default();

        let json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "cpu-config": "/invalid/path",
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ]
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap(),
        );

        match VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None,
        ) {
            Err(ResourcesError::File(_)) => (),
            _ => unreachable!(),
        }
    }

    #[test]
    fn test_cpu_config_from_valid_json() {
        // Valid cpu config file path.
        // `VmResources::from_json()` should succeed and it should have a custom CPU template.
        let kernel_file = TempFile::new().unwrap();
        let rootfs_file = TempFile::new().unwrap();
        let default_instance_info = InstanceInfo::default();
        let cpu_config_file = TempFile::new().unwrap();
        cpu_config_file
            .as_file()
            .write_all("{}".as_bytes())
            .unwrap();

        let json = format!(
            r#"{{
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "cpu-config": "{}",
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ]
            }}"#,
            kernel_file.as_path().to_str().unwrap(),
            cpu_config_file.as_path().to_str().unwrap(),
            rootfs_file.as_path().to_str().unwrap(),
        );

        let vm_resources = VmResources::from_json(
            json.as_str(),
            &default_instance_info,
            HTTP_MAX_PAYLOAD_SIZE,
            None,
        )
        .unwrap();
        assert_eq!(
            vm_resources.vm_config.cpu_template,
            Some(CpuTemplateType::Custom(CustomCpuTemplate::default()))
        );
    }

    #[test]
    fn test_cast_to_vmm_config() {
        // No mmds config.
        {
            let kernel_file = TempFile::new().unwrap();
            let rootfs_file = TempFile::new().unwrap();
            let json = format!(
                r#"{{
                    "balloon": {{
                        "amount_mib": 0,
                        "deflate_on_oom": false,
                        "stats_polling_interval_s": 0
                    }},
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "network-interfaces": [
                        {{
                            "iface_id": "netif1",
                            "host_dev_name": "hostname9"
                        }},
                        {{
                            "iface_id": "netif2",
                            "host_dev_name": "hostname10"
                        }}
                    ],
                    "machine-config": {{
                        "vcpu_count": 2,
                        "mem_size_mib": 1024,
                        "smt": false
                    }},
                    "entropy": {{}}
            }}"#,
                kernel_file.as_path().to_str().unwrap(),
                rootfs_file.as_path().to_str().unwrap(),
            );

            {
                let resources = VmResources::from_json(
                    json.as_str(),
                    &InstanceInfo::default(),
                    HTTP_MAX_PAYLOAD_SIZE,
                    None,
                )
                .unwrap();

                let initial_vmm_config = serde_json::from_str::<VmmConfig>(&json).unwrap();
                let vmm_config: VmmConfig = (&resources).into();
                assert_eq!(initial_vmm_config, vmm_config);
            }

            {
                // In this case the mmds data store will be initialised but the config still None.
                let resources = VmResources::from_json(
                    json.as_str(),
                    &InstanceInfo::default(),
                    HTTP_MAX_PAYLOAD_SIZE,
                    Some(r#"{"key": "value"}"#),
                )
                .unwrap();

                let initial_vmm_config = serde_json::from_str::<VmmConfig>(&json).unwrap();
                let vmm_config: VmmConfig = (&resources).into();
                assert_eq!(initial_vmm_config, vmm_config);
            }
        }

        // Single interface for MMDS.
        {
            let kernel_file = TempFile::new().unwrap();
            let rootfs_file = TempFile::new().unwrap();
            let json = format!(
                r#"{{
                    "balloon": {{
                        "amount_mib": 0,
                        "deflate_on_oom": false,
                        "stats_polling_interval_s": 0
                    }},
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "network-interfaces": [
                        {{
                            "iface_id": "netif1",
                            "host_dev_name": "hostname9"
                        }},
                        {{
                            "iface_id": "netif2",
                            "host_dev_name": "hostname10"
                        }}
                    ],
                    "machine-config": {{
                        "vcpu_count": 2,
                        "mem_size_mib": 1024,
                        "smt": false
                    }},
                    "mmds-config": {{
                        "network_interfaces": ["netif1"],
                        "ipv4_address": "169.254.1.1"
                    }}
            }}"#,
                kernel_file.as_path().to_str().unwrap(),
                rootfs_file.as_path().to_str().unwrap(),
            );
            let resources = VmResources::from_json(
                json.as_str(),
                &InstanceInfo::default(),
                HTTP_MAX_PAYLOAD_SIZE,
                None,
            )
            .unwrap();

            let initial_vmm_config = serde_json::from_str::<VmmConfig>(&json).unwrap();
            let vmm_config: VmmConfig = (&resources).into();
            assert_eq!(initial_vmm_config, vmm_config);
        }

        // Multiple interfaces configured for MMDS.
        {
            let kernel_file = TempFile::new().unwrap();
            let rootfs_file = TempFile::new().unwrap();
            let json = format!(
                r#"{{
                    "balloon": {{
                        "amount_mib": 0,
                        "deflate_on_oom": false,
                        "stats_polling_interval_s": 0
                    }},
                    "boot-source": {{
                        "kernel_image_path": "{}",
                        "boot_args": "console=ttyS0 reboot=k panic=1 pci=off"
                    }},
                    "drives": [
                        {{
                            "drive_id": "rootfs",
                            "path_on_host": "{}",
                            "is_root_device": true,
                            "is_read_only": false
                        }}
                    ],
                    "network-interfaces": [
                        {{
                            "iface_id": "netif1",
                            "host_dev_name": "hostname9"
                        }},
                        {{
                            "iface_id": "netif2",
                            "host_dev_name": "hostname10"
                        }}
                    ],
                    "machine-config": {{
                        "vcpu_count": 2,
                        "mem_size_mib": 1024,
                        "smt": false
                    }},
                    "mmds-config": {{
                        "network_interfaces": ["netif1", "netif2"],
                        "ipv4_address": "169.254.1.1"
                    }}
            }}"#,
                kernel_file.as_path().to_str().unwrap(),
                rootfs_file.as_path().to_str().unwrap(),
            );
            let resources = VmResources::from_json(
                json.as_str(),
                &InstanceInfo::default(),
                HTTP_MAX_PAYLOAD_SIZE,
                None,
            )
            .unwrap();

            let initial_vmm_config = serde_json::from_str::<VmmConfig>(&json).unwrap();
            let vmm_config: VmmConfig = (&resources).into();
            assert_eq!(initial_vmm_config, vmm_config);
        }
    }

    #[test]
    fn test_update_vm_config() {
        let mut vm_resources = default_vm_resources();
        let mut aux_vm_config = MachineConfigUpdate {
            vcpu_count: Some(32),
            mem_size_mib: Some(512),
            smt: Some(true),
            #[cfg(target_arch = "x86_64")]
            cpu_template: Some(StaticCpuTemplate::T2),
            #[cfg(target_arch = "aarch64")]
            cpu_template: Some(StaticCpuTemplate::V1N1),
            track_dirty_pages: Some(false),
        };

        assert_ne!(
            MachineConfigUpdate::from(MachineConfig::from(&vm_resources.vm_config)),
            aux_vm_config
        );
        vm_resources.update_vm_config(&aux_vm_config).unwrap();
        assert_eq!(
            MachineConfigUpdate::from(MachineConfig::from(&vm_resources.vm_config)),
            aux_vm_config
        );

        // Invalid vcpu count.
        aux_vm_config.vcpu_count = Some(0);
        assert_eq!(
            vm_resources.update_vm_config(&aux_vm_config),
            Err(VmConfigError::InvalidVcpuCount)
        );
        aux_vm_config.vcpu_count = Some(33);
        assert_eq!(
            vm_resources.update_vm_config(&aux_vm_config),
            Err(VmConfigError::InvalidVcpuCount)
        );
        aux_vm_config.vcpu_count = Some(32);

        // Invalid mem_size_mib.
        aux_vm_config.mem_size_mib = Some(0);
        assert_eq!(
            vm_resources.update_vm_config(&aux_vm_config),
            Err(VmConfigError::InvalidMemorySize)
        );

        // Incompatible mem_size_mib with balloon size.
        vm_resources.vm_config.mem_size_mib = 128;
        vm_resources
            .set_balloon_device(BalloonDeviceConfig {
                amount_mib: 100,
                deflate_on_oom: false,
                stats_polling_interval_s: 0,
            })
            .unwrap();
        aux_vm_config.mem_size_mib = Some(90);
        assert_eq!(
            vm_resources.update_vm_config(&aux_vm_config),
            Err(VmConfigError::IncompatibleBalloonSize)
        );

        // mem_size_mib compatible with balloon size.
        aux_vm_config.mem_size_mib = Some(256);
        assert!(vm_resources.update_vm_config(&aux_vm_config).is_ok());
    }

    #[test]
    fn test_set_balloon_device() {
        let mut vm_resources = default_vm_resources();
        vm_resources.balloon = BalloonBuilder::new();
        let mut new_balloon_cfg = BalloonDeviceConfig {
            amount_mib: 100,
            deflate_on_oom: false,
            stats_polling_interval_s: 0,
        };
        assert!(vm_resources.balloon.get().is_none());
        vm_resources
            .set_balloon_device(new_balloon_cfg.clone())
            .unwrap();

        let actual_balloon_cfg = vm_resources.balloon.get_config().unwrap();
        assert_eq!(actual_balloon_cfg.amount_mib, new_balloon_cfg.amount_mib);
        assert_eq!(
            actual_balloon_cfg.deflate_on_oom,
            new_balloon_cfg.deflate_on_oom
        );
        assert_eq!(
            actual_balloon_cfg.stats_polling_interval_s,
            new_balloon_cfg.stats_polling_interval_s
        );

        let mut vm_resources = default_vm_resources();
        vm_resources.balloon = BalloonBuilder::new();
        new_balloon_cfg.amount_mib = 256;
        assert!(vm_resources.set_balloon_device(new_balloon_cfg).is_err());
    }

    #[test]
    fn test_set_entropy_device() {
        let mut vm_resources = default_vm_resources();
        vm_resources.entropy = EntropyDeviceBuilder::new();
        let entropy_device_cfg = EntropyDeviceConfig::default();

        assert!(vm_resources.entropy.get().is_none());
        vm_resources
            .build_entropy_device(entropy_device_cfg.clone())
            .unwrap();

        let actual_entropy_cfg = vm_resources.entropy.config().unwrap();
        assert_eq!(actual_entropy_cfg, entropy_device_cfg);
    }

    #[test]
    fn test_boot_config() {
        let vm_resources = default_vm_resources();
        let expected_boot_cfg = vm_resources.boot_source.builder.as_ref().unwrap();
        let actual_boot_cfg = vm_resources.boot_source_builder().unwrap();

        assert!(actual_boot_cfg == expected_boot_cfg);
    }

    #[test]
    fn test_set_boot_source() {
        let tmp_file = TempFile::new().unwrap();
        let cmdline = "reboot=k panic=1 pci=off nomodule 8250.nr_uarts=0";
        let expected_boot_cfg = BootSourceConfig {
            kernel_image_path: String::from(tmp_file.as_path().to_str().unwrap()),
            initrd_path: Some(String::from(tmp_file.as_path().to_str().unwrap())),
            boot_args: Some(cmdline.to_string()),
        };

        let mut vm_resources = default_vm_resources();
        let boot_builder = vm_resources.boot_source_builder().unwrap();
        let tmp_ino = tmp_file.as_file().metadata().unwrap().st_ino();

        assert_ne!(
            boot_builder
                .cmdline
                .as_cstring()
                .unwrap()
                .as_bytes_with_nul(),
            [cmdline.as_bytes(), &[b'\0']].concat()
        );
        assert_ne!(
            boot_builder.kernel_file.metadata().unwrap().st_ino(),
            tmp_ino
        );
        assert_ne!(
            boot_builder
                .initrd_file
                .as_ref()
                .unwrap()
                .metadata()
                .unwrap()
                .st_ino(),
            tmp_ino
        );

        vm_resources.build_boot_source(expected_boot_cfg).unwrap();
        let boot_source_builder = vm_resources.boot_source_builder().unwrap();
        assert_eq!(
            boot_source_builder
                .cmdline
                .as_cstring()
                .unwrap()
                .as_bytes_with_nul(),
            [cmdline.as_bytes(), &[b'\0']].concat()
        );
        assert_eq!(
            boot_source_builder.kernel_file.metadata().unwrap().st_ino(),
            tmp_ino
        );
        assert_eq!(
            boot_source_builder
                .initrd_file
                .as_ref()
                .unwrap()
                .metadata()
                .unwrap()
                .st_ino(),
            tmp_ino
        );
    }

    #[test]
    fn test_set_block_device() {
        let mut vm_resources = default_vm_resources();
        let (mut new_block_device_cfg, _file) = default_block_cfg();
        let tmp_file = TempFile::new().unwrap();
        new_block_device_cfg.drive_id = "block2".to_string();
        new_block_device_cfg.path_on_host = tmp_file.as_path().to_str().unwrap().to_string();
        assert_eq!(vm_resources.block.list.len(), 1);
        vm_resources.set_block_device(new_block_device_cfg).unwrap();
        assert_eq!(vm_resources.block.list.len(), 2);
    }

    #[test]
    fn test_set_vsock_device() {
        let mut vm_resources = default_vm_resources();
        let mut tmp_sock_file = TempFile::new().unwrap();
        tmp_sock_file.remove().unwrap();
        let new_vsock_cfg = default_config(&tmp_sock_file);
        assert!(vm_resources.vsock.get().is_none());
        vm_resources.set_vsock_device(new_vsock_cfg).unwrap();
        let actual_vsock_cfg = vm_resources.vsock.get().unwrap();
        assert_eq!(actual_vsock_cfg.lock().unwrap().id(), VSOCK_DEV_ID);
    }

    #[test]
    fn test_set_net_device() {
        let mut vm_resources = default_vm_resources();

        // Clone the existing net config in order to obtain a new one.
        let mut new_net_device_cfg = default_net_cfg();
        new_net_device_cfg.iface_id = "new_net_if".to_string();
        new_net_device_cfg.guest_mac = Some(MacAddr::from_str("01:23:45:67:89:0c").unwrap());
        new_net_device_cfg.host_dev_name = "dummy_path2".to_string();
        assert_eq!(vm_resources.net_builder.len(), 1);

        vm_resources.build_net_device(new_net_device_cfg).unwrap();
        assert_eq!(vm_resources.net_builder.len(), 2);
    }
}
 