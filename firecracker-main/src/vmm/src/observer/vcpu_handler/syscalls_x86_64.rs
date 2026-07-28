use std::collections::btree_map::Range;
use std::sync::Arc;
use std::sync::Mutex;
use std::sync::mpsc::Receiver;
use std::sync::mpsc::Sender;
use std::sync::mpsc::channel;
use std::thread::JoinHandle;
use event_observer::Subject;
use kvm_bindings::kvm_run;
use kvm_bindings::kvm_reg_list;
use kvm_bindings::kvm_regs;
use kvm_bindings::kvm_sregs;
use seccompiler::backend::TargetArch;
use utils::eventfd::EventFd;
use lazy_static::lazy_static;
use std::fmt;
use crate::observer::controller::VMMObserverProbe;
use crate::Vcpu;
use utils::vm_memory::GuestMemoryMmap;
use super::utils::OPCODE_INT0X80_OP;
use super::utils::OPCODE_SYSCALL_OP;
use super::utils::OPCODE_SYSENTER_OP;
use super::utils::SEND_SYSCALLS;
use super::utils::SyscallTable;


lazy_static! {
    /// syscall table
    pub static ref SYSCALL_TABLE : Arc<Mutex<SyscallTable>> = {
        let table = SyscallTable::new(TargetArch::x86_64);
        Arc::new(Mutex::new(table))
    };
}
const REGISTER_OBSERVER: &str = "Register probe";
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

///This is the representation of a syscall
#[repr(C)]
#[derive(Clone,Default,Debug)]
pub struct Syscall{
    pub(crate) name: String,
    pub(crate) op_code : u64,
    pub(crate) op1 : u64,
    pub(crate) op2 : u64,
    pub(crate) op3 : u64,
    pub(crate) op4 : u64,
    pub(crate) op5 : u64,
    pub(crate) op6 : u64
}


// Enum for events
#[derive(Clone,Debug)]
pub(crate) enum ObserverEvent {
    Syscall(Syscall),
}


#[derive(Debug)]
///Register observer. This encapsulate whatever we might need to do with the cpu registers
pub struct RegsObserver{
    pub(crate) vcpus: Vec<Arc<Mutex<KVMRunPtr>>>,
    //pub(crate) syscall_table: Arc<SyscallTable>,
    pub(crate) syscalls: Arc<Mutex<Vec<Syscall>>>,
    pub(crate) vcpu_obs: Vec<JoinHandle<()>>,
    pub(crate) syscall_events: EventFd,
    pub(crate) exit_evt: Arc<Mutex<bool>>
}

impl VMMObserverProbe for RegsObserver {
    fn send(&mut self, event: u64) {
        let _ = self.syscall_events.write(SEND_SYSCALLS);
    }

