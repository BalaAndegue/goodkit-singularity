use std::collections::VecDeque;
use std::sync::Arc;
use std::sync::Mutex;
use kvm_bindings::kvm_run;
use utils::vm_memory::GuestMemoryMmap;
use virtio_gen::virtio_blk::VIRTIO_BLK_T_FLUSH;
use virtio_gen::virtio_blk::VIRTIO_BLK_T_GET_ID;
use virtio_gen::virtio_blk::VIRTIO_BLK_T_IN;
use virtio_gen::virtio_blk::VIRTIO_BLK_T_OUT;
use std::fmt;
use crate::devices::virtio;
use crate::devices::virtio::obs_transporter::requests::VirtioProbeOutputStream;
use crate::devices::virtio::obs_transporter::ObsTransporterDevice;
use crate::devices::virtio::Request as VirtioRequest;
use crate::devices::virtio::RequestType;
use crate::observer::controller::VMMObserverProbe;
use crate::observer::obs_transport::utils::Request;
use crate::observer::obs_transport::utils::Response;
use crate::observer::probes_ids::OBSERVER_PROBE_TYPE_BLK;
use crate::observer::request_parser::get_probe_type;
use crate::observer::vcpu_handler::utils::ObservationError;
use crate::vmm_config::drive::BlockBuilder;

use super::probe_id::OBSERVER_PROBE_NAME_BLK;
use super::probe_id::REG_BLK_START_STREAM;
use super::probe_id::REG_BLK_STOP_STREAM;
use super::probe_id::REG_FLUSH_BLK;
use super::probe_id::REG_POP_REQ_QUEUE;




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

/// Structure that represent a response from the probe to the Linux frontend driver
#[derive(Debug)]
struct BlkProbeResponse {
    r#type: RequestType, // the type of the virtio operation
    sector : u64, // the id of the first disk sector (of 512B) concerned
    size : u32, // the size of the operation in bytes (must be a multiple of 512B)
    disk_id : u32, // the Firecracker id of the disk concerned
}

impl BlkProbeResponse {

    /// Create a new BlkProbeResponse from a virtio request and the disk id
    pub fn from(disk_id : u32, virtio_req : VirtioRequest) -> BlkProbeResponse {
        BlkProbeResponse {
            r#type : virtio_req.r#type,
            sector : virtio_req.sector,
            size : virtio_req.data_len,
            disk_id
        }
    }

    /// Returns a vec with the response expected by the Linux kernel
    /// the struct expected is:
    ///
    /// type blk_probe_response {
    ///   le32 type; -- the type of the virtio operation
    ///   le64 sector; -- the id of the first disk sector (of 512B) concerned
    ///   le32 size; -- the size of the operation in bytes (must be a multiple of 512B)
    ///   le32 disk_id; -- the Firecracker id of the disk concerned
    /// }
    pub fn to_blk_probe_response_vec(&self) -> Vec<u8> {
        let iter_type = match self.r#type {
            RequestType::In => VIRTIO_BLK_T_IN,
            RequestType::Out => VIRTIO_BLK_T_OUT,
            RequestType::Flush => VIRTIO_BLK_T_FLUSH,
            RequestType::GetDeviceID => VIRTIO_BLK_T_GET_ID,
            RequestType::Unsupported(_) => 255, // Random value because unsupported is not in the
                                                // virtio spec
        }.to_le_bytes().into_iter();
        let iter_sector = self.sector.to_le_bytes().into_iter();
        let iter_size = self.size.to_le_bytes().into_iter();
        let iter_disk_id = self.disk_id.to_le_bytes().into_iter();

        iter_type.chain(iter_sector).chain(iter_size).chain(iter_disk_id).collect()
    }

}

/// Max length of the request queue buffer
//const REQUEST_QUEUE_MAX_LEN : usize = 1000000;

#[derive(Debug)]
///Register observer. This encapsulate whatever we might need to do with the cpu registers
pub struct BlkProbe {
    req_queue: Arc<Mutex<VecDeque<BlkProbeResponse>>>,
    output_stream: Arc<Mutex<VirtioProbeOutputStream>>,
}

impl VMMObserverProbe for BlkProbe {

    fn send(&mut self, _ : u64) {
    }

    fn start_observation(&mut self) {
    }

    fn send_to_guest_observer(&mut self, _: u64) {
    }

    fn stop_observation(&mut self) {
    }

    fn get_name(&self) -> &str {
        OBSERVER_PROBE_NAME_BLK
    }

    fn get_probe_id(&self) -> u32 {
        get_probe_type(OBSERVER_PROBE_TYPE_BLK)
    }

    fn handle_request(&mut self, request: Request, _ : &GuestMemoryMmap) -> Result<Response, ObservationError>{
        match request.req_type {
            REG_BLK_START_STREAM => {
                Ok(Response::default())
            }
            REG_BLK_STOP_STREAM => {
                Ok(Response::default())
            }
            REG_FLUSH_BLK => {
                let mut output_stream = self.output_stream.lock().expect("BLK_PROBE - cannot lock output_stream");
                output_stream.flush().expect("BLK_PROBE - failed to commit_current");
                Ok(Response::default())
            }
            REG_POP_REQ_QUEUE => {
                let mut resp: Response = Response::default();
                let mut req_queue = self.req_queue.lock().or_else(|_| { Err(ObservationError::ErrorHandlingRequest) })?;
                let req = match req_queue.pop_front() {
                    Some(x) => x,
                    None => return Err(ObservationError::ErrorHandlingRequest),
                };
                resp.payload = req.to_blk_probe_response_vec();
                resp.payload_size = resp.payload.len() as u32;
                Ok(resp) 
            }
            _ => {
                return Err(ObservationError::RequestDoesNotExist);
            }
        }
    }

}

impl BlkProbe{

    ///This function creates a register observer
    pub fn new(target_block : &BlockBuilder, transporter: &Arc<Mutex<Box<ObsTransporterDevice>>>) -> BlkProbe {
        {

        let req_queue : Arc<Mutex<VecDeque<BlkProbeResponse>>> = Arc::new(Mutex::new(VecDeque::new()));
        let output_stream : Arc<Mutex<VirtioProbeOutputStream>> = Arc::new(Mutex::new(VirtioProbeOutputStream::new(transporter)));

        // Set callback to write the request to the blk_probe stream
        for (i, block) in target_block.list.iter().enumerate() {
            let output_stream = Arc::clone(&output_stream);

            block.lock().expect("err, cannot lock block device to create blk_probe callback function").
                virtio_notifier_register(move | req | {
                    let mut output_stream = output_stream.lock().expect("FIRECRACKER: failed to lock blk_probe output_stream");

                    let resp = BlkProbeResponse::from(i as u32, virtio::Request::clone(req));
                    output_stream.write(&resp.to_blk_probe_response_vec())
                        .expect("FIRECRACKER: blk_probe failed to write to output_stream");
                    });
        }

        BlkProbe {
            req_queue,
            output_stream,
        }
    }
    }
}
