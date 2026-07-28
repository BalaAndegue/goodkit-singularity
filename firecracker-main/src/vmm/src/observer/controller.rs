use std::any::Any;
use std::collections::HashMap;
use std::ffi::CString;
use std::sync::mpsc::Receiver;
use std::sync::mpsc::Sender;
use std::sync::Arc;
use std::sync::Mutex;
use std::fs::File;
use utils::vm_memory::GuestMemoryMmap;
use crate::devices::virtio::obs_transporter::ObsTransporterDevice;
use crate::vmm_config::drive::BlockBuilder;
use std::fmt;
use super::obs_transport::utils::Response;
use super::probes::blk_probe::blk_probe::BlkProbe;
use super::probes::dummy_probe::dummy_probe::DummyProbe;
use super::probes::obs_conf_probe::obs_conf_probe::ObsConfProbe;
use super::utils::FdWrapper;
use super::utils::VcpuFdWrapper;
use super::vcpu_handler::utils::ObservationError;
use crate::observer::obs_transport::utils::Request;
/// Trait to apply on all observers
pub trait VMMObserverProbe: Send + Sync  {
    ///Method that send notification to the controller that an event has been caugh
    fn send(&mut self, event: u64);
    /// Function that starts the obbservation
    fn start_observation(&mut self);
    /// Stopping observation
    fn stop_observation(&mut self);
    /// This function n otifies the observer in guest for read data
    fn send_to_guest_observer(&mut self, value: u64);//We will need to add the required parameters in order to allow writing data to the ring buffer
    /// get name for debug purposes
    fn get_name(&self) -> &str;
    /// get probe id for identification
    fn get_probe_id(&self) -> u32;
    /// This function is called in order to handle a request from observer
    fn handle_request(&mut self, request: Request, mem: &GuestMemoryMmap) -> Result<Response, ObservationError>;
}

///This structure is here to represent the references to the observables in the VMM.
#[derive(Debug)]
pub struct InnerProbe {
    ///Target VM vcpus
    pub(crate) target_vcpus: Vec<VcpuFdWrapper>,
    /* ///Target memory 
    pub(crate) target_mem: Arc<Mutex<GuestMemoryMmap>>, */
    ///Target vcpu fds
    pub(crate) target_vfds : Vec<FdWrapper>
}

/// This structure creates all the observers that are going to be used. 
pub struct VMMProbeManager {
    //Here we setup the different gloval elements accessible from all the probes. 
    ///Structs to share with all probes
    pub(crate) inner: Arc<Mutex<InnerProbe>>,
    /// HashMap representing the probes
    pub(crate) probes: HashMap<u32,Box<dyn VMMObserverProbe>>,

}

unsafe impl Send for VMMProbeManager {}
unsafe impl Sync for VMMProbeManager {}

//TODO this will have to be added as a subscriber for events... in the builder function as the vmm and the vmobserver. 
impl VMMProbeManager {

    /// Creates a new observation controller
    pub fn new(
        mut target_vcpus: Vec<VcpuFdWrapper>,
        mut target_vfds: Vec<FdWrapper>,
       // target_mem: Arc<Mutex<GuestMemoryMmap>>
    ) -> Result<VMMProbeManager, ObservationError> {
        println!("[FIRECRACKER] creating observer controller");
        let probes: Vec<Box<dyn VMMObserverProbe>> = Vec::new();
        let probes = HashMap::new();
        //println!("[FIRECRACKER] IN PROBE MANAGER HERE IS THE VCPU FD VALUE {}", target_vcpus[0].to_fd().as_raw_fd());
        
        Ok(
            VMMProbeManager {
                inner: Arc::new(Mutex::new(InnerProbe { target_vcpus , /* target_mem, */ target_vfds})),
                probes,
            }
        )
    }

/*     ///This is to observe the registers. For the moment, it's all about syscalls. we can modify it to add parameters for other observables. 
    pub fn add_regs_observer(&mut self, vcpus: Vec<Arc<Mutex<KVMRunPtr>>>) ->  Result<(), ObservationError> {
        let event_syscalls =  EventFd::new(libc::EFD_NONBLOCK).map_err(ObservationError::EventFd)?;
        let registers: Box<dyn VMMObserverProbe> = Box::new(RegsObserver::new(vcpus, event_syscalls.try_clone().unwrap()));
        self.observer_register_probe(registers.get_probe_id(), registers, event_syscalls);
        //self.probes.push(registers);
        Ok(())
    } */

    ///This is to add a blk probe that just sends back the kvm_regs
    pub fn add_blk_probe(&mut self, target_block : &BlockBuilder, transporter: &Arc<Mutex<Box<ObsTransporterDevice>>>) -> Result<(), ObservationError> {
        let blk = Box::new(BlkProbe::new(target_block, transporter));
        self.observer_register_probe(blk.get_probe_id(), blk)
    }

