// Copyright 2019 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0

//! Enables pre-boot setup, instantiation and booting of a Firecracker VMM.

use std::any::Any;
#[cfg(target_arch = "x86_64")]
use std::convert::TryFrom;
use std::fmt::Debug;
use std::io::{self, BufRead, BufReader, Read, Seek, SeekFrom};
use std::rc::Rc;
use std::sync::mpsc::{Receiver, Sender};
use std::sync::{Arc, Barrier, Mutex};
use kvm_bindings::{KVM_MEM_LOG_DIRTY_PAGES};
use linux_loader::elf::Elf64_Ehdr;
use linux_loader::loader::Cmdline;
use event_manager::{MutEventSubscriber, SubscriberOps};
use libc::{Elf64_Shdr, Elf64_Sym, EFD_NONBLOCK};
use linux_loader::cmdline::Cmdline as LoaderKernelCmdline;
#[cfg(target_arch = "x86_64")]
use linux_loader::loader::elf::Elf as Loader;
#[cfg(target_arch = "aarch64")]
use linux_loader::loader::pe::PE as Loader;
use linux_loader::loader::KernelLoader;
use seccompiler::BpfThreadMap;
use snapshot::Persist;
use userfaultfd::Uffd;
use utils::eventfd::EventFd;
use utils::time::TimestampUs;
use utils::vm_memory::{ GuestAddress, GuestMemory, GuestMemoryMmap,ReadVolatile};
#[cfg(target_arch = "aarch64")]
use vm_superio::Rtc;
use vm_superio::Serial;

use crate::arch::x86_64::{ arch_observer_memory_regions, arch_target_memory_regions};
use crate::arch::InitrdConfig;
#[cfg(target_arch = "aarch64")]
use crate::construct_kvm_mpidrs;
use crate::cpu_config::templates::{
    CpuConfiguration, CustomCpuTemplate, GetCpuTemplate, GetCpuTemplateError, GuestConfigError,
    KvmCapability,
};
#[cfg(target_arch = "x86_64")]
use crate::device_manager::legacy::PortIODeviceManager;
use crate::device_manager::mmio::MMIODeviceManager;
use crate::device_manager::persist::MMIODevManagerConstructorArgs;
use crate::devices::bus_observer::FileSerialDevice;
use crate::devices::legacy::serial::SerialOut;
#[cfg(target_arch = "aarch64")]
use crate::devices::legacy::RTCDevice;
use crate::devices::legacy::{EventFdTrigger, SerialEventsWrapper, SerialWrapper};
use crate::devices::virtio::obs_target::ObsTargetDevice;
use crate::devices::virtio::obs_transporter::device::SenderObserverMutex;
use crate::devices::virtio::obs_transporter::ObsTransporterDevice;
use crate::devices::virtio::{
    Balloon, Block, Entropy, MmioTransport, Net, VirtioDevice, Vsock, VsockUnixBackend,
};
use crate::devices::BusDevice;
#[cfg(target_arch = "aarch64")]
use crate::logger;
use crate::logger::error;
use crate::observer::obs_transport::transport_controller::TransportController;
use crate::observer::controller::VMMProbeManager;
use crate::observer::utils::{ ObserverMemoryRegionDescriptor, SymbolEntry, SymbolEntryRaw, SymbolTable, SymbolTableRaw, TargetMemoryRegionDescriptor,  SHT_STRTAB, SHT_SYMTAB};
use crate::observer::vcpu_handler::utils::ObservationError;
use crate::persist::{MicrovmState, MicrovmStateError};
use crate::resources::{Dom0Error, ObsRole, ProbesConf, VmObsRessources, VmResources};
use crate::vmm_config::boot_source::BootConfig;
use crate::vmm_config::drive::BlockBuilder;
use crate::vmm_config::instance_info::{InstanceInfo, ObserverInfo};
use crate::vmm_config::machine_config::{MachineConfigUpdate, ObserverLaunchPolicy, VmConfig, VmConfigError};
use crate::vmm_config::observer::{TransporterInterface, TransporterType};
use crate::vstate::vcpu::{Vcpu, VcpuConfig};
use crate::vstate::vm::Vm;
use crate::{device_manager, EventManager, RestoreVcpusError, Vmm, VmmError, VMObserver};

/// Errors associated with starting the instance.
#[derive(Debug, thiserror::Error)]
pub enum StartMicrovmError {
    /// Unable to attach block device to Vmm.
    #[error("Unable to attach block device to Vmm: {0}")]
    AttachBlockDevice(io::Error),
    /// This error is thrown by the minimal boot loader implementation.
    #[error("System configuration error: {0:?}")]
    ConfigureSystem(crate::arch::ConfigurationError),
    /// Error using CPU template to configure vCPUs
    #[error("Failed to create guest config: {0:?}")]
    CreateGuestConfig(#[from] GuestConfigError),
    /// Internal errors are due to resource exhaustion.
    #[error("Cannot create network device. {}", format!("{:?}", .0).replace('\"', ""))]
    CreateNetDevice(crate::devices::virtio::net::NetError),
    /// Failed to create a `RateLimiter` object.
    #[error("Cannot create RateLimiter: {0}")]
    CreateRateLimiter(io::Error),
    /// Legacy devices work with Event file descriptors and the creation can fail because
    /// of resource exhaustion.
    #[cfg(target_arch = "x86_64")]
    #[error("Error creating legacy device: {0}")]
    CreateLegacyDevice(device_manager::legacy::LegacyDeviceError),
    /// Memory regions are overlapping or mmap fails.
    #[error("Invalid Memory Configuration: {}", format!("{:?}", .0).replace('\"', ""))]
    GuestMemoryMmap(utils::vm_memory::Error),
    /// Cannot load initrd due to an invalid memory configuration.
    #[error("Cannot load initrd due to an invalid memory configuration.")]
    InitrdLoad,
    /// Cannot load initrd due to an invalid image.
    #[error("Cannot load initrd due to an invalid image: {0}")]
    InitrdRead(io::Error),
    /// Internal error encountered while starting a microVM.
    #[error("Internal error while starting microVM: {0}")]
    Internal(VmmError),
    /// Failed to get CPU template.
    #[error("Failed to get CPU template: {0}")]
    GetCpuTemplate(#[from] GetCpuTemplateError),
    ///Expected Observer
    #[error("Expected Observer")]
    ExpectedObserver,
    /// The kernel command line is invalid.
    #[error("Invalid kernel command line: {0}")]
    KernelCmdline(String),
    /// Cannot load kernel due to invalid memory configuration or invalid kernel image.
    #[error(
        "Cannot load kernel due to invalid memory configuration or invalid kernel image: {}",
        format!("{}", .0).replace('\"', "")
    )]
    KernelLoader(linux_loader::loader::Error),
    /// Cannot load command line string.
    #[error("Cannot load command line string: {}", format!("{}", .0).replace('\"', ""))]
    LoadCommandline(linux_loader::loader::Error),
    /// Cannot start the VM because the kernel builder was not configured.
    #[error("Cannot start microvm without kernel configuration.")]
    MissingKernelConfig,
    /// Cannot start the VM because the size of the guest memory  was not specified.
    #[error("Cannot start microvm without guest mem_size config.")]
    MissingMemSizeConfig,
    /// The seccomp filter map is missing a key.
    #[error("No seccomp filter for thread category: {0}")]
    MissingSeccompFilters(String),
    /// The net device configuration is missing the tap device.
    #[error("The net device configuration is missing the tap device.")]
    NetDeviceNotConfigured,
    /// Cannot open the block device backing file.
    #[error("Cannot open the block device backing file: {}", format!("{:?}", .0).replace('\"', ""))]
    OpenBlockDevice(io::Error),
    /// Cannot initialize a MMIO Device or add a device to the MMIO Bus or cmdline.
    #[error(
        "Cannot initialize a MMIO Device or add a device to the MMIO Bus or cmdline: {}",
        format!("{}", .0).replace('\"', "")
    )]
    RegisterMmioDevice(device_manager::mmio::MmioError),
    /// Cannot restore microvm state.
    #[error("Cannot restore microvm state: {0}")]
    RestoreMicrovmState(MicrovmStateError),
    /// Unable to set VmResources.
    #[error("Cannot set vm resources: {0}")]
    SetVmResources(VmConfigError),
    /// Failed to create an Entropy device
    #[error("Cannot create the entropy device: {0}")]
    CreateEntropyDevice(crate::devices::virtio::rng::EntropyError),
    /// Failled to init probe device
    #[error("Cannot add a new observer probe: {0}")]
    RegisterObsProbe(ObservationError),
    /// Dom0 related error TODO
    #[error("Cannot config Dom0: {0}")]
    Dom0Init(Dom0Error),
}

/// It's convenient to automatically convert `linux_loader::cmdline::Error`s
/// to `StartMicrovmError`s.
impl std::convert::From<linux_loader::cmdline::Error> for StartMicrovmError {
    fn from(err: linux_loader::cmdline::Error) -> StartMicrovmError {
        StartMicrovmError::KernelCmdline(err.to_string())
    }
}

#[cfg_attr(target_arch = "aarch64", allow(unused))]
fn create_vmm_and_vcpus_snapshots(
    instance_info: &InstanceInfo,
    event_manager: &mut EventManager,
    guest_memory: GuestMemoryMmap,
    uffd: Option<Uffd>,
    track_dirty_pages: bool,
    vcpu_count: u8,
    kvm_capabilities: Vec<KvmCapability>,
    observer_console: bool,
) -> Result<(Vmm, Vec<Vcpu>), StartMicrovmError> {
    use self::StartMicrovmError::*;

    // Set up Kvm Vm and register memory regions.
    // Build custom CPU config if a custom template is provided.
    let mut vm = Vm::new(kvm_capabilities)
        .map_err(VmmError::Vm)
        .map_err(StartMicrovmError::Internal)?;
    vm.memory_init(&guest_memory, track_dirty_pages)
        .map_err(VmmError::Vm)
        .map_err(StartMicrovmError::Internal)?;

    let vcpus_exit_evt = EventFd::new(libc::EFD_NONBLOCK)
        .map_err(VmmError::EventFd)
        .map_err(Internal)?;

    // Instantiate the MMIO device manager.
    // 'mmio_base' address has to be an address which is protected by the kernel
    // and is architectural specific.
    let mmio_device_manager = MMIODeviceManager::new(
        crate::arch::MMIO_MEM_START,
        crate::arch::MMIO_MEM_SIZE,
        (crate::arch::IRQ_BASE, crate::arch::IRQ_MAX),
    )
    .map_err(StartMicrovmError::RegisterMmioDevice)?;

    // For x86_64 we need to create the interrupt controller before calling `KVM_CREATE_VCPUS`
    // while on aarch64 we need to do it the other way around.
    #[cfg(target_arch = "x86_64")]
    let (mut vcpus, pio_device_manager) = {
        setup_interrupt_controller(&mut vm)?;
        let vcpus = create_vcpus(&vm, vcpu_count, &vcpus_exit_evt).map_err(Internal)?;
        /* let mut vcpus = Vec::new();
        for v in vcpus_0 {
            vcpus.push(
                Arc::new(Mutex::new(v))
            );
        } */

        // Make stdout non blocking.
        set_stdout_nonblocking();

        // Serial device setup.
        let serial_device =
            setup_serial_device(event_manager, std::io::stdin(), io::stdout(), observer_console).map_err(Internal)?;

        // x86_64 uses the i8042 reset event as the Vmm exit event.
        let reset_evt = vcpus_exit_evt
            .try_clone()
            .map_err(VmmError::EventFd)
            .map_err(Internal)?;

        // create pio dev manager with legacy devices
        let pio_device_manager = {
            // TODO Remove these unwraps.
            let mut pio_dev_mgr = PortIODeviceManager::new(serial_device, reset_evt).unwrap();
            pio_dev_mgr.register_devices(vm.fd()).unwrap();
            pio_dev_mgr
        };

        (vcpus, pio_device_manager)
    };

        //let r: &mut kvm_bindings::kvm_run = vcpus[0].kvm_vcpu.fd.get_kvm_run();

    //vcpus[0].kvm_vcpu.fd.get_kvm_run();
    // On aarch64, the vCPUs need to be created (i.e call KVM_CREATE_VCPU) before setting up the
    // IRQ chip because the `KVM_CREATE_VCPU` ioctl will return error if the IRQCHIP
    // was already initialized.
    // Search for `kvm_arch_vcpu_create` in arch/arm/kvm/arm.c.
    #[cfg(target_arch = "aarch64")]
    let vcpus = {
        let vcpus = create_vcpus(&vm, vcpu_count, &vcpus_exit_evt).map_err(Internal)?;
        setup_interrupt_controller(&mut vm, vcpu_count)?;
        vcpus
    };

    let vmm = Vmm {
        events_observer: Some(std::io::stdin()),
        instance_info: instance_info.clone(),
        shutdown_exit_code: None,
        vm,
        guest_memory: Arc::new(Mutex::new(guest_memory)),
        uffd,
        vcpus_handles: Vec::new(),
        vcpus_exit_evt,
        mmio_device_manager,
        #[cfg(target_arch = "x86_64")]
        pio_device_manager,
        vm_observer: None,
    };

    Ok((vmm, vcpus))
}

