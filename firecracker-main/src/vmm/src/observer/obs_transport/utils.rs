
use std::{mem::size_of};

use utils::vm_memory::{ByteValued, GuestAddress, GuestMemory, GuestMemoryMmap};

use crate::{devices::virtio::obs_transporter::Error, observer::utils::U8Ptr};

/// Structure that represents a request for the observer
#[repr(C)]
#[derive(Default, Debug, Clone, Copy)]
pub struct Request {
    /// Represents the request type
    pub req_type: u32,
    /// This is the request index for single identification
    pub req_id: u32,
    /// The payload of the request if any
    pub payload: GuestAddress,
    /// The size of the payload. this field is ignored when no payload is specified
    pub payload_size: u32,
    /// Response Address
    pub response_address: GuestAddress,
}


/// Structure that represents a request for the observer
#[repr(C)]
#[derive(Default, Debug, Clone, Copy)]
pub struct RequestNotFormatted {
    /// Represents the request type
    pub req_type: u32,
    /// This is the request index for single identification
    pub req_id: u32,
    /// The payload of the request if any
    pub phys_addr: u64,
    /// The size of the payload. this field is ignored when no payload is specified
    pub payload_size: u32,
    /// responsE address
    pub response_address: u64,
}

/// Structure that represents a request for the observer
#[repr(C)]
#[derive(Default, Debug, Clone, Copy)]
pub struct RequestNotFormattedIoctl {
    /// Represents the request type
    pub req_type: u32,
    /// This is the request index for single identification
    pub req_id: u32,
    /// The payload of the request if any
    pub phys_addr: u64,
    /// The size of the payload. this field is ignored when no payload is specified
    pub payload_size: u32,
}

impl TryFrom<RequestNotFormatted> for Request {
    type Error = Error;
    fn try_from(v: RequestNotFormatted) -> Result<Request,Error> {
        Ok(Request {
            req_type: v.req_type,
            req_id: v.req_id,
            payload: GuestAddress(v.phys_addr),
            payload_size: v.payload_size,
            response_address: GuestAddress(v.response_address),
        })
    }
}

impl Request {

    /// Get a pointer to the payload in guest memory.
    ///
    /// # Arguments
    ///
    /// * `mem` - The guest memory.
    ///
    /// # Returns
    ///
    /// A result containing the pointer to the payload or an error.
    pub fn get_payload_pointer(&mut self, mem : &GuestMemoryMmap) -> Result<U8Ptr, Error> {
        match mem.get_slice(self.payload, self.payload_size as usize) {
            Ok(data) => {
                Ok(U8Ptr(data.ptr_guard_mut().as_ptr()))
            },
            Err(e) => Err(Error::MalformedPayload(e)),
        }
    }

    /// Get a pointer to the response in guest memory.
    ///
    /// # Arguments
    ///
    /// * `mem` - The guest memory.
    ///
    /// # Returns
    ///
    /// A result containing the pointer to the response or an error.
    pub fn get_response_pointer(&mut self, mem : &GuestMemoryMmap) -> Result<U8Ptr, Error> {
        match mem.get_host_address(self.response_address) {
            Ok(data) => {
                Ok(U8Ptr(unsafe { data.add(size_of::<Request>()) }))
            },
            Err(e) => Err(Error::MalformedPayload(e)),
        }
    }

    /// Get a pointer to the response in guest memory. for stream
    pub fn get_response_pointer_stream(&mut self, mem : &GuestMemoryMmap) -> Result<U8Ptr, Error> {
        match mem.get_host_address(self.response_address) {
            Ok(data) => {
                Ok(U8Ptr(unsafe { data.add(size_of::<Stream>()) }))
            },
            Err(e) => Err(Error::MalformedPayload(e)),
        }
    }

}


//TODO enhance the error system such trhat the userspace gets the error message from the probe
#[repr(C)]
#[derive(Debug, Default,Copy,Clone)]
/// Enumeration representing the status of a response
pub enum ResponseStatus {
    /// The request was successful
    #[default]
	RequestStatusOk = 0,
    /// The location of the request probe is not a VMM
	RequestStatusErrorLocationNotVmm = 1,
    /// The location of the request is not a VM
	RequestStatusErrorLocationNotVm = 2,
    /// The request failed from probe
	RequestStatusErrorFailureFromProbe = 3,
    ///Internal VMM error
    RequestStatusErrorInternalVmm = 4,
}

