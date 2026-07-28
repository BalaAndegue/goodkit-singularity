use std::any::Any;
use std::ffi::CString;
use std::fs::File;
use std::str::FromStr;
use std::sync::Arc;
use std::sync::Mutex;
use std::sync::mpsc::Receiver;
use std::sync::mpsc::Sender;
use crate::builder::parse_symbol_table_raw;
use crate::observer::obs_transport::utils::ObserverLogUnit;
use crate::observer::probes::obs_conf_probe::probe_id::REQUEST_LOG_IN_VMM_TERMINAL;
use crate::observer::probes::obs_conf_probe::probe_id::REQUEST_TARGET_REBOOT;
use crate::observer::utils::FuncWhitelist;
use crate::observer::utils::SymbolTableRaw;
use crate::observer::utils::SymbolsAddrs;
use crate::observer::utils::SymbolsSize;
use utils::vm_memory::Bytes;
use utils::vm_memory::GuestAddress;
use utils::vm_memory::GuestMemory;
use utils::vm_memory::GuestMemoryMmap;

use crate::observer::controller::InnerProbe;
use crate::observer::controller::VMMObserverProbe;
use crate::observer::obs_transport::utils::{Request,Response, RingBufferAddr};
use crate::observer::probes_ids::OBSERVER_PROBE_TYPE_CONF;
use crate::observer::request_parser::get_probe_type;
use crate::observer::vcpu_handler::utils::ObservationError;
use utils::vm_memory::ByteValued;
use super::probe_id::REQ_SETUP_SYMBOLS_TABLE;
use super::probe_id::REQ_SETUP_TARGET_MEMORY;
use super::probe_id::{OBSERVER_PROBE_NAME_CONF,REQ_SETUP_SECOND_EPT};


/* 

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
 */


//#[derive(Debug)]
/// todo doc
pub struct ObsConfProbe{
///Register observer. This encapsulate whatever we might need to do with the cpu registers
    pub(crate) code_buffer_addr: Option<RingBufferAddr>,
    pub(crate) data_buffer_addr: Option<RingBufferAddr>,
    pub(crate) sender: Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
    pub(crate) receiver: Option<Arc<Mutex<Receiver<Box<dyn Any + Send + Sync>>>>>,
    pub(crate) observer_to_api: Option<Arc<Mutex<Sender<u8>>>>,
    pub(crate) parent: Arc<Mutex<InnerProbe>>,
    pub(crate) symbol_table: Option<SymbolTableRaw>,
    pub(crate) target_kernel_file: Option<File>,
    pub(crate) fc_white_list: Option<Vec<CString>>,
    pub(crate) symb_white_list: Option<Vec<String>>,
}

impl VMMObserverProbe for ObsConfProbe {
    fn send(&mut self, event: u64) {}

    fn start_observation(&mut self) {}

     fn send_to_guest_observer(&mut self, _: u64) {}

    fn stop_observation(&mut self) {}

    fn get_name(&self) -> &str {
        OBSERVER_PROBE_NAME_CONF
    }

    fn get_probe_id(&self) -> u32 {
        get_probe_type(OBSERVER_PROBE_TYPE_CONF)
    }
    