#[cfg_attr(target_arch = "aarch64", allow(unused))]
fn create_vmm_and_vcpus(
    instance_info: &InstanceInfo,
    event_manager: &mut EventManager,
    guest_memory: Arc<Mutex<GuestMemoryMmap>>,
    uffd: Option<Uffd>,
    track_dirty_pages: bool,
    vcpu_count: u8,
    kvm_capabilities: Vec<KvmCapability>,
    observer_console: bool,
) -> Result<(Vmm, Vec<Vcpu>), StartMicrovmError> {
    use self::StartMicrovmError::*;

    // Set up Kvm Vm and register memory regions.
    // Build custom CPU config if a custom template is provided.
    let mut vm = Vm::new(kvm_capabilities)
        .map_err(VmmError::Vm)
        .map_err(StartMicrovmError::Internal)?;
    vm.memory_init(&*guest_memory.clone().lock().unwrap(), track_dirty_pages)
        .map_err(VmmError::Vm)
        .map_err(StartMicrovmError::Internal)?;

    let vcpus_exit_evt = EventFd::new(libc::EFD_NONBLOCK)
        .map_err(VmmError::EventFd)
        .map_err(Internal)?;

    // Instantiate the MMIO device manager.
    // 'mmio_base' address has to be an address which is protected by the kernel
    // and is architectural specific.
    let mmio_device_manager = MMIODeviceManager::new(
        crate::arch::MMIO_MEM_START,
        crate::arch::MMIO_MEM_SIZE,
        (crate::arch::IRQ_BASE, crate::arch::IRQ_MAX),
    )
    .map_err(StartMicrovmError::RegisterMmioDevice)?;

    // For x86_64 we need to create the interrupt controller before calling `KVM_CREATE_VCPUS`
    // while on aarch64 we need to do it the other way around.
    #[cfg(target_arch = "x86_64")]
    let (mut vcpus, pio_device_manager) = {
        setup_interrupt_controller(&mut vm)?;
        let vcpus = create_vcpus(&vm, vcpu_count, &vcpus_exit_evt).map_err(Internal)?;
        /* let mut vcpus = Vec::new();
        for v in vcpus_0 {
            vcpus.push(
                Arc::new(Mutex::new(v))
            );
        } */

        // Make stdout non blocking.
        set_stdout_nonblocking();

        // Serial device setup.
        let serial_device =
            setup_serial_device(event_manager, std::io::stdin(), io::stdout(), observer_console).map_err(Internal)?;

        // x86_64 uses the i8042 reset event as the Vmm exit event.
        let reset_evt = vcpus_exit_evt
            .try_clone()
            .map_err(VmmError::EventFd)
            .map_err(Internal)?;

        // create pio dev manager with legacy devices
        let pio_device_manager = {
            // TODO Remove these unwraps.
            let mut pio_dev_mgr = PortIODeviceManager::new(serial_device, reset_evt).unwrap();
            pio_dev_mgr.register_devices(vm.fd()).unwrap();
            pio_dev_mgr
        };

        (vcpus, pio_device_manager)
    };

        //let r: &mut kvm_bindings::kvm_run = vcpus[0].kvm_vcpu.fd.get_kvm_run();

    //vcpus[0].kvm_vcpu.fd.get_kvm_run();
    // On aarch64, the vCPUs need to be created (i.e call KVM_CREATE_VCPU) before setting up the
    // IRQ chip because the `KVM_CREATE_VCPU` ioctl will return error if the IRQCHIP
    // was already initialized.
    // Search for `kvm_arch_vcpu_create` in arch/arm/kvm/arm.c.
    #[cfg(target_arch = "aarch64")]
    let vcpus = {
        let vcpus = create_vcpus(&vm, vcpu_count, &vcpus_exit_evt).map_err(Internal)?;
        setup_interrupt_controller(&mut vm, vcpu_count)?;
        vcpus
    };

    let vmm = Vmm {
        events_observer: Some(std::io::stdin()),
        instance_info: instance_info.clone(),
        shutdown_exit_code: None,
        vm,
        guest_memory,
        uffd,
        vcpus_handles: Vec::new(),
        vcpus_exit_evt,
        mmio_device_manager,
        #[cfg(target_arch = "x86_64")]
        pio_device_manager,
        vm_observer: None,
    };

    Ok((vmm, vcpus))
}

///Configure the Observer for boot
#[cfg_attr(target_arch = "aarch64", allow(unused))]
pub fn configure_system_for_boot_observer(
    obs: &VMObserver,
    vcpus: &mut Vec<Vcpu>,
    vm_config: &VmConfig,
    cpu_template: &CustomCpuTemplate,
    entry_addr: GuestAddress,
    initrd: &Option<InitrdConfig>,
    boot_cmdline: &LoaderKernelCmdline,
) -> Result<(), StartMicrovmError> {
    use self::StartMicrovmError::*;

    // Construct the base CpuConfiguration to apply CPU template onto.
    #[cfg(target_arch = "x86_64")]
    let cpu_config = {
        use crate::cpu_config::x86_64::cpuid;
        let cpuid = cpuid::Cpuid::try_from(obs.vm.supported_cpuid().clone())
            .map_err(GuestConfigError::CpuidFromKvmCpuid)?;
        let msr_index_list = cpu_template.get_msr_index_list();
        let msrs = vcpus[0]
            .kvm_vcpu
            .get_msrs(&msr_index_list)
            .map_err(GuestConfigError::VcpuIoctl)?;
        CpuConfiguration { cpuid, msrs }
    };

    // Apply CPU template to the base CpuConfiguration.
    let cpu_config = CpuConfiguration::apply_template(cpu_config, cpu_template)?;

    let vcpu_config = VcpuConfig {
        vcpu_count: vm_config.vcpu_count,
        smt: vm_config.smt,
        cpu_config,
    };

    // Configure vCPUs with normalizing and setting the generated CPU configuration.
    for vcpu in vcpus.iter_mut() {
        vcpu.kvm_vcpu
            .configure(obs.observer_memory(), entry_addr, &vcpu_config)
            .map_err(VmmError::VcpuConfigure)
            .map_err(Internal)?;
        }

    #[cfg(target_arch = "x86_64")]
    {
        // Write the kernel command line to guest memory. This is x86_64 specific, since on
        // aarch64 the command line will be specified through the FDT.
        let cmdline_size = boot_cmdline
            .as_cstring()
            .map(|cmdline_cstring| cmdline_cstring.as_bytes_with_nul().len())?;

        linux_loader::loader::load_cmdline::<utils::vm_memory::GuestMemoryMmap>(
            obs.observer_memory(),
            GuestAddress(crate::arch::x86_64::layout::CMDLINE_START),
            boot_cmdline,
        )
            .map_err(LoadCommandline)?;
        crate::arch::x86_64::configure_system(
            &obs.memory,
            utils::vm_memory::GuestAddress(crate::arch::x86_64::layout::CMDLINE_START),
            cmdline_size,
            initrd,
            vcpus.len() as u8,
        )
            .map_err(ConfigureSystem)?;
        }

    Ok(())
}





/// Builds and starts a microVM based on the current Firecracker VmObsResources configuration.
///
/// The built microVM and all the created vCPUs start off in the paused state.
/// To boot the microVM and run those vCPUs, `Vmm::resume_vm()` needs to be
/// called.
pub fn build_microvm_for_boot_observer(
    instance_info: &InstanceInfo,
    vm_ressources: VmObsRessources,
    observer_event_manager: &mut EventManager,
    seccomp_filters: &BpfThreadMap,
    to_vmm_req : Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
    from_vmm_req : Option<Arc<Mutex<Receiver<Box<dyn Any + Send + Sync>>>>>,
    obs_probe_to_api : Option<Arc<Mutex<Sender<u8>>>>,
    observer_mem_desc: ObserverMemoryRegionDescriptor,
    target_mem_desc: TargetMemoryRegionDescriptor,
    block: Arc<Mutex<VmResources>>,
    observer_console: bool,
) -> Result<Arc<Mutex<VMObserver>>, StartMicrovmError> {
    use self::StartMicrovmError::*;

    // Timestamp for measuring microVM boot duration.
    let request_ts = TimestampUs::default();

    // cmd line(2 Strings) + fd of kernel
    let boot_config = vm_ressources.observer
    .boot_source_builder()
    .ok_or(MissingKernelConfig)?;
    // same? why have 2
    let boot_config_target = vm_ressources.observer
    .boot_source_builder()
    .ok_or(MissingKernelConfig)?;
    // bool
    let track_dirty_pages = vm_ressources.observer.track_dirty_pages();
    // Clone the command-line so that a failed boot doesn't pollute the original.
    let acl_mapping = vm_ressources.memory_region;
    let role = vm_ressources.role;

    #[allow(unused_mut)]
    let mut boot_cmdline = boot_config.cmdline.clone(); 

    // skip guest is bad implementation of the filtering
    // good workaround will be to generate 2 region
    let (mem_obs,mem_guest) = create_observer_memory(observer_mem_desc, target_mem_desc,role, track_dirty_pages, &mut boot_cmdline)?;

    let entry_addr = load_kernel(boot_config, &mem_obs)?;
    let initrd = load_initrd_from_config(boot_config, &mem_obs)?;
    
    let cpu_template = vm_ressources.observer.vm_config.cpu_template.get_cpu_template()?;


    let mut vm = Vm::new(cpu_template.kvm_capabilities.clone())
        .map_err(VmmError::Vm)
        .map_err(StartMicrovmError::Internal)?;

    // prepare flag for the guest kvm slot (eg for proscribing observer to write on guest mem)
    let mut flags=0;
    if track_dirty_pages {flags |= KVM_MEM_LOG_DIRTY_PAGES;}

    // init kvm slot for guest
    vm.memory_init_observer((&mem_obs,&mem_guest) , flags,acl_mapping)
        .map_err(VmmError::Vm)
        .map_err(StartMicrovmError::Internal)?;

    let vcpus_exit_evt = EventFd::new(libc::EFD_NONBLOCK)
        .map_err(VmmError::EventFd)
        .map_err(Internal)?;

    let mmio_device_manager = MMIODeviceManager::new(
        crate::arch::MMIO_MEM_START,
        crate::arch::MMIO_MEM_SIZE,
        (crate::arch::IRQ_BASE, crate::arch::IRQ_MAX),
    )
        .map_err(StartMicrovmError::RegisterMmioDevice)?;

    #[cfg(target_arch = "x86_64")]
    let (mut vcpus, pio_device_manager) = {
        use std::{fs::File, process::Stdio};

        setup_interrupt_controller(&mut vm)?;
        let vcpus = create_vcpus(&vm, vm_ressources.observer.vm_config.vcpu_count, &vcpus_exit_evt).map_err(Internal)?;

        // Make stdout non blocking.
        set_stdout_nonblocking(); //TODO remove this because it is not this stdout that is concerned
                                  //TODO fix this problem
                                  // Serial device setup.
                                  
        let io = File::create(&instance_info.id).unwrap();

        let serial_device =
            setup_serial_device_observer(observer_event_manager, io, observer_console).map_err(Internal)?;  
        let reset_evt = vcpus_exit_evt
            .try_clone()
            .map_err(VmmError::EventFd)
            .map_err(Internal)?;

        // create pio dev manager with legacy devices
        let pio_device_manager = {
            // TODO Remove these unwraps.
            let mut pio_dev_mgr = PortIODeviceManager::new(serial_device, reset_evt).unwrap();
            pio_dev_mgr.register_devices(vm.fd()).unwrap();
            pio_dev_mgr
        };

        (vcpus, pio_device_manager)
    };

    //TODO REMOVE ADDRESSES FIRST ETC
    let target_vcpus = Vec::new();
    let target_vfds = Vec::new();
    //let target_mem = Arc::new(Mutex::new(memory));
    let probe_man = Arc::new(Mutex::new(
            VMMProbeManager::new( target_vcpus, target_vfds/* , target_mem */ ).unwrap()));
    {
        //println!("[FIRECRACKER] IN BUILDER IS THE VCPU FD VALUE {}", probe_man.clone().lock().unwrap().inner.clone().lock().unwrap().target_vcpus[0].to_fd().as_raw_fd());
    }
    let transporter_controller = TransportController::new(probe_man.clone());

    // dom0 role initialisation
    
    //TODO we will modify the target attributes somewhere else
    let mut observer = VMObserver {
        events_observer: None,
        vm,
        vcpus_handles: Vec::new(),
        vcpus_exit_evt,
        mmio_device_manager,
        #[cfg(target_arch = "x86_64")]
        pio_device_manager,
        instance_info: ObserverInfo::default(),
        shutdown_exit_code: None,
        memory: mem_obs,
        observer_controller: probe_man,
        transporter_controller: Arc::new(Mutex::new(transporter_controller.unwrap())),
    };
    //attach block device
    attach_block_devices_observer(
        &mut observer,
        &mut boot_cmdline,
        vm_ressources.observer.block.list.iter(),
        observer_event_manager,
    )?;
    //println!("Here is the list of the transporters {:#?}", vm_resources.observer.observer_transporter.list);
    if vm_ressources.observer.boot_timer {
        attach_boot_timer_device_observer(&mut observer, request_ts)?;
    }

    attach_transporter_observer_with_sender(
        &mut observer,
        &mut boot_cmdline,
        vm_ressources.transporter.list[0].clone(), //TODO use the right index, the one of the observer
        None,
        observer_event_manager,

    )?;

    configure_system_for_boot_observer(
        &observer,
        &mut vcpus,
        &vm_ressources.observer.vm_config,
        &cpu_template,
        entry_addr,
        &initrd,
        &boot_cmdline,
    )?;

        // TODO: handle error correctly
/*         for (i, block) in vm_resources.observer.block.list.iter().enumerate() {
            block.lock().expect("err").
                virtio_notifier_register(move | _ | {println!("disk {i} accessed")});
        }

 */      

    // add needed probe to observer
    // do we need to assume multiple same probe ?
    {
        //borrow the lock until all probe are init
        let mut local_obs_controler = observer.observer_controller.lock().unwrap();

        for probe_policie in vm_ressources.probes_policies.unwrap_or(vec![ProbesConf::default()]){
            match probe_policie {
                crate::resources::ProbesConf::Block => local_obs_controler.add_blk_probe(&block.lock().unwrap().block,&vm_ressources.transporter.list[0]),
                crate::resources::ProbesConf::Dummy => local_obs_controler.add_dummy_probe(),
                crate::resources::ProbesConf::Configuration => local_obs_controler.add_obs_conf_probe_target_mem(to_vmm_req.clone(), 
        from_vmm_req.clone(), 
        obs_probe_to_api.clone(),
        Some(boot_config_target.kernel_file.try_clone().expect("Cannot clone kernel file")),//why some ?
        //if we insert multiple conf probe inside same 
        vm_ressources.allowed_function.clone(),//why need option and we assume that if we have multiple conf probe the list of whit is ok ?
        vm_ressources.allowed_symbol.clone()
        ),
            }.map_err(StartMicrovmError::RegisterObsProbe)?;
        }
    }

    observer.start_vcpus(
        vcpus,
        seccomp_filters
        .get("vcpu")
        .ok_or_else(|| MissingSeccompFilters("vcpu".to_string()))?
        .clone(),
    )
        .map_err(VmmError::VcpuStart)
        .map_err(Internal)?;      

    let observer = Arc::new(Mutex::new(observer));
    observer_event_manager.add_subscriber(observer.clone());

    Ok(observer)
}