    ///This is to add a dummy probe that just sends back the kvm_regs
    pub fn add_dummy_probe(&mut self) -> Result<(), ObservationError> {
        let dummy: Box<DummyProbe> = Box::new(DummyProbe::new());
        //self.probes.push(dummy);
        //self.event_fds.push(event);
        self.observer_register_probe(dummy.get_probe_id(), dummy)
    }



    ///This function is to add the obs conf probe
    pub fn add_obs_conf_probe_target_mem(&mut self, 
        sender: Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
        receiver : Option<Arc<Mutex<Receiver<Box<dyn Any + Send + Sync>>>>>,
        observer_to_api: Option<Arc<Mutex<Sender<u8>>>>,
        target_kernel_file : Option<File>,
        fc_white_list: Option<Vec<CString>>,
        symb_white_list: Option<Vec<String>>,
    ) -> Result<(), ObservationError> {
        let conf = Box::new(ObsConfProbe::new( self.inner.clone(), sender, receiver, observer_to_api, target_kernel_file,fc_white_list,symb_white_list));
        self.observer_register_probe(conf.get_probe_id(), conf)
    }

    /// starting observation on all probes.
    pub fn start_observation(&mut self) ->  Result<(), ObservationError> {
        for probe in self.probes.iter_mut() {
            probe.1.start_observation();
        }
        Ok(())
    }

    /// stopping observation on all probes.
    pub fn stop_observation(&mut self) ->  Result<(), ObservationError> {
        for probe in self.probes.iter_mut() {
            probe.1.stop_observation();
        }
        Ok(())
    }

    ///Register the probe, for it to be notified
    pub fn observer_register_probe(&mut self, probe_id: u32, probe: Box<dyn VMMObserverProbe>) -> Result<(), ObservationError> {
        if self.probes.contains_key(&probe_id){
            return Err(ObservationError::RegistrationFailedKeyExists);
        } else {
            self.probes.insert(probe_id, probe);
            return Ok(());
        }
       
    }

    ///unregister the probe to stop being notified 
    pub fn observer_unregister_probe(&mut self, probe_id: u32) {
        self.probes.remove(&probe_id);
    }

    ///Get a probe to have a handle on it's methods
    pub fn get_probe(&mut self, id:&u32) -> Option<&mut dyn VMMObserverProbe>{
        match self.probes.get_mut(id) {
            Some(probe) => Some(probe.as_mut()),
            None => None,
        }
    }

    /// Get the number of registered probes
    pub fn get_nb_probes(&self) -> usize {
        self.probes.len()
    }
}

impl fmt::Debug for VMMProbeManager {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        write!(f, "VMMProbeManager {{ probes : {:#?}}}", self.probes)
    }
}

// Implement Debug for types that implement MyTrait
impl std::fmt::Debug for dyn VMMObserverProbe {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        write!(f, "{:?}", self.get_name())
    }
}