unsafe impl ByteValued for ResponseStatus {}

/// Concatenate the response status and the probe status into a single u32
pub fn concatenate_response_status(request_status: ResponseStatus, probe_status: u32) -> u32 {
    let request_status = request_status as u32;
    (request_status << 16) | probe_status
}

/// Structure that represents a response from the observer
#[repr(C)]
#[derive(Default, Debug, Clone)]
pub struct Response {
    /// Represents the request type
    pub req_type: u32,
    /// This is the request index for single identification
    pub req_id: u32,
    /// Payload sent from the probe that should be casted to the required type before processing
    pub payload: Vec<u8>,
    /// The size of the above payload
    pub payload_size: u32,
    /// The status of the response
    pub status: u32,
}

/// Structure that represents a stream
#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct Stream {
    /// The name of the stream
    pub name: [u8; 255],
    /// This field tells whether it is a time-related stream or not
    pub is_time: u32,
    /// Union of duration or reads
    pub duration_reads: i32,
    /// This represents the number of elements to be gathered in one stream listening
    pub take: u32,
    ///Size of the elemets to be gathered
    pub size: u32,
    /// This field is used to get the status of the stream: created, ready, closed
    pub status: StreamStatus,
    /// Stream index
    pub index: u32,
}

impl Default for Stream {
    fn default() -> Stream {
        Stream {
            name: [0; 255],
            is_time: 0,
            duration_reads: 0,
            take: 0,
            size: 0,
            status: StreamStatus::Created,
            index: 0,
        }
    }

}

/// Union representing either a duration or a number of reads
#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub enum DurationReads {
    /// This is the stream duration in milliseconds
    Duration(u32),
    /// This is the number of reads before stream ending
    Reads(i32),
}

/// Enumeration representing the status of a stream
#[repr(C)]
#[derive(Default, Debug, Clone, Copy)]
pub enum StreamStatus {
    /// The stream has been created but is not yet ready to be read
    #[default] Created,
    /// Waiting for data from the probe
    Waiting,
    /// The stream is ready to be listened to
    Ready,
    /// The stream is closed, and no one can listen to it anymore
    Closed,
}

///This describes the logs in the observer 
#[repr(C)]
#[derive(Default, Debug, Clone, Copy)]
pub struct ObserverLogUnit {
    pub(crate) start_addr :u64,
    pub(crate) size :u64,
    pub(crate) capacity :u64,
}

///This represents the ring buffer addresses in the observer. It will be sent 
#[repr(C)]
#[derive(Default, Debug, Clone, Copy)]
pub struct RingBufferAddr {
    pub(crate) ring_struct_addr: u64,
    pub(crate) data_array_addr: u64,
    pub(crate) nb_data_pages: u64,
}
///This represents the ring buffers duo
#[repr(C)]
#[derive(Default, Debug, Clone, Copy)]
pub struct RingBufferDuo {
    pub(crate) arrays: [RingBufferAddr;2]
}

///Max entry in a ring buffer
pub const MAX_DATA_IN_RING_BUFFER : u64 = 128;
///Ring buffer mappings
#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RBufferMapping {
    pub(crate) metadata_gpa: u64,
    pub(crate) data_gpa: [u64;MAX_DATA_IN_RING_BUFFER as usize]
}

impl Default for RBufferMapping {
    fn default() -> Self {
        Self { metadata_gpa: 0, data_gpa: [0;MAX_DATA_IN_RING_BUFFER as usize]}
    }
}

unsafe impl ByteValued for RingBufferAddr {}
unsafe impl ByteValued for RingBufferDuo {}
unsafe impl ByteValued for ObserverLogUnit {}

impl RingBufferAddr {
    /// Convert the ring buffer to a vector
    pub fn ringbuffer_to_vec(&self) -> Vec<u8> {
        let mut v = Vec::new();
        
        // Convert each field to little-endian bytes (or big-endian if necessary)
        v.extend(self.ring_struct_addr.to_ne_bytes());
        v.extend(self.data_array_addr.to_ne_bytes());
        v.extend(self.nb_data_pages.to_ne_bytes());
    
        v
    }
}

/// Transform the ring buffer array to a vector
pub fn ringbuffer_array_to_vec(ring_buffer_array: &[RingBufferAddr]) -> Vec<u8> {
    let mut v = Vec::new();
    for ring_buffer in ring_buffer_array {
        v.extend(ring_buffer.ringbuffer_to_vec());
    }
    v
}