/// Builds and starts a microVM based on the current Firecracker VmResources configuration.
///
/// The built microVM and all the created vCPUs start off in the paused state.
/// To boot the microVM and run those vCPUs, `Vmm::resume_vm()` needs to be
/// called.
pub fn build_microvm_for_boot_target(
    instance_info: &InstanceInfo,
    vm_resourcess: Arc<Mutex<super::resources::VmResources>>,
    event_manager: &mut EventManager,
    seccomp_filters: &BpfThreadMap,
    vmm_barrier : Arc<Barrier>,
    // _from_observer: Arc<Receiver<Box<dyn Any + Send + Sync>>>, // TODO unused??
    // to_observer: Sender<Box<dyn Any + Send + Sync>>,
    target_mem_desc: Arc<Mutex<TargetMemoryRegionDescriptor>>,
    res_before_build_barrier: Arc<Barrier>,
    observer_console: bool,
    observer_launch_policy: ObserverLaunchPolicy,
) -> Result<Arc<Mutex<Vmm>>, StartMicrovmError> {
    use self::StartMicrovmError::*;
    let mut from_json = false;
    let mut is_reboot = false;
    {
        let resources = vm_resourcess.lock().unwrap();
        is_reboot = resources.is_reboot;
        from_json = resources.from_json;
    }
    // let sharable_to_observer: Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>> = Some(Arc::new(Mutex::new(to_observer)));

    // For ObserverBeforeTarget: wait for observers to be built before starting target build
    if ! is_reboot {
        if from_json {
            match observer_launch_policy {
                ObserverLaunchPolicy::ObserverBeforeTarget => {
                    // Wait for all observers to finish building before target starts
                    vmm_barrier.wait();
                },
                _ => {}
            }
        } else {
           res_before_build_barrier.wait();
        }
    }

    let mut vm_resources = vm_resourcess.lock().unwrap();

    // Timestamp for measuring microVM boot duration.
    let request_ts = TimestampUs::default();

    let boot_config = vm_resources
        .boot_source_builder()
        .ok_or(MissingKernelConfig)?;

    let track_dirty_pages = vm_resources.track_dirty_pages();
    let target_mem_desc = target_mem_desc.lock().unwrap().clone();
    let guest_memory = create_target_memory(track_dirty_pages, target_mem_desc)?;

    let entry_addr = load_kernel(boot_config, &guest_memory)?;



    let initrd = load_initrd_from_config(boot_config, &guest_memory)?;

    // Clone the command-line so that a failed boot doesn't pollute the original.
    #[allow(unused_mut)]
    let mut boot_cmdline = boot_config.cmdline.clone();

    let cpu_template = vm_resources.vm_config.cpu_template.get_cpu_template()?;
    let memory =Arc::new(Mutex::new(guest_memory));

    // let mut kernel_file_for_observer = boot_config
    // .kernel_file
    // .try_clone()
    // .map_err(|err| {StartMicrovmError::Internal(VmmError::KernelFile(err))})?;

    // if !vm_resources.is_reboot {
    //     sharable_to_observer
    //         .as_ref()
    //         .unwrap()
    //         .lock()
    //         .unwrap()
    //         .send(Box::new(kernel_file_for_observer) as Box<dyn Any + Send + Sync>).expect("Error sending target memory region"); 

    // }

    let (mut vmm, mut vcpus) = create_vmm_and_vcpus(
        instance_info,
        event_manager,
        memory,
        None,
        track_dirty_pages,
        vm_resources.vm_config.vcpu_count,
        cpu_template.kvm_capabilities.clone(),
        observer_console,
    )?;

    // The boot timer device needs to be the first device attached in order
    // to maintain the same MMIO address referenced in the documentation
    // and tests.
    if vm_resources.boot_timer {
        attach_boot_timer_device(&mut vmm, request_ts)?;
    }

    if let Some(balloon) = vm_resources.balloon.get() {
        attach_balloon_device(&mut vmm, &mut boot_cmdline, balloon, event_manager)?;
    }
    attach_block_devices(
        &mut vmm,
        &mut boot_cmdline,
        vm_resources.block.list.iter(),
        event_manager,
    )?;
    attach_net_devices(
        &mut vmm,
        &mut boot_cmdline,
        vm_resources.net_builder.iter(),
        event_manager,
    )?;

    if let Some(unix_vsock) = vm_resources.vsock.get() {
        attach_unixsock_vsock_device(&mut vmm, &mut boot_cmdline, unix_vsock, event_manager)?;
    }

    if let Some(entropy) = vm_resources.entropy.get() {
        attach_entropy_device(&mut vmm, &mut boot_cmdline, entropy, event_manager)?;
    }

    #[cfg(target_arch = "aarch64")]
    attach_legacy_devices_aarch64(event_manager, &mut vmm, &mut boot_cmdline).map_err(Internal)?;

    configure_system_for_boot(
        &vmm,
        vcpus.as_mut(),
        &vm_resources.vm_config,
        &cpu_template,
        entry_addr,
        &initrd,
        boot_cmdline,
    )?;
    // Move vcpus to their own threads and start their state machine in the 'Paused' state.
    vmm.start_vcpus(
        vcpus,
        seccomp_filters
        .get("vcpu")
        .ok_or_else(|| MissingSeccompFilters("vcpu".to_string()))?
        .clone(),
    )
        .map_err(VmmError::VcpuStart)
        .map_err(Internal)?;

    // Load seccomp filters for the VMM thread.
    // Execution panics if filters cannot be loaded, use --no-seccomp if skipping filters
    // altogether is the desired behaviour.
    // Keep this as the last step before resuming vcpus.
    seccompiler::apply_filter(
        seccomp_filters
        .get("vmm")
        .ok_or_else(|| MissingSeccompFilters("vmm".to_string()))?,
    )
    .map_err(VmmError::SeccompFilters)
    .map_err(Internal)?;
    //vm_resources.is_reboot = false; //We set it to false because we are not rebooting anymore
    vm_resources.target_entry_addr   = entry_addr.clone();
    

    let vmm = Arc::new(Mutex::new(vmm));
    event_manager.add_subscriber(vmm.clone());
    Ok(vmm)
}


/* 
/// DEPRECIED CUZ API
/// Builds and boots a microVM based on the current Firecracker VmResources configuration.
///
/// This is the default build recipe, one could build other microVM flavors by using the
/// independent functions in this module instead of calling this recipe.
///
/// An `Arc` reference of the built `Vmm` is also plugged in the `EventManager`, while another
/// is returned.
pub fn build_and_boot_microvm(
    instance_info: &InstanceInfo,
    vm_resources: Arc<Mutex<super::resources::VmResources>>,
    event_manager: &mut EventManager,
    observer_event_manager: &mut EventManager,
    seccomp_filters: &BpfThreadMap,
    observer_console : bool,
) -> Result<Arc<Mutex<Vmm>>, StartMicrovmError> {
    let vmm = build_microvm_for_boot(instance_info, vm_resources, event_manager,observer_event_manager, seccomp_filters, observer_console)?;
    //TODO resumes the observer when the VM is resumed
    // The vcpus start off in the `Paused` state, let them run.
    let binding = vmm.clone();
    let mut locked_vmm = binding.lock().unwrap();
    locked_vmm
        .resume_vm()
        .map_err(StartMicrovmError::Internal)?; 
    locked_vmm
        .vm_observer
        .as_ref().unwrap()
        .lock()
        .unwrap()
        .resume_vm()
        .map_err(StartMicrovmError::Internal)?;
    Ok(vmm)
} */

/// Builds and boots a microVM based on the current Firecracker VmResources configuration.
///
/// This is the default build recipe, one could build other microVM flavors by using the
/// independent functions in this module instead of calling this recipe.
///
/// An `Arc` reference of the built `Vmm` is also plugged in the `EventManager`, while another
/// is returned.
pub fn build_and_boot_observer_vm(
    instance_info: &InstanceInfo,
    vm_resources: super::resources::VmObsRessources,
    observer_event_manager: &mut EventManager,
    seccomp_filters: &BpfThreadMap,
    to_vmm_req : Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
    from_vmm_req : Option<Arc<Mutex<Receiver<Box<dyn Any + Send + Sync>>>>>,
    observer_to_api : Option<Arc<Mutex<Sender<u8>>>>,
    observer_mem_desc: ObserverMemoryRegionDescriptor,
    target_mem_desc: TargetMemoryRegionDescriptor,
    observer_console: bool,
) -> Result<Arc<Mutex<VMObserver>>, StartMicrovmError> {
    let observer = build_microvm_for_boot_observer(
        instance_info,
        vm_resources,
        observer_event_manager,
        seccomp_filters,
        to_vmm_req,
        from_vmm_req,
        observer_to_api,
        observer_mem_desc,
        target_mem_desc,
        Default::default(),        //hotfix
        observer_console
        )?;
//TODO resumes the observer when the VM is resumed
   //TODO resumes the observer when the VM is resumed
    // The vcpus start off in the `Paused` state, let them run.
    let binding = observer.clone();
    let mut locked_observer = binding.lock().unwrap();
    locked_observer
        .resume_vm()
        .map_err(StartMicrovmError::Internal)?; 
    Ok(observer)
}

/// Builds and boots a microVM based on the current Firecracker VmObsResources configuration.
///
/// This is the default build recipe, one could build other microVM flavors by using the
/// independent functions in this module instead of calling this recipe.
///
/// An `Arc` reference of the built `Vmm` is also plugged in the `EventManager`, while another
/// is returned.
pub fn build_and_boot_observer_vm_from_json(
    instance_info: &InstanceInfo,
    vm_resources: super::resources::VmObsRessources,
    observer_event_manager: &mut EventManager,
    seccomp_filters: &BpfThreadMap,
    observer_transfer : Sender<Arc<Mutex<VMObserver>>>,
    to_vmm_req : Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
    from_vmm_req : Option<Arc<Mutex<Receiver<Box<dyn Any + Send + Sync>>>>>,
    observer_to_api: Option<Arc<Mutex<Sender<u8>>>>,
    observer_mem_desc: ObserverMemoryRegionDescriptor,
    target_mem_desc: TargetMemoryRegionDescriptor,
    block: Arc<Mutex<VmResources>>,
    barrier: Arc<Barrier>,
    observer_console: bool,
) -> Result<Arc<Mutex<VMObserver>>, StartMicrovmError> {
    let obs_launch_policy= vm_resources.observer_launch_policy;
    let observer = build_microvm_for_boot_observer(instance_info, vm_resources, observer_event_manager, seccomp_filters, to_vmm_req, from_vmm_req, observer_to_api,
        observer_mem_desc,
        target_mem_desc,
        block,
        observer_console
        )?;

    //TODO resumes the observer when the VM is resumed
    // The vcpus start off in the `Paused` state, let them run.
    observer_transfer.send(observer.clone()).unwrap();
    let binding = observer.clone();
    let mut locked_observer = binding.lock().unwrap();
    let mut from_json = true;   // we decided to turn on API so ?
    

    if from_json {
        match obs_launch_policy {
            ObserverLaunchPolicy::ObserverAfterTarget => {
                // Wait for the target to be built
                barrier.wait(); //It is fine to unwrap because it comes from the from_json path
            }
            ObserverLaunchPolicy::ObserverWithTarget | ObserverLaunchPolicy::ObserverBeforeTarget => {}   
        }
    }
    locked_observer
        .resume_vm()
        .map_err(StartMicrovmError::Internal)?; 
    Ok(observer)
}

/// Builds and boots a microVM based on the current Firecracker VmResources configuration.
///
/// This is the default build recipe, one could build other microVM flavors by using the
/// independent functions in this module instead of calling this recipe.
///
/// An `Arc` reference of the built `Vmm` is also plugged in the `EventManager`, while another
/// is returned.
pub fn build_and_boot_target_vm(
    instance_info: &InstanceInfo,
    vm_resources: Arc<Mutex<super::resources::VmResources>>,
    event_manager: &mut EventManager,
    seccomp_filters: &BpfThreadMap,
    vmm_barrier : Arc<Barrier>,
    // from_observer: Arc<Receiver<Box<dyn Any + Send + Sync>>>,
    // to_observer: Sender<Box<dyn Any + Send + Sync>>,
    target_mem_desc: Arc<Mutex<TargetMemoryRegionDescriptor>>,
    res_before_build_barrier: Arc<Barrier>,
    observer_console: bool,
) -> Result<Arc<Mutex<Vmm>>, StartMicrovmError> {
    let vmm = build_microvm_for_boot_target(
        instance_info,
        vm_resources, 
        event_manager, 
        seccomp_filters,
        vmm_barrier,
        // from_observer,
        // to_observer,
        target_mem_desc,
        res_before_build_barrier,
        observer_console,
        ObserverLaunchPolicy::ObserverWithTarget
    )?;
//TODO resumes the observer when the VM is resumed
    // The vcpus start off in the `Paused` state, let them run.
    let binding = vmm.clone();
    let mut locked_vmm = binding.lock().unwrap();
    locked_vmm
        .resume_vm()
        .map_err(
            StartMicrovmError::Internal
        )?; 
    Ok(vmm)
}


/// Builds and boots a microVM based on the current Firecracker VmResources configuration.
///
/// This is the default build recipe, one could build other microVM flavors by using the
/// independent functions in this module instead of calling this recipe.
///
/// An `Arc` reference of the built `Vmm` is also plugged in the `EventManager`, while another
/// is returned.
pub fn build_and_boot_target_vm_from_json(
    instance_info: &InstanceInfo,
    vm_resources: Arc<Mutex<super::resources::VmResources>>,
    event_manager: &mut EventManager,
    seccomp_filters: &BpfThreadMap,
    vmm_barrier : Arc<Barrier>,
    // from_observer: Arc<Receiver<Box<dyn Any + Send + Sync>>>,
    // to_observer: Sender<Box<dyn Any + Send + Sync>>,
    target_mem_desc: Arc<Mutex<TargetMemoryRegionDescriptor>>,
    res_before_build_barrier: Arc<Barrier>,
    observer_console: bool,
    observer_launch_policy: ObserverLaunchPolicy,

) -> Result<Arc<Mutex<Vmm>>, StartMicrovmError> {
    let vmm = build_microvm_for_boot_target(
        instance_info,
        vm_resources, 
        event_manager, 
        seccomp_filters,
        vmm_barrier,
        // from_observer,
        // to_observer,
        target_mem_desc,
        res_before_build_barrier,
        observer_console,
        observer_launch_policy

    )?;
//TODO resumes the observer when the VM is resumed
    // The vcpus start off in the `Paused` state, let them run.
    let binding = vmm.clone();
    let mut locked_vmm = binding.lock().unwrap();
    locked_vmm
        .resume_vm()
        .map_err(
            StartMicrovmError::Internal
        )?; 
    Ok(vmm)
}

