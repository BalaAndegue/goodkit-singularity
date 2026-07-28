use std::sync::Arc;
use std::sync::Mutex;
use std::thread::JoinHandle;
use kvm_bindings::kvm_run;
use kvm_bindings::kvm_regs;
use utils::vm_memory::GuestMemoryMmap;
use std::fmt;
use crate::observer::controller::VMMObserverProbe;
use crate::observer::obs_transport::utils::Request;
use crate::observer::obs_transport::utils::Response;
use crate::observer::probes_ids::OBSERVER_PROBE_TYPE_DUMMY;
use crate::observer::request_parser::get_probe_type;
use crate::observer::vcpu_handler::utils::ObservationError;

use super::probe_id::OBSERVER_PROBE_NAME_DUMMY;
use super::probe_id::REG_DUMMY_START_STREAM;
use super::probe_id::REG_DUMMY_STOP_STREAM;
use super::probe_id::REG_GET_DUMMY_CONTENT;




/// This structure is a wrapper on the pointer *mut kvm_run
pub struct KVMRunPtr(pub Arc<Mutex<*mut kvm_run>>);
unsafe impl Send for KVMRunPtr {}
unsafe impl Sync for KVMRunPtr {}

impl KVMRunPtr {
    /// Duplicate this pointer to kvm run
    pub fn duplicate(&mut self) -> Self {
        KVMRunPtr(self.0.clone())
    }
    /// get the inner kvm run
    pub fn get_kvm_run(&mut self) -> kvm_run {
        unsafe {
            **(self.0.lock().unwrap())
        }
    }
}


impl fmt::Debug for KVMRunPtr {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        unsafe {
            write!(f, "KVM RUN Registers {{ regs : {:?}, \n sregs: {:?} }}", (**self.0.lock().unwrap()).s.regs.regs, (**self.0.lock().unwrap()).s.regs.sregs)
        }
    }
}



#[derive(Debug)]
///Register observer. This encapsulate whatever we might need to do with the cpu registers
pub struct DummyProbe{
    pub(crate) regs: Arc<Mutex<Vec<kvm_regs>>>,
    pub(crate) vcpu_obs: Vec<JoinHandle<()>>,
    pub(crate) exit_evt: Arc<Mutex<bool>>
}

impl VMMObserverProbe for DummyProbe {

    fn send(&mut self, _event: u64) {
        //TODO implement
    }

    fn start_observation(&mut self) {

/* 
        for vcpu in self.vcpus.iter() {

            let vcpu_clone = vcpu.clone();
            let regs_clone = self.regs.clone();
            let exit_evt_clone = self.exit_evt.clone();

            let handle = std::thread::spawn(move || {
                let  count = 10;
                //let table_clone = syscall_table_arc.clone();
                //let exit_evt_clone = exit_evt_arc.clone();
                 {
                    println!("started watching vcpu {:#?}...",vcpu_clone.lock().unwrap().0);
                } 
                for index in 0..count {
                    //println!("############################## before");
                    //std::thread::sleep(std::time::Duration::from_nanos(1)); // Placeholder sleep for demonstration
    
                    unsafe {
                        let regs = vcpu_clone.lock().unwrap().get_kvm_run().s.regs.regs;
                        //println!("[FIRECRACKER] : the registers {:#?}", regs);
                    //TODO faire en sorte que ceci soit une constante et ensuite considerer aussi l'op code de sysenter. 
                        // Lock the syscalls vector before updating it
                        let mut regs_lock = regs_clone.lock().unwrap();
                        regs_lock.push(regs);
    
                    }
                    //println!("############################## after");

                    //TODO use a while loop
                    if *exit_evt_clone.lock().unwrap() == true {
                        println!("[FIRECRACKER] Stopping observing vcpu");
                        break;
                    }
                }
            });
    
                self.vcpu_obs.push(handle);
            } */

    }

     fn send_to_guest_observer(&mut self, _: u64) {
        /* //TODO here we will have to use the _ in order to distinguish which operation is going to be handled. 
        println!("Events sent to the observer");
            // Create a named binding for the clone to extend its lifetime
        let regs_clone = self.regs.clone();
        let mut regs_lock = regs_clone.lock().unwrap();

        // Create a Vec to store the drained syscalls
        let drained_regs: Vec<kvm_regs> = regs_lock.drain(..).collect();
        println!("Here are the regs : {:#?}", drained_regs); */
    }

    fn stop_observation(&mut self) {
        /* println!("[FIRECRACKER] Stopping observing vcpu function");

        *self.exit_evt.clone().lock().unwrap() = true; */
    }

    fn get_name(&self) -> &str {
        OBSERVER_PROBE_NAME_DUMMY
    }

    fn get_probe_id(&self) -> u32 {
        get_probe_type(OBSERVER_PROBE_TYPE_DUMMY)
    }

    fn handle_request(&mut self, request: Request, _: &GuestMemoryMmap) -> Result<Response, ObservationError>{
        match request.req_type {
            REG_DUMMY_START_STREAM => {
                Ok(Response::default())
            }
            REG_DUMMY_STOP_STREAM => {
                Ok(Response::default())
            }
            REG_GET_DUMMY_CONTENT => {
                /*let mut resp: Response = Response::default();
                let hello = "Hello World!\n";
                let payload = unsafe {hello.to_string().as_bytes_mut().as_mut_ptr()};
                //let mut payload = "Hello World!\n".to_string().as_bytes().as_mut_ptr();
                resp.payload = U8Ptr(payload);
                Ok(resp) */
                //println!("[FIRECRACKER] Getting content donnnnnnne");
                let mut resp: Response = Response::default();
                let hello = "Hello World!\0";
                let payload = hello.to_string().as_bytes().to_vec();
                resp.payload = payload;
                resp.payload_size = resp.payload.len() as u32;
                Ok(resp) 
            }
            _ => {
                return Err(ObservationError::RequestDoesNotExist);
            }
        }
        
    }

}


impl DummyProbe{

    ///This function creates a register observer
    pub fn new() -> Self {
        let regs = Arc::new(Mutex::new(Vec::new()));
        
        DummyProbe {
            regs,
            vcpu_obs: Vec::new(),
            exit_evt: Arc::new(Mutex::new(false)),
        }
    }
   
}