    fn start_observation(&mut self) {

        for vcpu in self.vcpus.iter() {

            let vcpu_clone = vcpu.clone();
            let syscalls_clone = self.syscalls.clone();
            let exit_evt_clone = self.exit_evt.clone();

            let handle = std::thread::spawn(move || {

                //let table_clone = syscall_table_arc.clone();
                //let exit_evt_clone = exit_evt_arc.clone();
                 {
                    println!("started watching vcpu {:#?}...",vcpu_clone.lock().unwrap().0);
                } 
                loop {
                    //println!("############################## before");
                    //std::thread::sleep(std::time::Duration::from_nanos(1)); // Placeholder sleep for demonstration
    
                    unsafe {
                        let regs = vcpu_clone.lock().unwrap().get_kvm_run().s.regs.regs;
                        //println!("[FIRECRACKER] : the registers {:#?}", regs);
                    //TODO faire en sorte que ceci soit une constante et ensuite considerer aussi l'op code de sysenter. 
                        if regs.rip == OPCODE_SYSCALL_OP || regs.rip == OPCODE_SYSENTER_OP || regs.rip == OPCODE_INT0X80_OP {
                            println!("[FIRECRACKER] here is the set of registers {:#?}", regs);
                            let syscall_name =  {
                                let table_clone =  SYSCALL_TABLE.clone();
                                let guard = table_clone.lock().unwrap();
                                guard.get_syscall_name(regs.rax as i64).unwrap().clone()
                            };
                            let syscall_entry = Syscall {
                                name: syscall_name,
                                op_code: regs.rax,
                                op1: regs.rdi,
                                op2: regs.rsi,
                                op3: regs.rdx,
                                op4: regs.r10,
                                op5: regs.r8,
                                op6: regs.r9,
                            };
                        
                            // Lock the syscalls vector before updating it
                            let mut syscalls_lock = syscalls_clone.lock().unwrap();
                            syscalls_lock.push(syscall_entry);
        
                            //regs_subject_clone.notify(ObserverEvent::Syscall(syscall_entry));
                        }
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
            }
    }

     fn send_to_guest_observer(&mut self, _: u64) {
        //TODO here we will have to use the _ in order to distinguish which operation is going to be handled. 
        println!("Events sent to the observer");
            // Create a named binding for the clone to extend its lifetime
        let syscalls_clone = self.syscalls.clone();
        let mut syscalls_lock = syscalls_clone.lock().unwrap();

        // Create a Vec to store the drained syscalls
        let drained_syscalls: Vec<Syscall> = syscalls_lock.drain(..).collect();
        println!("Here are the syscalls : {:#?}", drained_syscalls);
    }

    fn stop_observation(&mut self) {
        println!("[FIRECRACKER] Stopping observing vcpu function");

        *self.exit_evt.clone().lock().unwrap() = true;
    }

    fn get_name(&self) -> &str {
        REGISTER_OBSERVER
    }

    fn get_probe_id(&self) -> u32 {
        0
    }

    fn handle_request(&mut self, request: crate::observer::obs_transport::utils::Request,mem: &GuestMemoryMmap) -> Result<crate::observer::obs_transport::utils::Response, super::utils::ObservationError> {
        Ok(crate::observer::obs_transport::utils::Response::default())
    }
}


impl RegsObserver{
    ///This function creates a register observer
    pub fn new(vcpus: Vec<Arc<Mutex<KVMRunPtr>>>, syscall_events:EventFd) -> Self {
        let syscalls = Arc::new(Mutex::new(Vec::new()));
        
        RegsObserver {
            vcpus,
            syscalls,
            vcpu_obs: Vec::new(),
            syscall_events,
            exit_evt: Arc::new(Mutex::new(false)),
        }
    }
    /// Init syscalls
	pub fn initialize_syscalls(&mut self) {
	    //let regs_subject_clone = self.regs_subject.clone();

/* 	    for vcpu in self.vcpus.iter() {
		let vcpu_clone = Arc::clone(vcpu);
        let syscalls_clone = Arc::clone(&self.syscalls);

		let handle = std::thread::spawn(move || {
            
            {
                println!("started watching vcpu {}...",vcpu_clone.lock().unwrap().kvm_vcpu.index);
            }
		    loop {
		        std::thread::sleep(std::time::Duration::from_millis(10)); // Placeholder sleep for demonstration

		        let regs = vcpu_clone.lock().unwrap().kvm_vcpu.fd.get_kvm_run().s.regs.regs;
			//TODO faire en sorte que ceci soit une constante et ensuite considerer aussi l'op code de sysenter. 
		        if regs.rip == OPCODE_SYSCALL_OP || regs.rip == OPCODE_SYSENTER_OP {
		            let syscall_name = self.syscall_table.get_syscall_name(regs.rax as i64).unwrap();
		            let syscall_entry = Syscall {
		                name: syscall_name.as_str(), // Clone the string
		                op_code: regs.rax,
		                op1: regs.rdi,
		                op2: regs.rsi,
		                op3: regs.rdx,
		                op4: regs.r10,
		                op5: regs.r8,
		                op6: regs.r9,
		            };
				
		            // Lock the syscalls vector before updating it
		            let mut syscalls_lock = syscalls_clone.lock().unwrap();
		            syscalls_lock.push(syscall_entry);

		            //regs_subject_clone.notify(ObserverEvent::Syscall(syscall_entry));
		        }
		    }
		});

		    self.vcpu_obs.push(handle);
	    }
        let index = 0;
	    // Start a new thread to listen to SyscallEvents and update syscalls vector
	    let syscalls_clone = Arc::clone(&self.syscalls);
	    std::thread::spawn(move || {
            for event in regs_subject_clone.iter() {
                match event {
                    ObserverEvent::Syscall(syscall_entry) => {
                        // Lock the syscalls vector before updating it
                        let mut syscalls_lock = syscalls_clone.lock().unwrap();
                        syscalls_lock.push(syscall_entry);
                        println!("Here is the registered syscall {} : {:#?} ",index, syscall_entry);
                        // Check if the vector has reached a size of 10, then send the event to the observer
                        if syscalls_lock.len() == 10 {
                            // TODO: 10 est une valeur arbitraire ici mais en gros envoyer à l'observeur en drainant jusq'à cette taille. (c'est à dire retirer du vec 
                        }
                    }
                }
            }
	    }); */
	}
    /*pub fn new(vcpus: Vec<Arc<Mutex<Vcpu>>>) -> Self {
        let syscall_table = SyscallTable::new(TargetArch::x86_64);
        //TODO spawn threads corresponding to each vcpu 
        //in each thread we will loop in order to get the dfferent executed syscalls. so the observer will be the kv_run structure
        //TO DETECT A SYSCALL, INSPECT THE CPU REGISTERS TO DETECT THE OPCODE AND THEN GET THE REGUSTER DATAS. CREATE A kvm_regs variable to compare the current state to the old read state
        //when a syscall is detected, it will build a syscall object and notify the observer. The observer is the regsObserver. so impl RegsObserver for the 
        //syscall event will add the syscall to the syscalls vec (we will send it to obs later). don't forget to create an event enum with only the syscallEvent for the moment
        //
        
                let syscall_table = SyscallTable::new(TargetArch::x86_64);
        let mut vcpu_obs = Vec::new();

        for vcpu in vcpus.iter() {
            let vcpu_clone = Arc::clone(vcpu);

            let handle = thread::spawn(move || {
                loop {
                    // TODO: Replace the sleep with the actual logic to detect syscalls
                    // Use vcpu_clone to access the Vcpu instance and retrieve register information
                    thread::sleep(Duration::from_millis(100)); // Placeholder sleep for demonstration

                    let regs = vcpu_clone.lock().unwrap().kvm_vcpu.fd.get_kvm_run().s.regs.regs;
                    
                    // Detect syscall based on your condition (e.g., opcode check)
                    if regs.rip == 0x0F05 {
                        // Get syscall information and update the syscalls vector
                        let syscall_name = syscall_table.get_syscall_name(regs.rax as i64).unwrap();
                        let syscall_entry = Syscall {
                            name: syscall_name.as_str(),
                            op_code: regs.rax,
                            op1: regs.rdi,
                            op2: regs.rsi,
                            op3: regs.rdx,
                            op4: regs.r10,
                            op5: regs.r8,
                            op6: regs.r9,
                        };

                        // Lock the syscalls vector before updating it
                        let mut syscalls_lock = vcpu_clone.lock().unwrap();
                        syscalls_lock.syscalls.push(syscall_entry);
                    }
                }
            });

            vcpu_obs.push(handle);
        }

        RegsObserver {
            vcpus,
            syscall_table,
            syscalls: Vec::new(),
            vcpu_obs,
        }
         
        RegsObserver {
            vcpus,
            syscall_table,
            syscalls: Vec::new(),
            vcpu_obs: todo!(),
        }
    }*/
    //we need to capture sysenter and sysexit for 32bits and syscall an sysret for 64 bits
    /*
    Op code for SYSCALL : 0F05
    OPERANDS : 
    op 1, op 2, op 3, op 4, op 5, op 6
    The syscalls can have up to six arguments
    look a the kernel documentation at arch/x86/entry/entry_64.S

    Registers on entry:
    * rax  system call number
    * rcx  return address
    * r11  saved rflags (note: r11 is callee-clobbered register in C ABI)
    * rdi  arg0
    * rsi  arg1
    * rdx  arg2
    * r10  arg3 (needs to be moved to rcx to conform to C ABI)
    * r8   arg4
    * r9   arg5
    * (note: r12-r15, rbp, rbx are callee-preserved in C ABI
    */
    ///This function polls the registers and build a syscall object
     pub fn syscalls_poll_one(&mut self, id: usize){
        let regs = self.poll_generic_regs_one(id);
        //Get the op code to see if it's the ssycall operation.
        if regs.rip == 0x0F05 {
            //we are in a syscall
/*             let syscall_name = unsafe {
                SYSCALL_TABLE.clone().lock().unwrap().get_syscall_name(regs.rax as i64).unwrap()
            }; */
            let syscall_name = unsafe {
                let table_clone =  SYSCALL_TABLE.clone();
                let guard = table_clone.lock().unwrap();
                guard.get_syscall_name(regs.rax as i64).unwrap().clone()
            };
            self.syscalls.lock().unwrap().push(Syscall {
                name: syscall_name,
                op_code: regs.rax,
                op1: regs.rdi,
                op2: regs.rsi,
                op3: regs.rdx,
                op4: regs.r10,
                op5: regs.r8,
                op6: regs.r9,
            });
        }
    }
    
    ///This function polls the generic registers
    pub fn poll_generic_regs(&mut self, vcpus : Vec<u32>) -> Vec<kvm_regs> {
        vcpus.iter().map(
            |id| {
                let vcpu = self.vcpus.get_mut(*id as usize).unwrap();
                unsafe {
                    let regs = vcpu.clone().lock().unwrap().get_kvm_run().s.regs.regs;
                    regs
                }
                //vcpu.kvm_vcpu.fd.get_regs().unwrap()
            }
        ).collect()
    }
     ///This function polls the special registers
     pub fn poll_special_regs(&mut self, vcpus : Vec<u32>) -> Vec<kvm_sregs> {
        vcpus.iter().map(
            |id| {
                let vcpu = self.vcpus.get_mut(*id as usize).unwrap();
                unsafe {
                    let regs =  vcpu.clone().lock().unwrap().get_kvm_run().s.regs.sregs;
                    regs
                }
                //vcpu.kvm_vcpu.fd.get_regs().unwrap()
            }
        ).collect()
    }
    ///This function polls the generic registers for one vcpu
    pub fn poll_generic_regs_one(&mut self, id: usize) -> kvm_regs{
        let vcpu = self.vcpus.get_mut(id).unwrap();
        unsafe {
            let regs =  vcpu.clone().lock().unwrap().get_kvm_run().s.regs.regs;
            regs
        }
    }
}

/* impl MutEventSubscriber for RegsObserver {
    /// Handle a read event (EPOLLIN).
    fn process(&mut self, event: Events, _: &mut EventOps) {
       let source = event.fd();
       let event_set = event.event_set();

       if source == self.vcpus_exit_evt.as_raw_fd() && event_set == EventSet::IN {
           // Exit event handling should never do anything more than call 'self.stop()'.
           let _ = self.vcpus_exit_evt.read();

           let mut exit_code = None;
           // Query each vcpu for their exit_code.
           for handle in &self.vcpus_handles {
               match handle.response_receiver().try_recv() {
                   Ok(VcpuResponse::Exited(status)) => {
                       exit_code = Some(status);
                       // Just use the first encountered exit-code.
                       break;
                   }
                   Ok(_response) => {} // Don't care about these, we are exiting.
                   Err(TryRecvError::Empty) => {} // Nothing pending in channel
                   Err(err) => {
                       panic!("Error while looking for VCPU exit status: {}", err);
                   }
               }
           }
           self.stop(exit_code.unwrap_or(FcExitCode::Ok));
       } else {
           error!("Spurious EventManager event for handler: VMObserver");
       }
   }
   
   fn init(&mut self, ops: &mut EventOps) {
       if let Err(err) = ops.add(Events::new(&self.vcpus_exit_evt, EventSet::IN)) {
           error!("Failed to register observer exit event: {}", err);
       }
   }
}
 */

//TODO FOLLOW THE REGS AND SREGS IN KVM RUN, IN KVM AND SEE IF THEY ARE AVAILABLE IN THE KVM RUN IN USERSPACE. START FROM KVM RUN IN IOCTL. 
//NORMALLY THAT IOCTL SAYS THAT KVM RUN IS TAKEN FROM THE MMAP. DONE IN USERSPACE SO IT SHOULD BE AVAILABLE.
//LOOK AT THE IOCTL, SEE THE S PARAMETER (s attribute in kvm run). look the function store_regs in arch/ww86/kvm/x86.c store registers.
//Look at the function : kvm_arch_vcpu_ioctl_run in arch/x86/kvm/x86.c

//l'attribut s dans kvm_run est struct kvm_sync_regs qui conient regs avec kvm_regs regs, kvm_sregs sregs et kvm_vcpu_events events comme attributs. 
//lire donc aussi l'ioctl get regs et getsregs pour voir d'ou on tient ces valeurs et ainsi voir si on peut avoir cela depuis le mmap.