/// Error type for [`build_microvm_from_snapshot`].
#[derive(Debug, thiserror::Error, displaydoc::Display)]
pub enum BuildMicrovmFromSnapshotError {
    /// Failed to create microVM and vCPUs: {0}
    CreateMicrovmAndVcpus(#[from] StartMicrovmError),
    /// Only 255 vCPU state are supported, but {0} states where given.
    TooManyVCPUs(usize),
    /// Could not access KVM: {0}
    KvmAccess(#[from] utils::errno::Error),
    /// Error configuring the TSC, frequency not present in the given snapshot.
    TscFrequencyNotPresent,
    #[cfg(target_arch = "x86_64")]
    /// Could not get TSC to check if TSC scaling was required with the snapshot: {0}
    GetTsc(#[from] crate::vstate::vcpu::GetTscError),
    #[cfg(target_arch = "x86_64")]
    /// Could not set TSC scaling within the snapshot: {0}
    SetTsc(#[from] crate::vstate::vcpu::SetTscError),
    /// Failed to restore microVM state: {0}
    RestoreState(#[from] crate::vstate::vm::RestoreStateError),
    /// Failed to update microVM configuration: {0}
    VmUpdateConfig(#[from] VmConfigError),
    /// Failed to restore MMIO device: {0}
    RestoreMmioDevice(#[from] MicrovmStateError),
    /// Failed to emulate MMIO serial: {0}
    EmulateSerialInit(#[from] crate::EmulateSerialInitError),
    /// Failed to start vCPUs as no vCPU seccomp filter found.
    MissingVcpuSeccompFilters,
    /// Failed to start vCPUs: {0}
    StartVcpus(#[from] crate::StartVcpusError),
    /// Failed to restore vCPUs: {0}
    RestoreVcpus(#[from] RestoreVcpusError),
    /// Failed to apply VMM secccomp filter as none found.
    MissingVmmSeccompFilters,
    /// Failed to apply VMM secccomp filter: {0}
    SeccompFiltersInternal(#[from] seccompiler::InstallationError),
}


/// Builds and starts a microVM based on the provided MicrovmState.
///
/// An `Arc` reference of the built `Vmm` is also plugged in the `EventManager`, while another
/// is returned.
#[allow(clippy::too_many_arguments)]
pub fn build_microvm_from_snapshot(
    instance_info: &InstanceInfo,
    event_manager: &mut EventManager,
    microvm_state: MicrovmState,
    guest_memory: GuestMemoryMmap,
    uffd: Option<Uffd>,
    track_dirty_pages: bool,
    seccomp_filters: &BpfThreadMap,
    vm_resources: Arc<Mutex<VmResources>>,
    observer_console: bool,
) -> Result<Arc<Mutex<Vmm>>, BuildMicrovmFromSnapshotError> {
    let vcpu_count = u8::try_from(microvm_state.vcpu_states.len()).map_err(|_| {
        BuildMicrovmFromSnapshotError::TooManyVCPUs(microvm_state.vcpu_states.len())
    })?;

    // Build Vmm.
    let (mut vmm, mut vcpus) = create_vmm_and_vcpus_snapshots(
        instance_info,
        event_manager,
        guest_memory.clone(),
        uffd,
        track_dirty_pages,
        vcpu_count,
        microvm_state.vm_state.kvm_cap_modifiers.clone(),
        observer_console,
    )?;

    #[cfg(target_arch = "x86_64")]
    {
        // Scale TSC to match, extract the TSC freq from the state if specified
        if let Some(state_tsc) = microvm_state.vcpu_states[0].tsc_khz {
            // Scale the TSC frequency for all VCPUs. If a TSC frequency is not specified in the
            // snapshot, by default it uses the host frequency.
            if vcpus[0].kvm_vcpu.is_tsc_scaling_required(state_tsc)? {
                for vcpu in &vcpus {
                    vcpu.kvm_vcpu.set_tsc_khz(state_tsc)?;
                }
            }
        }
    }

    // Restore vcpus kvm state.
    #[cfg(target_arch = "aarch64")]
    {
        for (vcpu, state) in vcpus.iter_mut().zip(microvm_state.vcpu_states.iter()) {
            vcpu.kvm_vcpu
                .restore_state(vmm.vm.fd(), state)
                .map_err(crate::vstate::vcpu::VcpuError::VcpuResponse)
                .map_err(RestoreVcpusError::RestoreVcpuState)
                .map_err(BuildMicrovmFromSnapshotError::RestoreVcpus)?;
            }
        let mpidrs = construct_kvm_mpidrs(&microvm_state.vcpu_states);
        // Restore kvm vm state.
        vmm.vm.restore_state(&mpidrs, &microvm_state.vm_state)?;
    }

    #[cfg(target_arch = "x86_64")]
    for (vcpu, state) in vcpus.iter_mut().zip(microvm_state.vcpu_states.iter()) {
        vcpu.kvm_vcpu
            .restore_state(state)
            .map_err(crate::vstate::vcpu::VcpuError::VcpuResponse)
            .map_err(RestoreVcpusError::RestoreVcpuState)
            .map_err(BuildMicrovmFromSnapshotError::RestoreVcpus)?;
        }

    // Restore kvm vm state.
    #[cfg(target_arch = "x86_64")]
    vmm.vm.restore_state(&microvm_state.vm_state)?;

    vm_resources.lock().unwrap().update_vm_config(&MachineConfigUpdate {
        vcpu_count: Some(vcpu_count),
        mem_size_mib: Some(microvm_state.vm_info.mem_size_mib as usize),
        smt: Some(microvm_state.vm_info.smt),
        cpu_template: Some(microvm_state.vm_info.cpu_template),
        track_dirty_pages: Some(track_dirty_pages),
        access_target_memory: None,
        observer_launch_policy: None,
        
        
    })?;

    // Restore the boot source config paths.
    vm_resources.lock().unwrap().set_boot_source_config(microvm_state.vm_info.boot_source);
    //let a = *guest_mem.get_mut().unwrap();
    //    let guest_mem =Arc::new(Mutex::new(guest_memory));

    // Restore devices states.
    let mmio_ctor_args = MMIODevManagerConstructorArgs {
        mem: guest_memory,
        vm: vmm.vm.fd(),
        event_manager,
        for_each_restored_device: VmResources::update_from_restored_device,
        vm_resources,
        instance_id: &instance_info.id,
    };

    vmm.mmio_device_manager =
        MMIODeviceManager::restore(mmio_ctor_args, &microvm_state.device_states)
        .map_err(MicrovmStateError::RestoreDevices)?;
    vmm.emulate_serial_init()?;

    // Move vcpus to their own threads and start their state machine in the 'Paused' state.
    vmm.start_vcpus(
        vcpus,
        seccomp_filters
        .get("vcpu")
        .ok_or(BuildMicrovmFromSnapshotError::MissingVcpuSeccompFilters)?
        .clone(),
    )?;

    let vmm = Arc::new(Mutex::new(vmm));
    event_manager.add_subscriber(vmm.clone());

    // Load seccomp filters for the VMM thread.
    // Keep this as the last step of the building process.
    seccompiler::apply_filter(
        seccomp_filters
        .get("vmm")
        .ok_or(BuildMicrovmFromSnapshotError::MissingVmmSeccompFilters)?,
    )?;

    Ok(vmm)
}

/// Function that creates a target memory based on the provided `target_mem_desc`.
pub fn create_target_memory(
    track_dirty_pages: bool,
    target_mem_desc: TargetMemoryRegionDescriptor,
) -> Result<GuestMemoryMmap, StartMicrovmError> {
    let arch_mem_regions = arch_target_memory_regions(target_mem_desc);

    utils::vm_memory::create_guest_memory_from_existing(
        &arch_mem_regions
            .iter()
            .map(|(addr,gaddr, size)| ( *addr,*gaddr, *size))
            .collect::<Vec<_>>()[..],
        track_dirty_pages,
    ).map_err(StartMicrovmError::GuestMemoryMmap)
}

/// Creates GuestMemory for the observer based on the provided `observer_mem_desc` and `target_mem_desc`.
/// return a skip number that represent the number of region to skip => index starting region of guest used for filtering
/// 
/// return:
/// - `observer memory`
/// - `guest memory + dom0 stuff if allocated`
pub fn create_observer_memory(
    observer_mem_desc : ObserverMemoryRegionDescriptor,
    target_mem_desc: TargetMemoryRegionDescriptor,
    observer_role: ObsRole,
    track_dirty_pages: bool,
    boot_cmdline: &mut Cmdline,
) -> Result<(GuestMemoryMmap,GuestMemoryMmap), StartMicrovmError> {
    // craft region cuz mmio + write kernel arg memmap
    // we choose to do region maping filtering at the KVM_MEMORY_SLOT level
    // so the observer kernel parameter lunch with all memory "maped" 
    let (mut arch_obs_regions, skip) = arch_observer_memory_regions(observer_mem_desc, target_mem_desc, boot_cmdline);
    let targuet = arch_obs_regions.split_off(skip);
    let mut observer = arch_obs_regions;

    let observer_end_addr = targuet.iter().map(|(_,guest_addr,size)|guest_addr.0 as usize + size).max().expect("0 region dans observer");
    let dom0  = observer_role.memory_region(observer_end_addr, boot_cmdline).map_err(StartMicrovmError::Dom0Init)?;
            
    fn convert(arch_obs_regions: Vec<(u64, GuestAddress, usize)> , track_dirty_pages : bool)-> Result<GuestMemoryMmap,StartMicrovmError>{
        utils::vm_memory::create_guest_memory_from_existing(
            &arch_obs_regions
                .iter()
                .map(|(addr, gaddr, size)| (*addr, *gaddr, *size))
                .collect::<Vec<_>>()[..],
            track_dirty_pages,
        ).map_err(StartMicrovmError::GuestMemoryMmap)
    }

    let targuet = convert(targuet, track_dirty_pages)?;
    observer.append(&mut dom0.unwrap_or_default());
    let observer = convert(observer, track_dirty_pages)?;

    Ok((observer,targuet))

}

fn read_symbol<F>(kernel_image: &mut F, symbol_size: usize) -> Result<Elf64_Sym, io::Error>
where
    F: Read,
{
    let mut buf = vec![0u8; symbol_size];
    kernel_image.read_exact(&mut buf)?;

    // Ensure that the buffer length matches the size of Elf64_Shdr
    assert_eq!(buf.len(), std::mem::size_of::<Elf64_Sym>());
    // Convert the buffer into a reference of the struct
    let symbol: Elf64_Sym = unsafe {
        // Cast the slice of bytes to a pointer to the struct and dereference it
        std::ptr::read(buf.as_ptr() as *const Elf64_Sym)
    };
    Ok(symbol)
}
fn read_section_header<F>(kernel_image: &mut F, section_header_size: usize) -> Result<Elf64_Shdr, io::Error>
where
    F: Read,
{
    let mut buf = vec![0u8; section_header_size];
    kernel_image.read_exact(&mut buf)?;

    // Ensure that the buffer length matches the size of Elf64_Shdr
    assert_eq!(buf.len(), std::mem::size_of::<Elf64_Shdr>());

    // Convert the buffer into a reference of the struct
    let section_header: Elf64_Shdr = unsafe {
        // Cast the slice of bytes to a pointer to the struct and dereference it
        std::ptr::read(buf.as_ptr() as *const Elf64_Shdr)
    };

    Ok(section_header)
}

/// Function that builds the symbol table of the guest target
pub fn parse_symbol_table_raw<F>(mut kernel_image: &mut F) -> Result<SymbolTableRaw,String>
where
    F: Read + Seek,
{
    let mut symbol_table = SymbolTable::new();
    let mut elf_header = Elf64_Ehdr::default(); // En-tête ELF

    kernel_image
        .seek(SeekFrom::Start(0))
        .map_err(|_| "Erreur lors du seek vers le début de l'image ELF".to_string())?;

    let mut buf_header = vec![0u8; std::mem::size_of::<Elf64_Ehdr>()];
    kernel_image.read_exact(&mut buf_header)
        .map_err(|_| "Erreur de lecture de l'en-tête ELF")?;

    // Ensure that the buffer length matches the size of Elf64_Shdr
    assert_eq!(buf_header.len(), std::mem::size_of::<Elf64_Ehdr>());

    // Convert the buffer into a reference of the struct
    let elf_header: Elf64_Ehdr = unsafe {
        // Cast the slice of bytes to a pointer to the struct and dereference it
        std::ptr::read(buf_header.as_ptr() as *const Elf64_Ehdr)
    };

    //println!("[FIRECRACKER] HERE IS THE ELF HEADER {:#?}", elf_header);
    // Aller à l'offset des sections
    kernel_image.seek(SeekFrom::Start(elf_header.e_shoff))
        .map_err(|_| "Erreur de lecture des en-têtes de section")?; 

    let section_header_size = std::mem::size_of::<Elf64_Shdr>();
    let mut section_headers: Vec<Elf64_Shdr> = Vec::with_capacity(elf_header.e_shnum as usize);
    //println!("[FIRECRACKER] HERE IS THE NUMBER OF SECTIONS {:#?}", elf_header.e_shnum);

    // Lire les en-têtes de section
    for _ in 0..elf_header.e_shnum {
        let mut section_header = Elf64_Shdr {
            sh_name: 0,
            sh_type: 0,
            sh_flags: 0,
            sh_addr: 0,
            sh_offset: 0,
            sh_size: 0,
            sh_link: 0,
            sh_info: 0,
            sh_addralign: 0,
            sh_entsize: 0,
        };
        let section_header = read_section_header(&mut kernel_image, section_header_size)
            .map_err(|_| "Erreur de lecture des en-têtes de section")?;
        section_headers.push(section_header);
    }
    // Trouver la table des symboles et la chaîne associée
    let mut symbol_table_section: Option<&Elf64_Shdr> = None;
    let mut string_table_section: Option<&Elf64_Shdr> = None;

    for section in &section_headers {
        if section.sh_type == SHT_SYMTAB && symbol_table_section.is_none() {
            symbol_table_section = Some(section);
        } else if section.sh_type == SHT_STRTAB && string_table_section.is_none() {
            string_table_section = Some(section);
        }
    }

    // Erreur si la table des symboles ou des chaînes n'a pas été trouvée
    let symbol_table_section = symbol_table_section.ok_or_else(|| {
        std::io::Error::new(std::io::ErrorKind::Other, "Table des symboles non trouvée")
    }).map_err(|e| e.to_string())?;
    let string_table_section = string_table_section.ok_or_else(|| {
        std::io::Error::new(std::io::ErrorKind::Other, "Table des chaînes non trouvée")
    }).map_err(|e| e.to_string())?;

    // Lire la table des symboles 
    kernel_image.seek(SeekFrom::Start(symbol_table_section.sh_offset)).map_err(|_| "Erreur de lecture de la table des symboles");
    let num_symbols = symbol_table_section.sh_size / symbol_table_section.sh_entsize;

    let mut symbols = vec![];
    let mut symbols_names = vec![];

    let mut reader = BufReader::new(kernel_image);

    let mut cleaned_nb_symbols = num_symbols;
    for _ in 0..num_symbols {
        let sym = read_symbol(&mut reader, std::mem::size_of::<Elf64_Sym>())
            .map_err(|_| "Erreur de lecture de symbole")?;
        symbols.push(SymbolEntryRaw {
            name_offset: sym.st_name,
            address: sym.st_value,
            size: sym.st_size,
            symbol_type: sym.st_info, // Inclut type et liaison
        });
    }
    let mut ordered_offset = 0;
    //get the symbol names from the string table
    for (i, sym) in symbols.iter_mut().enumerate() {
        if sym.name_offset != 0 {
            let sym_name_offset = sym.name_offset as u64 + string_table_section.sh_offset;

            // Valider l'offset avant d'essayer de lire
            if sym_name_offset < string_table_section.sh_offset + string_table_section.sh_size {
                reader.seek(SeekFrom::Start(sym_name_offset))
                    .map_err(|_| "Erreur de lecture du nom du symbole")?;

                let mut name_bytes = Vec::new();
                reader.read_until(0, &mut name_bytes)
                    .map_err(|_| "Erreur lors de la lecture du nom de symbole")?;

                let sym_name = String::from_utf8(name_bytes)
                    .map_err(|_| "Erreur de conversion du nom du symbole")?;

                let symbol_name = sym_name;
                sym.name_offset = ordered_offset;
                ordered_offset += symbol_name.len() as u32;
                symbols_names.push(symbol_name);
            } else {
                println!("Erreur: st_name {} hors des limites de la table des chaînes", sym.name_offset);
            }
        } else {
            // Cas spécial pour les symboles avec un nom vide
            symbols_names.push(String::new());
        }
    } 
    Ok(SymbolTableRaw { nb_symbols: cleaned_nb_symbols,symbols,symbols_names, symbols_size : cleaned_nb_symbols*(std::mem::size_of::<SymbolEntryRaw>() as u64), strings_size: string_table_section.sh_size })
}


fn parse_symbol_table<F>(mut kernel_image: &mut F) -> Result<SymbolTable,String>
where
    F: Read + Seek,
{
    let mut symbol_table = SymbolTable::new();
    let mut elf_header = Elf64_Ehdr::default(); // En-tête ELF

    kernel_image
        .seek(SeekFrom::Start(0))
        .map_err(|_| "Erreur lors du seek vers le début de l'image ELF".to_string())?;

    let mut buf_header = vec![0u8; std::mem::size_of::<Elf64_Ehdr>()];
    kernel_image.read_exact(&mut buf_header)
        .map_err(|_| "Erreur de lecture de l'en-tête ELF")?;

    // Ensure that the buffer length matches the size of Elf64_Shdr
    assert_eq!(buf_header.len(), std::mem::size_of::<Elf64_Ehdr>());

    // Convert the buffer into a reference of the struct
    let elf_header: Elf64_Ehdr = unsafe {
        // Cast the slice of bytes to a pointer to the struct and dereference it
        std::ptr::read(buf_header.as_ptr() as *const Elf64_Ehdr)
    };

    //println!("[FIRECRACKER] HERE IS THE ELF HEADER {:#?}", elf_header);
    // Aller à l'offset des sections
    kernel_image.seek(SeekFrom::Start(elf_header.e_shoff))
        .map_err(|_| "Erreur de lecture des en-têtes de section")?; 

    let section_header_size = std::mem::size_of::<Elf64_Shdr>();
    let mut section_headers: Vec<Elf64_Shdr> = Vec::with_capacity(elf_header.e_shnum as usize);
    //println!("[FIRECRACKER] HERE IS THE NUMBER OF SECTIONS {:#?}", elf_header.e_shnum);

    // Lire les en-têtes de section
    for _ in 0..elf_header.e_shnum {
        let mut section_header = Elf64_Shdr {
            sh_name: 0,
            sh_type: 0,
            sh_flags: 0,
            sh_addr: 0,
            sh_offset: 0,
            sh_size: 0,
            sh_link: 0,
            sh_info: 0,
            sh_addralign: 0,
            sh_entsize: 0,
        };
        let section_header = read_section_header(&mut kernel_image, section_header_size)
            .map_err(|_| "Erreur de lecture des en-têtes de section")?;
        section_headers.push(section_header);
    }
    //println!("[FIRECRACKER] HERE IS THE LIST OF SECTIONS {:#?}", section_headers);
    // Trouver la table des symboles et la chaîne associée
    let mut symbol_table_section: Option<&Elf64_Shdr> = None;
    let mut string_table_section: Option<&Elf64_Shdr> = None;

    for section in &section_headers {
        if section.sh_type == SHT_SYMTAB && symbol_table_section.is_none() {
            symbol_table_section = Some(section);
            //println!("[FIRECRACKER] Symbol table section found");
            //println!("[FIRECRACKER] HERE IS THE SYMBOL TABLE SECTION {:#?}", symbol_table_section);
        } else if section.sh_type == SHT_STRTAB && string_table_section.is_none() {
            string_table_section = Some(section);
            //println!("[FIRECRACKER] String table section found");
            //println!("[FIRECRACKER] HERE IS THE STRING TABLE SECTION {:#?}", string_table_section);
        }
    }

    // Erreur si la table des symboles ou des chaînes n'a pas été trouvée
    let symbol_table_section = symbol_table_section.ok_or_else(|| {
        std::io::Error::new(std::io::ErrorKind::Other, "Table des symboles non trouvée")
    }).map_err(|e| e.to_string())?;
    let string_table_section = string_table_section.ok_or_else(|| {
        std::io::Error::new(std::io::ErrorKind::Other, "Table des chaînes non trouvée")
    }).map_err(|e| e.to_string())?;

    // Lire la table des symboles 
    kernel_image.seek(SeekFrom::Start(symbol_table_section.sh_offset)).map_err(|_| "Erreur de lecture de la table des symboles");
    let num_symbols = symbol_table_section.sh_size / symbol_table_section.sh_entsize;

    let mut symbols = vec![];

    let mut reader = BufReader::new(kernel_image);
    let mut symbols_ref = vec![];
    //println!("[FIRECRACKER] HERE IS THE NUMBER OF SYMBOLS {:#?}", num_symbols);
    for _ in 0..num_symbols {
        let sym = read_symbol(&mut reader, std::mem::size_of::<Elf64_Sym>())
            .map_err(|_| "Erreur de lecture de symbole")?;
        //println!("[FIRECRACKER] HERE IS THE SYMBOL {:#?}", sym);

        symbols.push(SymbolEntry {
            name: String::new(),
            address: sym.st_value,
            size: sym.st_size,
            symbol_type: sym.st_info, // Inclut type et liaison
        });
        symbols_ref.push(sym);
    }

    //get the symbol names from the string table
    for (i, sym) in symbols_ref.iter().enumerate() {
        if sym.st_name != 0 {
            let sym_name_offset = sym.st_name as u64 + string_table_section.sh_offset;

            // Valider l'offset avant d'essayer de lire
            if sym_name_offset < string_table_section.sh_offset + string_table_section.sh_size {
                reader.seek(SeekFrom::Start(sym_name_offset))
                    .map_err(|_| "Erreur de lecture du nom du symbole")?;

                let mut name_bytes = Vec::new();
                reader.read_until(0, &mut name_bytes)
                    .map_err(|_| "Erreur lors de la lecture du nom de symbole")?;

                let sym_name = String::from_utf8(name_bytes)
                    .map_err(|_| "Erreur de conversion du nom du symbole")?;

                let symbol_name = sym_name;
                symbols[i].name = symbol_name;
            } else {
                println!("Erreur: st_name {} hors des limites de la table des chaînes", sym.st_name);
            }
        } else {
            // Cas spécial pour les symboles avec un nom vide
            symbols[i].name = String::new();
        }
    } 


    Ok(SymbolTable { symbols })
}

fn build_symbol_table(boot_config: &BootConfig) -> Result<SymbolTableRaw, StartMicrovmError> {
    let mut kernel_file = boot_config
        .kernel_file
        .try_clone()
        .map_err(|err| {StartMicrovmError::Internal(VmmError::KernelFile(err))})?;
    let symbol_table = parse_symbol_table_raw(&mut kernel_file).unwrap();
    //println!("[FIRECRACKER] HERE IS THE SYMBOL TABLE {:#?}", symbol_table);
    Ok(symbol_table)
}

fn load_kernel(
    boot_config: &BootConfig,
    guest_memory: &GuestMemoryMmap,
) -> Result<GuestAddress, StartMicrovmError> {
    let mut kernel_file = boot_config
        .kernel_file
        .try_clone()
        .map_err(|err| {StartMicrovmError::Internal(VmmError::KernelFile(err))})?;

    #[cfg(target_arch = "x86_64")]
    let entry_addr = Loader::load::<std::fs::File, GuestMemoryMmap>(
        guest_memory,
        None,
        &mut kernel_file,
        Some(GuestAddress(crate::arch::get_kernel_start())),
    )
        .map_err(
            StartMicrovmError::KernelLoader)?;
    //now that we have loaded the kernel we can parse the symbol table
    /* let symbol_table = parse_symbol_table_raw(&mut kernel_file);
       println!("[FIRECRACKER] HERE IS THE SYMBOL TABLE {}", symbol_table.unwrap()); */
    #[cfg(target_arch = "aarch64")]
    let entry_addr = Loader::load::<std::fs::File, GuestMemoryMmap>(
        guest_memory,
        Some(GuestAddress(crate::arch::get_kernel_start())),
        &mut kernel_file,
        None,
    )
        .map_err(StartMicrovmError::KernelLoader)?;

    Ok(entry_addr.kernel_load)
}

fn load_initrd_from_config(
    boot_cfg: &BootConfig,
    vm_memory: &GuestMemoryMmap,
) -> Result<Option<InitrdConfig>, StartMicrovmError> {
    use self::StartMicrovmError::InitrdRead;

    Ok(match &boot_cfg.initrd_file {
        Some(f) => Some(load_initrd(
                vm_memory,
                &mut f.try_clone().map_err(InitrdRead)?,
        )?),
        None => None,
    })
}

/// Loads the initrd from a file into the given memory slice.
///
/// * `vm_memory` - The guest memory the initrd is written to.
/// * `image` - The initrd image.
///
/// Returns the result of initrd loading
fn load_initrd<F: Debug>(
    vm_memory: &GuestMemoryMmap,
    image: &mut F,
) -> Result<InitrdConfig, StartMicrovmError>
where
    F: ReadVolatile + Seek,
{
    use self::StartMicrovmError::{InitrdLoad, InitrdRead};

    let size: usize;
    // Get the image size
    match image.seek(SeekFrom::End(0)) {
        Err(err) => return Err(InitrdRead(err)),
        Ok(0) => {
            return Err(InitrdRead(io::Error::new(
                        io::ErrorKind::InvalidData,
                        "Initrd image seek returned a size of zero",
            )))
        }
        Ok(s) => size = s as usize,
    };
    // Go back to the image start
    image.seek(SeekFrom::Start(0)).map_err(InitrdRead)?;

    // Get the target address
    let address = crate::arch::initrd_load_addr(vm_memory, size).map_err(|_| InitrdLoad)?;

    // Load the image into memory
    let mut slice = vm_memory
        .get_slice(GuestAddress(address), size)
        .map_err(|_| InitrdLoad)?;

    image
        .read_exact_volatile(&mut slice)
        .map_err(|_| InitrdLoad)?;

    Ok(InitrdConfig {
        address: GuestAddress(address),
        size,
    })
}

/// Sets up the irqchip for a x86_64 microVM.
#[cfg(target_arch = "x86_64")]
pub fn setup_interrupt_controller(vm: &mut Vm) -> Result<(), StartMicrovmError> {
    vm.setup_irqchip()
        .map_err(VmmError::Vm)
        .map_err(StartMicrovmError::Internal)
}

/// Sets up the irqchip for a aarch64 microVM.
#[cfg(target_arch = "aarch64")]
pub fn setup_interrupt_controller(vm: &mut Vm, vcpu_count: u8) -> Result<(), StartMicrovmError> {
    vm.setup_irqchip(vcpu_count)
        .map_err(VmmError::Vm)
        .map_err(StartMicrovmError::Internal)
}

/// Sets up the serial device.
pub fn setup_serial_device(
    event_manager: &mut EventManager,
    input: std::io::Stdin,
    out: std::io::Stdout,
    observer_console : bool,
) -> Result<Arc<Mutex<BusDevice>>, VmmError> {
    let interrupt_evt = EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).map_err(VmmError::EventFd)?);
    let kick_stdin_read_evt =
        EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).map_err(VmmError::EventFd)?);
    let serial = Arc::new(Mutex::new(BusDevice::Serial(SerialWrapper {
        serial: Serial::with_events(
                    interrupt_evt,
                    SerialEventsWrapper {
                        buffer_ready_event_fd: Some(kick_stdin_read_evt),
                    },
                    if observer_console == true {
                        SerialOut::Sink(std::io::sink())
                    } else {
                        SerialOut::Stdout(out)
                    },
                ),
                input: if observer_console == true {
                    None
                } else {
                    Some(input)
                },
    })));
    event_manager.add_subscriber(serial.clone());
    Ok(serial)
}
/// Sets up the serial device.
pub fn setup_serial_device_observer(
    event_manager: &mut EventManager,
    out: impl Into<SerialOut>,
    observer_console : bool,
) -> Result<Arc<Mutex<BusDevice>>, VmmError> {
    let interrupt_evt: EventFdTrigger = EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).map_err(VmmError::EventFd)?);
    let kick_stdin_read_evt =
        EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).map_err(VmmError::EventFd)?);
    let serial = Arc::new(Mutex::new(BusDevice::Serial(SerialWrapper {
        serial: Serial::with_events(
                    interrupt_evt,
                    SerialEventsWrapper {
                        buffer_ready_event_fd: Some(kick_stdin_read_evt),
                    },
                    out.into()

                ),
                input: if observer_console == true {
                    Some(std::io::stdin())
                } else {
                    None
                },
    })));
    event_manager.add_subscriber(serial.clone());
    Ok(serial)
}


/// Sets up the serial device.
pub fn setup_serial_device_observer4(
    event_manager: &mut EventManager,
    out: std::fs::File,
) -> Result<Arc<Mutex<BusDevice>>, VmmError> {
    let interrupt_evt: EventFdTrigger = EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).map_err(VmmError::EventFd)?);
    let kick_stdin_read_evt =
        EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).map_err(VmmError::EventFd)?);
    let serial = Arc::new(Mutex::new(BusDevice::Serial(SerialWrapper {
        serial: Serial::with_events(
                    interrupt_evt,
                    SerialEventsWrapper {
                        buffer_ready_event_fd: Some(kick_stdin_read_evt),
                    },
                    SerialOut::StdFile(out),
                ),
                input: None,
    })));
    event_manager.add_subscriber(serial.clone());
    Ok(serial)
}