impl Drop for VMMProbeManager {
    fn drop(&mut self) {
        for (_index, mut probe) in self.probes.drain() {
            probe.stop_observation();
            drop(probe);
        }
    }
}
/* 
#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::{Arc, Mutex};
    use event_manager::{Events, EventOps};
    use kvm_ioctls::VcpuFd;
    use utils::vm_memory::ByteValued;
    use std::os::unix::io::AsRawFd;
    struct MockProbe {
        probe_id: u32,
    }
    impl VMMObserverProbe for MockProbe {
        fn send(&mut self, _: u64) {}
        fn start_observation(&mut self) {}
        fn stop_observation(&mut self) {}
        fn send_to_guest_observer(&mut self, _: u64) {}
        fn get_name(&self) -> &str {
            "Mock Probe"
        }
        fn get_probe_id(&self) -> u32 {
            self.probe_id
        }
        fn handle_request(&mut self, _: Request) -> Result<Response, ObservationError> {
            Ok(Response::default())
        }
    }

    /// Test scenario: Creating a new VMMProbeManager.
    #[test]
    fn test_create_empty_probe_manager() {
        // Act
        let target_vcpus : Vec<&VcpuFd> = Vec::new();

        let vmm_probe_manager = VMMProbeManager::new(target_vcpus);
        // Assert
        assert!(vmm_probe_manager.is_ok());
    }

    // Tests pour la fonction add_dummy_probe

    /// Test scenario: Adding a probe to an empty VMMProbeManager and checking the size of the HashMap.
    #[test]
    fn test_add_probe_and_check_size() {
        // Arrange
        let target_vcpus : Vec<&VcpuFd> = Vec::new();

        let mut vmm_probe_manager = VMMProbeManager::new(target_vcpus).unwrap();
        let probe_id = 1;
        let mock_probe = Box::new(MockProbe { probe_id });
        // Assert
        assert_eq!(vmm_probe_manager.probes.len(), 0);
        // Act
        vmm_probe_manager.observer_register_probe(probe_id, mock_probe);
        // Assert
        assert_eq!(vmm_probe_manager.probes.len(), 1);
    }

    // Tests pour la fonction observer_register_probe

    /// Test scenario: Registering a probe with an existing ID.
    #[test]
    fn test_register_probe_existing_id() {
        // Arrange
        let target_vcpus : Vec<&VcpuFd> = Vec::new();

        let mut vmm_probe_manager = VMMProbeManager::new(target_vcpus).unwrap();
        let probe_id = 1;
        let dummy_probe = Box::new(DummyProbe::new(vec![]));
        let mock_probe = Box::new(MockProbe { probe_id });
        let _ = vmm_probe_manager.observer_register_probe(probe_id, dummy_probe);
        // Act
        let result = vmm_probe_manager.observer_register_probe(probe_id, mock_probe);
        println!("{:#?}", result);
        // Assert
        assert!(result.is_err_and(|e| {e.is_error_key_exists() /* ==  ObservationError::RegistrationFailedKeyExists */})); // Adding a probe with an existing ID should return None
    }

    // Tests pour la fonction observer_unregister_probe

    /// Test scenario: Unregistering a non-existent probe.
    #[test]
    fn test_unregister_nonexistent_probe() {
        let target_vcpus : Vec<&VcpuFd> = Vec::new();

        // Arrange
        let mut vmm_probe_manager = VMMProbeManager::new(target_vcpus).unwrap();
        let probe_id = 1;
        // Act
        vmm_probe_manager.observer_unregister_probe(probe_id);
        // Assert: No panic or error should occur
    }

    // Tests pour la fonction get_probe

    /// Test scenario: Getting a probe with a valid ID.
    #[test]
    fn test_get_probe_valid_id() {
        let target_vcpus : Vec<&VcpuFd> = Vec::new();

        // Arrange
        let mut vmm_probe_manager = VMMProbeManager::new(target_vcpus).unwrap();
        let probe_id = 1;
        let mock_probe = Box::new(MockProbe { probe_id });
        vmm_probe_manager.observer_register_probe(probe_id, mock_probe);
        // Act
        let probe = vmm_probe_manager.get_probe(&probe_id);
        // Assert
        assert!(probe.is_some());
    }

    /// Test scenario: Getting a probe with a non-existent ID.
    #[test]
    fn test_get_probe_nonexistent_id() {
        let target_vcpus : Vec<&VcpuFd> = Vec::new();

        // Arrange
        let mut vmm_probe_manager = VMMProbeManager::new(target_vcpus).unwrap();
        let probe_id = 1;
        // Act
        let probe = vmm_probe_manager.get_probe(&probe_id);
        // Assert
        assert!(probe.is_none());
    }

    /// Test scenario: Getting a probe with a null ID.
    #[test]
    fn test_get_probe_null_id() {
        let target_vcpus : Vec<&VcpuFd> = Vec::new();

        // Arrange
        let mut vmm_probe_manager = VMMProbeManager::new(target_vcpus).unwrap();
        let probe_id: u32 = 0;
        // Act
        let probe = vmm_probe_manager.get_probe(&probe_id);
        // Assert
        assert!(probe.is_none());
    }

    /// Test scenario: Getting a probe with a negative ID.
    #[test]
    fn test_get_probe_negative_id() {
        let target_vcpus : Vec<&VcpuFd> = Vec::new();

        // Arrange
        let mut vmm_probe_manager = VMMProbeManager::new(target_vcpus).unwrap();
        let probe_id: i32 = -1;
        // Act
        let probe = vmm_probe_manager.get_probe(&(probe_id as u32));
        // Assert
        assert!(probe.is_none());
    }

    // Tests pour la fonction start_observation

    /// Test scenario: Starting observation on an empty probe manager.
    #[test]
    fn test_start_observation_empty_manager() {
        let target_vcpus : Vec<&VcpuFd> = Vec::new();

        // Arrange
        let mut vmm_probe_manager = VMMProbeManager::new(target_vcpus).unwrap();
        // Act
        let result = vmm_probe_manager.start_observation();
        // Assert
        assert!(result.is_ok()); // Starting observation on an empty manager should succeed
    }

    // Tests pour la fonction stop_observation

    // Ajoutez les tests pour stop_observation ici
} */