    fn handle_request(&mut self, request: Request, mem: &GuestMemoryMmap) -> Result<Response, ObservationError>{
        /* Err(ObservationError::ErrorHandlingRequest) */

        // todo better err handling ?
        match request.req_type {
            REQ_SETUP_TARGET_MEMORY => {
                let mut resp: Response = Response::default();
                let payload: Vec<u8>;
                {                    
                    let  kernel = self.target_kernel_file.as_mut().unwrap();
                    let symbol_tables = parse_symbol_table_raw(kernel).unwrap();
                     
                    let symbol_sizes = SymbolsSize {
                        symbol_names_size: symbol_tables.strings_size,
                        symbol_table_size: symbol_tables.symbols_size
                    };
                    self.symbol_table = Some(symbol_tables);
                    println!("[FIRECRACKER] Here are the symbols sizes{:#?}", symbol_sizes);
                    payload = symbol_sizes.symbols_size_to_vec();
                }

                resp.payload = payload;
                resp.payload_size = resp.payload.len() as u32;
                Ok(resp) 

            },
            REQ_SETUP_SYMBOLS_TABLE => {
                //this will write to the guest memory the symbols table and the symbol table strings
                let mut resp: Response = Response::default();
                let symb_addrs : SymbolsAddrs ;
                let symbol_table = self.symbol_table.as_mut().ok_or(ObservationError::ErrorHandlingRequest)?;

                // apply security policy by exporting only needed symbol we strip it
                if let Some(whitelist) = self.symb_white_list.clone(){ //expensive
                    symbol_table.filter(whitelist);
                } 
                

                symb_addrs = mem.read_obj::<SymbolsAddrs>(request.payload).expect("Error reading object");
                println!("[FIRECRACKER] Here are the symbols addresses {:#?}", symb_addrs);
                //now write the symbol table in symb.addrs.symbol_table_addr and the symbol names in symb.addrs.symbol_names_addr in the mem object

                let symbol_table_size = symbol_table.symbols_size;
                let symbol_table_strings_size = symbol_table.strings_size;
                let symbol_table_addr = symb_addrs.symbol_table_addrs;
                let symbol_table_strings_addr = symb_addrs.symbol_names_addrs;
                let symbol_table_slice = mem.get_slice(GuestAddress(symbol_table_addr), symbol_table_size as usize);
                
                symbol_table_slice.or(Err(ObservationError::ErrorHandlingRequest))?.copy_from(symbol_table.symbols.as_slice());
                //write the symbol table strings
                let symbol_table_strings_slice = mem.get_slice(GuestAddress(symbol_table_strings_addr), symbol_table_strings_size as usize);
                if symbol_table_strings_slice.is_err() {
                    return Err(ObservationError::ErrorHandlingRequest);
                }
                //symbol_table_strings_slice.unwrap().copy_from(symbol_table_strings_raw.as_slice());
                //do a loop to copy the strings into the slice 
                let mut offset = symbol_table.symbols[0].name_offset;
                for i in 0..symbol_table.symbols_names.len() {
                    let slice = mem.get_slice(GuestAddress(symbol_table_strings_addr + offset as u64), symbol_table.symbols_names[i].as_bytes().len());
                    //print!("{}", symbol_table.symbols_names[i]);
                    if slice.is_err() {
                        return Err(ObservationError::ErrorHandlingRequest);
                    }
                    slice.unwrap().copy_from(symbol_table.symbols_names[i].as_bytes());
                    offset += symbol_table.symbols_names[i].as_bytes().len() as u32;
                }
                println!("[FIRECRACKER] Symbol table written to guest memory final offset {:#?}", offset);
                //send the response
                let hello: i32 = 0;
                let payload = hello.as_slice().to_vec();
                resp.payload = payload;
                resp.payload_size = resp.payload.len() as u32;
                Ok(resp)

            }, 
            REQ_SETUP_SECOND_EPT => {
                //TODO call this only if VMFUNC is available on system
                let mut arrays: [RingBufferAddr;2] = [
                    RingBufferAddr {
                        ring_struct_addr: 1,
                        data_array_addr: 1,
                        nb_data_pages: 1,
                    };2
                ];
                let arr_addr = mem.get_slice(request.payload, request.payload_size as usize);
                if arr_addr.is_err() {
                    return Err(ObservationError::ErrorHandlingRequest);
                }
                let a = arr_addr.unwrap().copy_to(&mut arrays);
                //building mappings
                //getting hva
                //let a = mem.get_host_address(GuestAddress(arrays[0].ring_struct_addr)).expect("Error getting host address code 1")  as u64;
                arrays[0].ring_struct_addr = mem.get_host_address(GuestAddress(arrays[0].ring_struct_addr)).expect("Error getting host address code 1") as u64;
                arrays[1].ring_struct_addr = mem.get_host_address(GuestAddress(arrays[1].ring_struct_addr)).expect("Error getting host address code 2") as u64;
                arrays[0].data_array_addr = mem.get_host_address(GuestAddress(arrays[0].data_array_addr)).expect("Error getting host address data 1") as u64;
                arrays[1].data_array_addr = mem.get_host_address(GuestAddress(arrays[1].data_array_addr)).expect("Error getting host address data 2") as u64;
                //getting the hpa TODOOOOOOOOOOOOO
                //let req = kvm_vcpu_setup_mappings();
                //for vcpu in self.parent.clone().lock().unwrap().target_vcpus.iter_mut() {
                self.sender
                .as_ref()
                .unwrap()
                .lock()
                .unwrap()
                .send(Box::new(arrays) as Box<dyn Any + Send + Sync>).expect("Error sending ring buffers to target region"); 
            
                /* for vcpu in self.parent.clone().lock().unwrap().target_vfds.iter() {
                    println!("[FIRECRACKER] SENDING IOCTL TO VCPU !");
                    let c = unsafe {ioctl_with_ref(vcpu, req, &arrays)};
                    if c < 0 {
                        println!("[FIRECRACKER] ERROR ON IOCTL !");
                        return Err(ObservationError::ErrorHandlingRequest);
                    }
                } */
                //send an ioctl to kvm to all the vcpus.
                //TODO ACCESS THE CONTENT OF PARENT HERE
                let mut resp: Response = Response::default();
                let hello: i32 = 0;
                let payload = hello.as_slice().to_vec();
                resp.payload = payload;
                resp.payload_size = resp.payload.len() as u32;
                Ok(resp)
            },
            REQUEST_LOG_IN_VMM_TERMINAL  => {
                let mut log: ObserverLogUnit = ObserverLogUnit { start_addr: 0, size: 0, capacity: 0 };

                println!("[FIRECRACKER] Here is data in log before {:#?}", log);

                log = mem.read_obj::<ObserverLogUnit>(request.payload).expect("Error reading object");
                println!("[FIRECRACKER] Here is the address of the module in target from observer {:#?}", log);
                let mut resp: Response = Response::default();
                let hello: i32 = 0;
                let payload = hello.as_slice().to_vec();
                resp.payload = payload;
                resp.payload_size = resp.payload.len() as u32;
                Ok(resp)
            },
            REQUEST_TARGET_REBOOT  => {
                
                println!("[FIRECRACKER] Trying to reboot target OS using sender {}",self.observer_to_api.is_some());
                
                self.observer_to_api.as_ref().unwrap().lock().unwrap().send(0).expect("Error sending reboot request to API");
                let mut resp: Response = Response::default();
                let hello: i32 = 0;
                let payload = hello.as_slice().to_vec();
                resp.payload = payload;
                resp.payload_size = resp.payload.len() as u32;
                Ok(resp)
            },
            REQUEST_SETUP_ALLOWED_FUNCTION => {
                println!("[FIRECRACKER] Sercurity setup received");
                let err = ObservationError::ErrorHandlingRequest;
                // this will take memory region given by observer and use it to write all allowed function
                let mut resp: Response = Response::default();
                let def = &vec![CString::new("BYPASS").unwrap()];
                let allow_fc_name = self.fc_white_list.as_ref().unwrap_or(def);

                let white_list = mem.read_obj::<FuncWhitelist>(request.payload).expect("Error reading object");
                println!("[FIRECRACKER] Sercurity received: addr: {} size: {}",white_list.addr,white_list.size);
                
                
                let guest_whitelist = mem
                    .get_slice(GuestAddress(white_list.addr), white_list.size as usize)
                    .or(Err(err))?; 
                println!("[FIRECRACKER] Sercurity access to mem slice guest_whitelist");

                let mut offset = 0;
                for func in allow_fc_name {
                    let bytes_str = func.as_bytes_with_nul();
                    guest_whitelist.offset(offset).or(Err(err))?.copy_from(bytes_str);
                    offset += bytes_str.len();
                }

                println!("REQ from REQUEST_SETUP_ALLOWED_FUNCTION: {:?}",guest_whitelist);
                // TODO better handling => send error to observer ?
                resp.payload = vec![];
                resp.payload_size = 0;
                Ok(resp)
            }
            _ => {
                dbg!("lol malformed packet");
                return Err(ObservationError::RequestDoesNotExist);
            }
        }
        /* let parent_clone = self.parent.clone();
        let mut locked_parent = parent_clone.lock().unwrap();
        {
            //TODO Lock and perform target guest operations in this scope to avoid deadlocks
            let target_mem  = &*locked_parent.target_mem.lock().unwrap();

        }               
        match request.req_type {

            REQ_SETUP_SECOND_EPT => {
               let mut arrays: [RingBufferAddr;2] = [
                RingBufferAddr {
                    ring_struct_addr: 1,
                    data_array_addr: 1,
                    nb_data_pages: 1,
                };2
               ];

               let arr_addr = mem.get_slice(request.payload, request.payload_size as usize);
               if arr_addr.is_err() {
                return Err(ObservationError::ErrorHandlingRequest);
               }
               
               println!("[FIRECRACKER] Here is data in array before {:#?}", arrays);
               let a = arr_addr.unwrap().copy_to(&mut arrays);
               println!("[FIRECRACKER] Here is the size copied {:#?}", a);
               println!("[FIRECRACKER] Here is data in array after {:#?}", arrays);

               //building mappings
               //getting hva
   
               //let a = mem.get_host_address(GuestAddress(arrays[0].ring_struct_addr)).expect("Error getting host address code 1")  as u64;
               arrays[0].ring_struct_addr = mem.get_host_address(GuestAddress(arrays[0].ring_struct_addr)).expect("Error getting host address code 1") as u64;
               arrays[1].ring_struct_addr = mem.get_host_address(GuestAddress(arrays[1].ring_struct_addr)).expect("Error getting host address code 2") as u64;
               arrays[0].data_array_addr = mem.get_host_address(GuestAddress(arrays[0].data_array_addr)).expect("Error getting host address data 1") as u64;
               arrays[1].data_array_addr = mem.get_host_address(GuestAddress(arrays[1].data_array_addr)).expect("Error getting host address data 2") as u64;

               //getting the hpa TODOOOOOOOOOOOOO
               let req = kvm_vcpu_setup_mappings();

               //for vcpu in self.parent.clone().lock().unwrap().target_vcpus.iter_mut() {
               for vcpu in locked_parent.target_vfds.iter() {
               println!("[FIRECRACKER] SENDING IOCTL TO VCPU !");
                    let c = unsafe {ioctl_with_ref(vcpu, req, &arrays)};
                    if c < 0 {
                        println!("[FIRECRACKER] ERROR ON IOCTL !");

                        return Err(ObservationError::ErrorHandlingRequest);
                    } 
               }
               
               println!("[FIRECRACKER] ioctls sent");

               //send an ioctl to kvm to all the vcpus.

               //TODO ACCESS THE CONTENT OF PARENT HERE 

                let mut resp: Response = Response::default();
                let hello: i32 = 0;
                let payload = hello.as_slice().to_vec();
                resp.payload = payload;
                resp.payload_size = resp.payload.len() as u32;
                Ok(resp) 
            }
            _ => {
                return Err(ObservationError::RequestDoesNotExist);
            }
        } */
        
    }
}


impl ObsConfProbe{

    ///This function creates a register observer
    pub fn new(parent: Arc<Mutex<InnerProbe>>, 
        sender : Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
        receiver : Option<Arc<Mutex<Receiver<Box<dyn Any + Send + Sync>>>>>,
        observer_to_api: Option<Arc<Mutex<Sender<u8>>>>,
        target_kernel_file: Option<File>,
        fc_white_list:Option<Vec<CString>>,
        symb_white_list:Option<Vec<String>>
    ) -> Self {
        println!("[FIRECRACKER] Observer config probe initialzation... ");
        ObsConfProbe {
            code_buffer_addr: None,
            data_buffer_addr: None,
            parent,
            sender,
            receiver,
            observer_to_api,
            symbol_table: None,
            target_kernel_file: target_kernel_file,
            fc_white_list,
            symb_white_list,
        }
    }
   
}