/// Sets up the serial device.
pub fn setup_serial_device_observer2(
    event_manager: &mut EventManager,
    path: &str,
) -> Result<Arc<Mutex<BusDevice>>, VmmError> {
    let interrupt_evt: EventFdTrigger = EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).map_err(VmmError::EventFd)?);

    let serial = Arc::new(Mutex::new(BusDevice::SerialObserver(
                FileSerialDevice::new(
                    path,
                    interrupt_evt
                ).unwrap()
    )));
    event_manager.add_subscriber(serial.clone());
    Ok(serial)
}

/* pub fn setup_serial_device_observer3(
   event_manager: &mut EventManager,
   out: Stdout,
   input: ChildStdin,
   ) -> Result<Arc<Mutex<BusDevice>>, VmmError> {
   let interrupt_evt: EventFdTrigger = EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).map_err(VmmError::EventFd)?);
   let kick_stdin_read_evt =
   EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).map_err(VmmError::EventFd)?);
   let serial = Arc::new(Mutex::new(BusDevice::Serial(SerialWrapper {
   serial: Serial::with_events(
   interrupt_evt,
   SerialEventsWrapper {
   buffer_ready_event_fd: Some(kick_stdin_read_evt),
   },
   SerialOut::Stdout(out),
   ),
   input: input,
   })));
   event_manager.add_subscriber(serial.clone());
   Ok(serial)
   } */

#[cfg(target_arch = "aarch64")]
fn attach_legacy_devices_aarch64(
    event_manager: &mut EventManager,
    vmm: &mut Vmm,
    cmdline: &mut LoaderKernelCmdline,
) -> Result<(), VmmError> {
    // Serial device setup.
    let cmdline_contains_console = cmdline
        .as_cstring()
        .map_err(|_| VmmError::Cmdline)?
        .into_string()
        .map_err(|_| VmmError::Cmdline)?
        .contains("console=");

    if cmdline_contains_console {
        // Make stdout non-blocking.
        set_stdout_nonblocking();
        let serial = setup_serial_device(event_manager, std::io::stdin(), std::io::stdout())?;
        vmm.mmio_device_manager
            .register_mmio_serial(vmm.vm.fd(), serial, None)
            .map_err(VmmError::RegisterMMIODevice)?;
        vmm.mmio_device_manager
            .add_mmio_serial_to_cmdline(cmdline)
            .map_err(VmmError::RegisterMMIODevice)?;
    }

    let rtc = RTCDevice(Rtc::with_events(&logger::METRICS.rtc));
    vmm.mmio_device_manager
        .register_mmio_rtc(rtc, None)
        .map_err(VmmError::RegisterMMIODevice)
}

fn create_vcpus(vm: &Vm, vcpu_count: u8, exit_evt: &EventFd) -> Result<Vec<Vcpu>, VmmError> {
    let mut vcpus = Vec::with_capacity(vcpu_count as usize);
    for cpu_idx in 0..vcpu_count {
        let exit_evt = exit_evt.try_clone().map_err(VmmError::EventFd)?;
        let mut vcpu = Vcpu::new(cpu_idx, vm, exit_evt).map_err(VmmError::VcpuCreate)?;
        vcpus.push(vcpu);
    }
    Ok(vcpus)
}

/// Configures the system for booting Linux.
#[cfg_attr(target_arch = "aarch64", allow(unused))]
pub fn configure_system_for_boot(
    vmm: &Vmm,
    vcpus: &mut [Vcpu],
    vm_config: &VmConfig,
    cpu_template: &CustomCpuTemplate,
    entry_addr: GuestAddress,
    initrd: &Option<InitrdConfig>,
    boot_cmdline: LoaderKernelCmdline,
) -> Result<(), StartMicrovmError> {
    use self::StartMicrovmError::*;

    // Construct the base CpuConfiguration to apply CPU template onto.
    #[cfg(target_arch = "x86_64")]
    let cpu_config = {
        use crate::cpu_config::x86_64::cpuid;
        let cpuid = cpuid::Cpuid::try_from(vmm.vm.supported_cpuid().clone())
            .map_err(GuestConfigError::CpuidFromKvmCpuid)?;
        let msr_index_list = cpu_template.get_msr_index_list();
        let msrs = vcpus[0]
            .kvm_vcpu
            .get_msrs(&msr_index_list)
            .map_err(GuestConfigError::VcpuIoctl)?;
        CpuConfiguration { cpuid, msrs }
    };

    #[cfg(target_arch = "aarch64")]
    let cpu_config = {
        use crate::arch::aarch64::regs::Aarch64RegisterVec;
        use crate::arch::aarch64::vcpu::get_registers;

        for vcpu in vcpus.iter_mut() {
            vcpu.clone().lock().unwrap().kvm_vcpu
                .init(vmm.vm.fd(), &cpu_template.vcpu_features)
                .map_err(VmmError::VcpuInit)
                .map_err(Internal)?;
            }

        let mut regs = Aarch64RegisterVec::default();
        get_registers(&vcpus[0].clone().lock().unwrap().kvm_vcpu.fd, &cpu_template.reg_list(), &mut regs)
            .map_err(GuestConfigError)?;
        CpuConfiguration { regs }
    };

    // Apply CPU template to the base CpuConfiguration.
    let cpu_config = CpuConfiguration::apply_template(cpu_config, cpu_template)?;

    let vcpu_config = VcpuConfig {
        vcpu_count: vm_config.vcpu_count,
        smt: vm_config.smt,
        cpu_config,
    };

    // Configure vCPUs with normalizing and setting the generated CPU configuration.
    for vcpu in vcpus.iter_mut() {
        vcpu.kvm_vcpu
            .configure(&*vmm.guest_memory().lock().unwrap(), entry_addr, &vcpu_config)
            .map_err(VmmError::VcpuConfigure)
            .map_err(Internal)?;
        }

    #[cfg(target_arch = "x86_64")]
    {
        // Write the kernel command line to guest memory. This is x86_64 specific, since on
        // aarch64 the command line will be specified through the FDT.
        let cmdline_size = boot_cmdline
            .as_cstring()
            .map(|cmdline_cstring| cmdline_cstring.as_bytes_with_nul().len())?;

        linux_loader::loader::load_cmdline::<utils::vm_memory::GuestMemoryMmap>(
            &*vmm.guest_memory().lock().unwrap(),
            GuestAddress(crate::arch::x86_64::layout::CMDLINE_START),
            &boot_cmdline,
        )
            .map_err(LoadCommandline)?;
        crate::arch::x86_64::configure_system(
            &*vmm.guest_memory().lock().unwrap(),
            utils::vm_memory::GuestAddress(crate::arch::x86_64::layout::CMDLINE_START),
            cmdline_size,
            initrd,
            vcpus.len() as u8,
        )
            .map_err(ConfigureSystem)?;
        }
    #[cfg(target_arch = "aarch64")]
    {
        let vcpu_mpidr = vcpus
            .iter_mut()
            .map(|cpu| cpu.kvm_vcpu.get_mpidr())
            .collect();
        let cmdline = boot_cmdline.as_cstring()?;
        crate::arch::aarch64::configure_system(
            &vmm.guest_memory,
            cmdline,
            vcpu_mpidr,
            vmm.mmio_device_manager.get_device_info(),
            vmm.vm.get_irqchip(),
            initrd,
        )
            .map_err(ConfigureSystem)?;
        }
    Ok(())
}

/// Attaches a VirtioDevice device to the device manager and event manager.
fn attach_virtio_device<T: 'static + VirtioDevice + MutEventSubscriber + Debug>(
    event_manager: &mut EventManager,
    vmm: &mut Vmm,
    id: String,
    device: Arc<Mutex<T>>,
    cmdline: &mut LoaderKernelCmdline,
) -> Result<(), StartMicrovmError> {
    use self::StartMicrovmError::*;

    event_manager.add_subscriber(device.clone());
    //let a= vmm.guest_memory().lock().unwrap().clone();
    // The device mutex mustn't be locked here otherwise it will deadlock.
    let device = MmioTransport::new(vmm.guest_memory().lock().unwrap().clone(), device);
    vmm.mmio_device_manager
        .register_mmio_virtio_for_boot(vmm.vm.fd(), id, device, cmdline)
        .map_err(RegisterMmioDevice)
        .map(|_| ())
}

pub(crate) fn attach_boot_timer_device(
    vmm: &mut Vmm,
    request_ts: TimestampUs,
) -> Result<(), StartMicrovmError> {
    use self::StartMicrovmError::*;

    let boot_timer = crate::devices::pseudo::BootTimer::new(request_ts);

    vmm.mmio_device_manager
        .register_mmio_boot_timer(boot_timer)
        .map_err(RegisterMmioDevice)?;

    Ok(())
}

pub(crate) fn attach_boot_timer_device_observer(
    observer: &mut VMObserver,
    request_ts: TimestampUs,
) -> Result<(), StartMicrovmError> {
    use self::StartMicrovmError::*;

    let boot_timer = crate::devices::pseudo::BootTimer::new(request_ts);

    observer.mmio_device_manager
        .register_mmio_boot_timer(boot_timer)
        .map_err(RegisterMmioDevice)?;

    Ok(())
}

fn attach_entropy_device(
    vmm: &mut Vmm,
    cmdline: &mut LoaderKernelCmdline,
    entropy_device: &Arc<Mutex<Entropy>>,
    event_manager: &mut EventManager,
) -> Result<(), StartMicrovmError> {
    let id = entropy_device
        .lock()
        .expect("Poisoned lock")
        .id()
        .to_string();

    attach_virtio_device(event_manager, vmm, id, entropy_device.clone(), cmdline)
}

fn attach_block_devices<'a, I: Iterator<Item = &'a Arc<Mutex<Block>>> + Debug>(
    vmm: &mut Vmm,
    cmdline: &mut LoaderKernelCmdline,
    blocks: I,
    event_manager: &mut EventManager,
) -> Result<(), StartMicrovmError> {
    for block in blocks {
        let id = {
            let locked = block.lock().expect("Poisoned lock");
            if locked.is_root_device() {
                cmdline.insert_str(if let Some(partuuid) = locked.partuuid() {
                    format!("root=PARTUUID={}", partuuid)
                } else {
                    // If no PARTUUID was specified for the root device, try with the /dev/vda.
                    "root=/dev/vda".to_string()
                })?;

                let flags = if locked.is_read_only() { "ro" } else { "rw" };
                cmdline.insert_str(flags)?;
            }
            locked.id().clone()
        };
        // The device mutex mustn't be locked here otherwise it will deadlock.
        attach_virtio_device(event_manager, vmm, id, block.clone(), cmdline)?;
    }
    Ok(())
}

fn attach_block_devices_observer<'a, I: Iterator<Item = &'a Arc<Mutex<Block>>> + Debug>(
    obs: &mut VMObserver,
    cmdline: &mut LoaderKernelCmdline,
    blocks: I,
    event_manager: &mut EventManager,
) -> Result<(), StartMicrovmError> {
    for block in blocks {
        let id = {
            let locked = block.lock().expect("Poisoned lock");
            if locked.is_root_device() {
                cmdline.insert_str(if let Some(partuuid) = locked.partuuid() {
                    format!("root=PARTUUID={}", partuuid)
                } else {
                    // If no PARTUUID was specified for the root device, try with the /dev/vda.
                    "root=/dev/vda".to_string()
                })?;

                let flags = if locked.is_read_only() { "ro" } else { "rw" };
                cmdline.insert_str(flags)?;
            }
            locked.id().clone()
        };
        // The device mutex mustn't be locked here otherwise it will deadlock.
        attach_virtio_device_observer(event_manager, obs, id, block.clone(), cmdline)?;
    }
    Ok(())
}

/* //TODO fix
   fn as_transporter<T: TransporterInterface + 'static>(a: Arc<Mutex<Box<dyn TransporterInterface>>>) -> Option<Arc<Mutex<Box<T>>>> {
   let mut mutex_trait = a.lock().unwrap();
   let c = mutex_trait.downcast::<T>().expect("error downcasting to concrete transporter");
//let b = mutex_trait.downcast_mut::<T>().expect("error downcasting to concrete transporter");
Some(Arc::new(Mutex::new(c)))

}
//TODO fix
fn as_transporter_virtio(a: Arc<Mutex<Box<dyn TransporterInterface>>>) -> Option<Arc<Mutex<Box<ObsTransporterDevice>>>> {
let mut mutex_trait = a.lock().unwrap();
let c = mutex_trait.as_virtio().expect("fefefe");
//let b = mutex_trait.downcast_mut::<T>().expect("error downcasting to concrete transporter");
Some(Arc::new(Mutex::new(c)))
//let y = mutex_trait.as_virtio().expect("fefefe");
} */
//TODO work on this
/* 
   struct TransporterAttacher<'a> {
   obs: &'a mut VMObserver,
   cmdline: &'a mut LoaderKernelCmdline,
   event_manager: &'a mut EventManager,
   }

   impl<'a> TransporterVisitor for TransporterAttacher<'a> {
   fn visit_virtio(&mut self, transporter: Arc<Mutex<Box<dyn TransporterInterface>>>) {
// Ici, vous savez que transporter est de type ObsTransporterDevice, donc vous pouvez
// l'utiliser directement sans downcasting.
attach_virtio_transporter_observer(self.event_manager, self.obs, transporter.id().to_string(), Arc::new(Mutex::new(transporter)), self.cmdline);
}
} */

//TODO generalize this such that the transporter is not necessarily a vrtio transporter. 
/* fn attach_transporter_observer(
   obs: &mut VMObserver,
   cmdline: &mut LoaderKernelCmdline,
   transporter: Arc<Mutex<Box<dyn TransporterInterface>>>,
   event_manager: &mut EventManager,
   ) -> Result<(), StartMicrovmError> {

   let transporter_clone = transporter.clone();
   let kind = {transporter_clone.lock().unwrap().kind()};
   match kind {
   TransporterType::Virtio => {
   let id = transporter_clone.lock().unwrap().id().to_string();
   let transporter_device = as_transporter_virtio(transporter_clone)
   //let transporter_device = as_transporter::<ObsTransporterDevice>(transporter.clone())
   .expect("failed");
//.expect("Failed to downcast transporter to ObsTransporterDevice");
attach_virtio_transporter_observer(event_manager, obs, id, transporter_device, cmdline)
},
TransporterType::Dummy => {
println!("Transporter type not supported");
Ok(())
},
}
} */

fn attach_transporter_observer(
    obs: &mut VMObserver,
    cmdline: &mut LoaderKernelCmdline,
    transporter: Arc<Mutex<Box<ObsTransporterDevice>>>,
    event_manager: &mut EventManager,
) -> Result<(), StartMicrovmError> {

    let transporter_clone = transporter.clone();
    let kind = {transporter_clone.lock().unwrap().kind()};
    //set transporter controller to transporter
    {
        let mut transporter = transporter_clone.lock().unwrap();
        transporter.transport_controller = Some(obs.transporter_controller.clone());
    }
    match kind {
        TransporterType::Virtio => {
            let id = transporter_clone.lock().unwrap().id().to_string();
            //let transporter_device = as_transporter::<ObsTransporterDevice>(transporter.clone())
            //.expect("Failed to downcast transporter to ObsTransporterDevice");
            attach_virtio_transporter_observer(event_manager, obs, id, transporter.clone(), cmdline)
        },
        TransporterType::Dummy => {
            println!("Transporter type not supported");
            Ok(())
        },
    }
}

fn attach_transporter_observer_with_sender(
    obs: &mut VMObserver,
    cmdline: &mut LoaderKernelCmdline,
    transporter: Arc<Mutex<Box<ObsTransporterDevice>>>,
    to_vmm_req: SenderObserverMutex,
    event_manager: &mut EventManager,
) -> Result<(), StartMicrovmError> {

    let transporter_clone = transporter.clone();
    let kind = {transporter_clone.lock().unwrap().kind()};
    //set transporter controller to transporter
    {
        let mut transporter = transporter_clone.lock().unwrap();
        transporter.transport_controller = Some(obs.transporter_controller.clone());
        transporter.to_vmm_req = to_vmm_req;

    }
    match kind {
        TransporterType::Virtio => {
            let id = transporter_clone.lock().unwrap().id().to_string();
            //let transporter_device = as_transporter::<ObsTransporterDevice>(transporter.clone())
            //.expect("Failed to downcast transporter to ObsTransporterDevice");
            attach_virtio_transporter_observer(event_manager, obs, id, transporter.clone(), cmdline)
        },
        TransporterType::Dummy => {
            println!("Transporter type not supported");
            Ok(())
        },
    }
}
fn attach_target_observer(
    vmm: &mut Vmm,
    cmdline: &mut LoaderKernelCmdline,
    transporter: Arc<Mutex<Box<ObsTargetDevice>>>,
    event_manager: &mut EventManager,
    //to_observer: Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
) -> Result<(), StartMicrovmError> {
    println!("Attaching target observer");
    let id = {
        let transporter_clone = transporter.clone(); // Store the cloned value in a separate binding
        println!("Cloned transporter");
        let mut transport_guard = transporter_clone.lock().unwrap();
        println!("Locked transporter");
        let id = transport_guard.as_mut().id(0).to_string();
        println!("Got id");
        //let res = transport_guard.set_to_observer(to_observer);
        println!("Set to observer");
        /* if res.is_err() {
           println!("Error setting to observer");
           } */
        id
    };
    println!("Setting transporter controller");
    attach_virtio_device(event_manager, vmm, id, transporter.clone(), cmdline)
}

fn attach_virtio_device_observer<T: 'static + VirtioDevice + MutEventSubscriber + Debug>(
    event_manager: &mut EventManager,
    obs: &mut VMObserver,
    id: String,
    device: Arc<Mutex<T>>,
    cmdline: &mut LoaderKernelCmdline,
) -> Result<(), StartMicrovmError> {
    use self::StartMicrovmError::*;

    event_manager.add_subscriber(device.clone());

    // The device mutex mustn't be locked here otherwise it will deadlock.
    let device = MmioTransport::new(obs.observer_memory().clone(), device);
    obs.mmio_device_manager
        .register_mmio_virtio_for_boot(obs.vm.fd(), id, device, cmdline)
        .map_err(RegisterMmioDevice)
        .map(|_| ())
}

fn attach_virtio_transporter_observer<T: 'static + VirtioDevice + MutEventSubscriber + Debug>(
    event_manager: &mut EventManager,
    obs: &mut VMObserver,
    id: String,
    device: Arc<Mutex<Box<T>>>,
    cmdline: &mut LoaderKernelCmdline,
) -> Result<(), StartMicrovmError> {
    use self::StartMicrovmError::*;

    event_manager.add_subscriber(device.clone());

    // The device mutex mustn't be locked here otherwise it will deadlock.
    let device = MmioTransport::new(obs.observer_memory().clone(), device);
    obs.mmio_device_manager
        .register_mmio_virtio_for_boot(obs.vm.fd(), id, device, cmdline)
        .map_err(RegisterMmioDevice)
        .map(|_| ())
} 
fn attach_net_devices<'a, I: Iterator<Item = &'a Arc<Mutex<Net>>> + Debug>(
    vmm: &mut Vmm,
    cmdline: &mut LoaderKernelCmdline,
    net_devices: I,
    event_manager: &mut EventManager,
) -> Result<(), StartMicrovmError> {
    for net_device in net_devices {
        let id = net_device.lock().expect("Poisoned lock").id().clone();
        // The device mutex mustn't be locked here otherwise it will deadlock.
        attach_virtio_device(event_manager, vmm, id, net_device.clone(), cmdline)?;
    }
    Ok(())
}

fn attach_unixsock_vsock_device(
    vmm: &mut Vmm,
    cmdline: &mut LoaderKernelCmdline,
    unix_vsock: &Arc<Mutex<Vsock<VsockUnixBackend>>>,
    event_manager: &mut EventManager,
) -> Result<(), StartMicrovmError> {
    let id = String::from(unix_vsock.lock().expect("Poisoned lock").id());
    // The device mutex mustn't be locked here otherwise it will deadlock.
    attach_virtio_device(event_manager, vmm, id, unix_vsock.clone(), cmdline)
}

fn attach_balloon_device(
    vmm: &mut Vmm,
    cmdline: &mut LoaderKernelCmdline,
    balloon: &Arc<Mutex<Balloon>>,
    event_manager: &mut EventManager,
) -> Result<(), StartMicrovmError> {
    let id = String::from(balloon.lock().expect("Poisoned lock").id());
    // The device mutex mustn't be locked here otherwise it will deadlock.
    attach_virtio_device(event_manager, vmm, id, balloon.clone(), cmdline)
}

// Adds `O_NONBLOCK` to the stdout flags.
pub(crate) fn set_stdout_nonblocking() {
    // SAFETY: Call is safe since parameters are valid.
    let flags = unsafe { libc::fcntl(libc::STDOUT_FILENO, libc::F_GETFL, 0) };
    if flags < 0 {
        error!("Could not get Firecracker stdout flags.");
    }
    // SAFETY: Call is safe since parameters are valid.
    let rc = unsafe { libc::fcntl(libc::STDOUT_FILENO, libc::F_SETFL, flags | libc::O_NONBLOCK) };
    if rc < 0 {
        error!("Could not set Firecracker stdout to non-blocking.");
    }
}

#[cfg(test)]
pub mod tests {
    use std::io::Write;

    use linux_loader::cmdline::Cmdline;
    use utils::tempfile::TempFile;
    use utils::vm_memory::GuestMemory;

    use super::*;
    use crate::arch::DeviceType;
    use crate::devices::virtio::rng::device::ENTROPY_DEV_ID;
    use crate::devices::virtio::vsock::VSOCK_DEV_ID;
    use crate::devices::virtio::{TYPE_BALLOON, TYPE_BLOCK, TYPE_RNG, TYPE_VSOCK};
    use crate::mmds::data_store::{Mmds, MmdsVersion};
    use crate::mmds::ns::MmdsNetworkStack;
    use crate::vmm_config::balloon::{BalloonBuilder, BalloonDeviceConfig, BALLOON_DEV_ID};
    use crate::vmm_config::boot_source::DEFAULT_KERNEL_CMDLINE;
    use crate::vmm_config::drive::{BlockBuilder, BlockDeviceConfig, CacheType, FileEngineType};
    use crate::vmm_config::entropy::{EntropyDeviceBuilder, EntropyDeviceConfig};
    use crate::vmm_config::net::{NetBuilder, NetworkInterfaceConfig};
    use crate::vmm_config::vsock::tests::default_config;
    use crate::vmm_config::vsock::{VsockBuilder, VsockDeviceConfig};

    #[derive(Debug)]
    pub(crate) struct CustomBlockConfig {
        drive_id: String,
        is_root_device: bool,
        partuuid: Option<String>,
        is_read_only: bool,
        cache_type: CacheType,
    }

    impl CustomBlockConfig {
        pub(crate) fn new(
            drive_id: String,
            is_root_device: bool,
            partuuid: Option<String>,
            is_read_only: bool,
            cache_type: CacheType,
        ) -> Self {
            CustomBlockConfig {
                drive_id,
                is_root_device,
                partuuid,
                is_read_only,
                cache_type,
            }
        }
    }

    fn default_mmio_device_manager() -> MMIODeviceManager {
        MMIODeviceManager::new(
            crate::arch::MMIO_MEM_START,
            crate::arch::MMIO_MEM_SIZE,
            (crate::arch::IRQ_BASE, crate::arch::IRQ_MAX),
        )
            .unwrap()
    }

    fn cmdline_contains(cmdline: &Cmdline, slug: &str) -> bool {
        // The following unwraps can never fail; the only way any of these methods
        // would return an `Err` is if one of the following conditions is met:
        //    1. The command line is empty: We just added things to it, and if insertion of an
        //       argument goes wrong, then `Cmdline::insert` would have already returned `Err`.
        //    2. There's a spurious null character somewhere in the command line: The
        //       `Cmdline::insert` methods verify that this is not the case.
        //    3. The `CString` is not valid UTF8: It just got created from a `String`, which was
        //       valid UTF8.

        cmdline
            .as_cstring()
            .unwrap()
            .into_string()
            .unwrap()
            .contains(slug)
    }

    pub(crate) fn default_kernel_cmdline() -> Cmdline {
        linux_loader::cmdline::Cmdline::try_from(
            DEFAULT_KERNEL_CMDLINE,
            crate::arch::CMDLINE_MAX_SIZE,
        )
            .unwrap()
    }

    pub(crate) fn default_vmm() -> Vmm {
        let guest_memory = create_guest_memory(128, false).unwrap();

        let vcpus_exit_evt = EventFd::new(libc::EFD_NONBLOCK)
            .map_err(VmmError::EventFd)
            .map_err(StartMicrovmError::Internal)
            .unwrap();

        let mut vm = Vm::new(vec![]).unwrap();
        vm.memory_init(&guest_memory, false).unwrap();
        let mmio_device_manager = default_mmio_device_manager();
        #[cfg(target_arch = "x86_64")]
        let pio_device_manager = PortIODeviceManager::new(
            Arc::new(Mutex::new(BusDevice::Serial(SerialWrapper {
                serial: Serial::with_events(
                            EventFdTrigger::new(EventFd::new(EFD_NONBLOCK).unwrap()),
                            SerialEventsWrapper {
                                buffer_ready_event_fd: None,
                            },
                            SerialOut::Sink(std::io::sink()),
                        ),
                        input: None,
            }))),
            EventFd::new(libc::EFD_NONBLOCK).unwrap(),
        )
            .unwrap();

        #[cfg(target_arch = "x86_64")]
        setup_interrupt_controller(&mut vm).unwrap();

        #[cfg(target_arch = "aarch64")]
        {
            let exit_evt = EventFd::new(libc::EFD_NONBLOCK).unwrap();
            let _vcpu = Vcpu::new(1, &vm, exit_evt).unwrap();
            setup_interrupt_controller(&mut vm, 1).unwrap();
        }

        Vmm {
            events_observer: Some(std::io::stdin()),
            instance_info: InstanceInfo::default(),
            shutdown_exit_code: None,
            vm,
            guest_memory,
            uffd: None,
            vcpus_handles: Vec::new(),
            vcpus_exit_evt,
            mmio_device_manager,
            #[cfg(target_arch = "x86_64")]
            pio_device_manager,
            vm_observer: todo!(),
        }
    }

    pub(crate) fn insert_block_devices(
        vmm: &mut Vmm,
        cmdline: &mut Cmdline,
        event_manager: &mut EventManager,
        custom_block_cfgs: Vec<CustomBlockConfig>,
    ) -> Vec<TempFile> {
        let mut block_dev_configs = BlockBuilder::new();
        let mut block_files = Vec::new();
        for custom_block_cfg in &custom_block_cfgs {
            block_files.push(TempFile::new().unwrap());
            let block_device_config = BlockDeviceConfig {
                drive_id: String::from(&custom_block_cfg.drive_id),
                path_on_host: block_files
                    .last()
                    .unwrap()
                    .as_path()
                    .to_str()
                    .unwrap()
                    .to_string(),
                    is_root_device: custom_block_cfg.is_root_device,
                    partuuid: custom_block_cfg.partuuid.clone(),
                    is_read_only: custom_block_cfg.is_read_only,
                    cache_type: custom_block_cfg.cache_type,
                    rate_limiter: None,
                    file_engine_type: FileEngineType::default(),
            };
            block_dev_configs.insert(block_device_config).unwrap();
        }

        attach_block_devices(vmm, cmdline, block_dev_configs.list.iter(), event_manager).unwrap();
        block_files
    }

    pub(crate) fn insert_net_device(
        vmm: &mut Vmm,
        cmdline: &mut Cmdline,
        event_manager: &mut EventManager,
        net_config: NetworkInterfaceConfig,
    ) {
        let mut net_builder = NetBuilder::new();
        net_builder.build(net_config).unwrap();

        let res = attach_net_devices(vmm, cmdline, net_builder.iter(), event_manager);
        assert!(res.is_ok());
    }

    pub(crate) fn insert_net_device_with_mmds(
        vmm: &mut Vmm,
        cmdline: &mut Cmdline,
        event_manager: &mut EventManager,
        net_config: NetworkInterfaceConfig,
        mmds_version: MmdsVersion,
    ) {
        let mut net_builder = NetBuilder::new();
        net_builder.build(net_config).unwrap();
        let net = net_builder.iter().next().unwrap();
        let mut mmds = Mmds::default();
        mmds.set_version(mmds_version).unwrap();
        net.lock().unwrap().configure_mmds_network_stack(
            MmdsNetworkStack::default_ipv4_addr(),
            Arc::new(Mutex::new(mmds)),
        );

        attach_net_devices(vmm, cmdline, net_builder.iter(), event_manager).unwrap();
    }

    pub(crate) fn insert_vsock_device(
        vmm: &mut Vmm,
        cmdline: &mut Cmdline,
        event_manager: &mut EventManager,
        vsock_config: VsockDeviceConfig,
    ) {
        let vsock_dev_id = VSOCK_DEV_ID.to_owned();
        let vsock = VsockBuilder::create_unixsock_vsock(vsock_config).unwrap();
        let vsock = Arc::new(Mutex::new(vsock));

        assert!(attach_unixsock_vsock_device(vmm, cmdline, &vsock, event_manager).is_ok());

        assert!(vmm
            .mmio_device_manager
            .get_device(DeviceType::Virtio(TYPE_VSOCK), &vsock_dev_id)
            .is_some());
    }

    pub(crate) fn insert_entropy_device(
        vmm: &mut Vmm,
        cmdline: &mut Cmdline,
        event_manager: &mut EventManager,
        entropy_config: EntropyDeviceConfig,
    ) {
        let mut builder = EntropyDeviceBuilder::new();
        let entropy = builder.build(entropy_config).unwrap();

        assert!(attach_entropy_device(vmm, cmdline, &entropy, event_manager).is_ok());

        assert!(vmm
            .mmio_device_manager
            .get_device(DeviceType::Virtio(TYPE_RNG), ENTROPY_DEV_ID)
            .is_some());
    }

    pub(crate) fn insert_balloon_device(
        vmm: &mut Vmm,
        cmdline: &mut Cmdline,
        event_manager: &mut EventManager,
        balloon_config: BalloonDeviceConfig,
    ) {
        let mut builder = BalloonBuilder::new();
        assert!(builder.set(balloon_config).is_ok());
        let balloon = builder.get().unwrap();

        assert!(attach_balloon_device(vmm, cmdline, balloon, event_manager).is_ok());

        assert!(vmm
            .mmio_device_manager
            .get_device(DeviceType::Virtio(TYPE_BALLOON), BALLOON_DEV_ID)
            .is_some());
    }

    fn make_test_bin() -> Vec<u8> {
        let mut fake_bin = Vec::new();
        fake_bin.resize(1_000_000, 0xAA);
        fake_bin
    }

    fn create_guest_mem_at(at: GuestAddress, size: usize) -> GuestMemoryMmap {
        utils::vm_memory::test_utils::create_guest_memory_unguarded(&[(at, size)], false).unwrap()
    }

    pub(crate) fn create_guest_mem_with_size(size: usize) -> GuestMemoryMmap {
        create_guest_mem_at(GuestAddress(0x0), size)
    }

    fn is_dirty_tracking_enabled(mem: &GuestMemoryMmap) -> bool {
        mem.iter().all(|r| r.bitmap().is_some())
    }

    #[test]
    // Test that loading the initrd is successful on different archs.
    fn test_load_initrd() {
        use utils::vm_memory::GuestMemory;
        let image = make_test_bin();

        let mem_size: usize = image.len() * 2 + crate::arch::PAGE_SIZE;

        let tempfile = TempFile::new().unwrap();
        let mut tempfile = tempfile.into_file();
        tempfile.write_all(&image).unwrap();

        #[cfg(target_arch = "x86_64")]
        let gm = create_guest_mem_with_size(mem_size);

        #[cfg(target_arch = "aarch64")]
        let gm = create_guest_mem_with_size(mem_size + crate::arch::aarch64::layout::FDT_MAX_SIZE);

        let res = load_initrd(&gm, &mut tempfile);
        assert!(res.is_ok());
        let initrd = res.unwrap();
        assert!(gm.address_in_range(initrd.address));
        assert_eq!(initrd.size, image.len());
    }

    #[test]
    fn test_load_initrd_no_memory() {
        let gm = create_guest_mem_with_size(79);
        let image = make_test_bin();
        let tempfile = TempFile::new().unwrap();
        let mut tempfile = tempfile.into_file();
        tempfile.write_all(&image).unwrap();
        let res = load_initrd(&gm, &mut tempfile);
        assert!(res.is_err());
        assert_eq!(
            StartMicrovmError::InitrdLoad.to_string(),
            res.err().unwrap().to_string()
        );
    }

    #[test]
    fn test_load_initrd_unaligned() {
        let image = vec![1, 2, 3, 4];
        let tempfile = TempFile::new().unwrap();
        let mut tempfile = tempfile.into_file();
        tempfile.write_all(&image).unwrap();
        let gm = create_guest_mem_at(
            GuestAddress(crate::arch::PAGE_SIZE as u64 + 1),
            image.len() * 2,
        );

        let res = load_initrd(&gm, &mut tempfile);
        assert!(res.is_err());
        assert_eq!(
            StartMicrovmError::InitrdLoad.to_string(),
            res.err().unwrap().to_string()
        );
    }

    #[test]
    fn test_create_guest_memory() {
        let mem_size = 4096 * 2;

        // Case 1: create guest memory without dirty page tracking
        {
            let guest_memory = create_guest_memory(mem_size, false).unwrap();
            assert!(!is_dirty_tracking_enabled(&guest_memory));
        }

        // Case 2: create guest memory with dirty page tracking
        {
            let guest_memory = create_guest_memory(mem_size, true).unwrap();
            assert!(is_dirty_tracking_enabled(&guest_memory));
        }
    }

    #[test]
    fn test_create_vcpus() {
        let vcpu_count = 2;
        let guest_memory = create_guest_memory(128, false).unwrap();

        #[allow(unused_mut)]
        let mut vm = Vm::new(vec![]).unwrap();
        vm.memory_init(&guest_memory, false).unwrap();
        let evfd = EventFd::new(libc::EFD_NONBLOCK).unwrap();

        #[cfg(target_arch = "x86_64")]
        setup_interrupt_controller(&mut vm).unwrap();

        let vcpu_vec = create_vcpus(&vm, vcpu_count, &evfd).unwrap();
        assert_eq!(vcpu_vec.len(), vcpu_count as usize);
    }

    #[test]
    fn test_attach_net_devices() {
        let mut event_manager = EventManager::new().expect("Unable to create EventManager");
        let mut vmm = default_vmm();

        let network_interface = NetworkInterfaceConfig {
            iface_id: String::from("netif"),
            host_dev_name: String::from("hostname"),
            guest_mac: None,
            rx_rate_limiter: None,
            tx_rate_limiter: None,
        };

        let mut cmdline = default_kernel_cmdline();
        insert_net_device(
            &mut vmm,
            &mut cmdline,
            &mut event_manager,
            network_interface.clone(),
        );

        // We can not attach it once more.
        let mut net_builder = NetBuilder::new();
        assert!(net_builder.build(network_interface).is_err());
    }

    #[test]
    fn test_attach_block_devices() {
        let mut event_manager = EventManager::new().expect("Unable to create EventManager");

        // Use case 1: root block device is not specified through PARTUUID.
        {
            let drive_id = String::from("root");
            let block_configs = vec![CustomBlockConfig::new(
                drive_id.clone(),
                true,
                None,
                true,
                CacheType::Unsafe,
            )];
            let mut vmm = default_vmm();
            let mut cmdline = default_kernel_cmdline();
            insert_block_devices(&mut vmm, &mut cmdline, &mut event_manager, block_configs);
            assert!(cmdline_contains(&cmdline, "root=/dev/vda ro"));
            assert!(vmm
                .mmio_device_manager
                .get_device(DeviceType::Virtio(TYPE_BLOCK), drive_id.as_str())
                .is_some());
                }

        // Use case 2: root block device is specified through PARTUUID.
        {
            let drive_id = String::from("root");
            let block_configs = vec![CustomBlockConfig::new(
                drive_id.clone(),
                true,
                Some("0eaa91a0-01".to_string()),
                false,
                CacheType::Unsafe,
            )];
            let mut vmm = default_vmm();
            let mut cmdline = default_kernel_cmdline();
            insert_block_devices(&mut vmm, &mut cmdline, &mut event_manager, block_configs);
            assert!(cmdline_contains(&cmdline, "root=PARTUUID=0eaa91a0-01 rw"));
            assert!(vmm
                .mmio_device_manager
                .get_device(DeviceType::Virtio(TYPE_BLOCK), drive_id.as_str())
                .is_some());
                }

        // Use case 3: root block device is not added at all.
        {
            let drive_id = String::from("non_root");
            let block_configs = vec![CustomBlockConfig::new(
                drive_id.clone(),
                false,
                Some("0eaa91a0-01".to_string()),
                false,
                CacheType::Unsafe,
            )];
            let mut vmm = default_vmm();
            let mut cmdline = default_kernel_cmdline();
            insert_block_devices(&mut vmm, &mut cmdline, &mut event_manager, block_configs);
            assert!(!cmdline_contains(&cmdline, "root=PARTUUID="));
            assert!(!cmdline_contains(&cmdline, "root=/dev/vda"));
            assert!(vmm
                .mmio_device_manager
                .get_device(DeviceType::Virtio(TYPE_BLOCK), drive_id.as_str())
                .is_some());
                }

        // Use case 4: rw root block device and other rw and ro drives.
        {
            let block_configs = vec![
                CustomBlockConfig::new(
                    String::from("root"),
                    true,
                    Some("0eaa91a0-01".to_string()),
                    false,
                    CacheType::Unsafe,
                ),
                CustomBlockConfig::new(
                    String::from("secondary"),
                    false,
                    None,
                    true,
                    CacheType::Unsafe,
                ),
                CustomBlockConfig::new(
                    String::from("third"),
                    false,
                    None,
                    false,
                    CacheType::Unsafe,
                ),
                ];
            let mut vmm = default_vmm();
            let mut cmdline = default_kernel_cmdline();
            insert_block_devices(&mut vmm, &mut cmdline, &mut event_manager, block_configs);

            assert!(cmdline_contains(&cmdline, "root=PARTUUID=0eaa91a0-01 rw"));
            assert!(vmm
                .mmio_device_manager
                .get_device(DeviceType::Virtio(TYPE_BLOCK), "root")
                .is_some());
                assert!(vmm
                    .mmio_device_manager
                    .get_device(DeviceType::Virtio(TYPE_BLOCK), "secondary")
                    .is_some());
                    assert!(vmm
                        .mmio_device_manager
                        .get_device(DeviceType::Virtio(TYPE_BLOCK), "third")
                        .is_some());

            // Check if these three block devices are inserted in kernel_cmdline.
            #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
                    assert!(cmdline_contains(
                            &cmdline,
                            "virtio_mmio.device=4K@0xd0000000:5 virtio_mmio.device=4K@0xd0001000:6 \
                            virtio_mmio.device=4K@0xd0002000:7"
                    ));
        }

        // Use case 5: root block device is rw.
        {
            let drive_id = String::from("root");
            let block_configs = vec![CustomBlockConfig::new(
                drive_id.clone(),
                true,
                None,
                false,
                CacheType::Unsafe,
            )];
            let mut vmm = default_vmm();
            let mut cmdline = default_kernel_cmdline();
            insert_block_devices(&mut vmm, &mut cmdline, &mut event_manager, block_configs);
            assert!(cmdline_contains(&cmdline, "root=/dev/vda rw"));
            assert!(vmm
                .mmio_device_manager
                .get_device(DeviceType::Virtio(TYPE_BLOCK), drive_id.as_str())
                .is_some());
                }

        // Use case 6: root block device is ro, with PARTUUID.
        {
            let drive_id = String::from("root");
            let block_configs = vec![CustomBlockConfig::new(
                drive_id.clone(),
                true,
                Some("0eaa91a0-01".to_string()),
                true,
                CacheType::Unsafe,
            )];
            let mut vmm = default_vmm();
            let mut cmdline = default_kernel_cmdline();
            insert_block_devices(&mut vmm, &mut cmdline, &mut event_manager, block_configs);
            assert!(cmdline_contains(&cmdline, "root=PARTUUID=0eaa91a0-01 ro"));
            assert!(vmm
                .mmio_device_manager
                .get_device(DeviceType::Virtio(TYPE_BLOCK), drive_id.as_str())
                .is_some());
                }

        // Use case 7: root block device is rw with flush enabled
        {
            let drive_id = String::from("root");
            let block_configs = vec![CustomBlockConfig::new(
                drive_id.clone(),
                true,
                None,
                false,
                CacheType::Writeback,
            )];
            let mut vmm = default_vmm();
            let mut cmdline = default_kernel_cmdline();
            insert_block_devices(&mut vmm, &mut cmdline, &mut event_manager, block_configs);
            assert!(cmdline_contains(&cmdline, "root=/dev/vda rw"));
            assert!(vmm
                .mmio_device_manager
                .get_device(DeviceType::Virtio(TYPE_BLOCK), drive_id.as_str())
                .is_some());
                }
    }

    #[test]
    fn test_attach_boot_timer_device() {
        let mut vmm = default_vmm();
        let request_ts = TimestampUs::default();

        let res = attach_boot_timer_device(&mut vmm, request_ts);
        assert!(res.is_ok());
        assert!(vmm
            .mmio_device_manager
            .get_device(DeviceType::BootTimer, &DeviceType::BootTimer.to_string())
            .is_some());
    }

    #[test]
    fn test_attach_balloon_device() {
        let mut event_manager = EventManager::new().expect("Unable to create EventManager");
        let mut vmm = default_vmm();

        let balloon_config = BalloonDeviceConfig {
            amount_mib: 0,
            deflate_on_oom: false,
            stats_polling_interval_s: 0,
        };

        let mut cmdline = default_kernel_cmdline();
        insert_balloon_device(&mut vmm, &mut cmdline, &mut event_manager, balloon_config);
        // Check if the vsock device is described in kernel_cmdline.
        #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
        assert!(cmdline_contains(
                &cmdline,
                "virtio_mmio.device=4K@0xd0000000:5"
        ));
    }

    #[test]
    fn test_attach_entropy_device() {
        let mut event_manager = EventManager::new().expect("Unable to create EventManager");
        let mut vmm = default_vmm();

        let entropy_config = EntropyDeviceConfig::default();

        let mut cmdline = default_kernel_cmdline();
        insert_entropy_device(&mut vmm, &mut cmdline, &mut event_manager, entropy_config);
        // Check if the vsock device is described in kernel_cmdline.
        #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
        assert!(cmdline_contains(
                &cmdline,
                "virtio_mmio.device=4K@0xd0000000:5"
        ));
    }

    #[test]
    fn test_attach_vsock_device() {
        let mut event_manager = EventManager::new().expect("Unable to create EventManager");
        let mut vmm = default_vmm();

        let mut tmp_sock_file = TempFile::new().unwrap();
        tmp_sock_file.remove().unwrap();
        let vsock_config = default_config(&tmp_sock_file);

        let mut cmdline = default_kernel_cmdline();
        insert_vsock_device(&mut vmm, &mut cmdline, &mut event_manager, vsock_config);
        // Check if the vsock device is described in kernel_cmdline.
        #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
        assert!(cmdline_contains(
                &cmdline,
                "virtio_mmio.device=4K@0xd0000000:5"
        ));
    }
}
