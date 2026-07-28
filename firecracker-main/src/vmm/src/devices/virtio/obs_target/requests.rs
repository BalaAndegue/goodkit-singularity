use std::{ any::Any, mem::size_of, ptr::copy_nonoverlapping, slice::from_raw_parts};

use utils::vm_memory::{Address, ByteValued, Bytes, GuestAddress, GuestMemoryError};

use crate::observer::{obs_transport::{transport_controller::TransportControllerInterface, utils::{concatenate_response_status, Request, RequestNotFormatted, RequestNotFormattedIoctl, Response, ResponseStatus, RingBufferAddr, RingBufferDuo, Stream}}, utils::U8Ptr, vcpu_handler::utils::ObservationError};

use super::{Error, ObsTargetDevice, ProcessInfo, STREAM_QUEUE, TRANSFER_QUEUE};





impl ObsTargetDevice {
    pub(crate) fn handle_request(&mut self) -> Result<(), Error> {
        println!("[FIRECRACKER]:  We got an event from guest");
        self.queue_evts[TRANSFER_QUEUE]
        .read()
        .map_err(Error::EventFd)?;
        let result: Result<(), Error>;
        match self.next_content::<RequestNotFormatted>() {
            Ok(output ) => {
                //print the output
                println!("[FIRECRACKER]:  Here is the request {:#?}", output);
                match Request::try_from(output) {//TODO in this try from we should get the data with get_slice etc we can use the mem object
                    Ok(mut request) => {
                        match request.req_type {
                            1 => {
                                //This is to print info on tasks
                                match self.next_content::<ProcessInfo>() {
                                    Ok(data) => {
                                        println!("[FIRECRACKER] Here are the process info on target {:#?}", data);
                                        let _ = self.commit_response::<u32>(0);
                                        //println!("firecracker:  here is the response queue answer");
                                        match self.signal_used_queue() {
                                            Ok(_) => {Ok(())},
                                            Err(e) => {
                                                println!("firecracker:  here is the error on signaling {:?}", e);
                                                Err(e)
                                            }
                                        }
                                    },
                                    Err(e) => Err(e),
                                }
                            },
                            2 => {
                                //This is to print info on tasks
                                match self.next_content::<RingBufferDuo>() {
                                    Ok(data) => {
                                        println!("[FIRECRACKER] Here are addresses of the ring buffers in target {:#?}", data);
                                        {
                                           /*  self.to_observer.as_ref().unwrap()
                                            .clone()
                                            .lock()
                                            .unwrap()
                                            .send(Box::new(data) as Box<dyn Any + Send + Sync>).expect("Error sending ring buffers from target");  */
                                        }
                                        let _ = self.commit_response::<u32>(0);
                                                //println!("firecracker:  here is the response queue answer");
                                        match self.signal_used_queue() {
                                            Ok(_) => {Ok(())},
                                            Err(e) => {
                                                println!("firecracker:  here is the error on signaling {:?}", e);
                                                Err(e)
                                            }
                                        }
                                    },
                                    Err(e) => Err(e),
                                }
                            },
                            _ => {Err(Error::MalformedDescriptor)}
                        }

                       
                    },
                    Err(e) => Err(Error::MalformedDescriptor),
                }
            },
            Err(e) => Err(e),
        }
    
    }

    pub(crate) fn next_content<T:ByteValued>(&mut self) -> Result<T, Error>{
        let mem = self.device_state.mem().unwrap();
        let queue = &mut self.queues[TRANSFER_QUEUE];
        //pop four descriptors from the queue if Some
        let desc = queue.pop(mem);
        if desc.is_none() {
            println!("Err: The received buffer is empty");
            return Err(Error::MalformedDescriptor);
        }
        let descriptor = desc.unwrap();
        let header: Result<T, GuestMemoryError> = mem.read_obj(descriptor.addr);
        let _result = queue.add_used(mem,  descriptor.index, descriptor.len);
        match header {
            Ok(header) => {
                return Ok(header);
            }
            Err(e) => {
                return Err(Error::GuestMemory(e));
            }
        }
    }
 
    pub(crate) fn commit_response<T:ByteValued>(&mut self, response:T)-> Result<(), Error>{
        let mem = self.device_state.mem().unwrap();
        let queue = &mut self.queues[TRANSFER_QUEUE];
        let desc = queue.pop(mem);
        if desc.is_none() {
            return Err(Error::ResponseNotAllocated);
        }
        let response_desc = desc.unwrap();
        queue.add_used(mem,  response_desc.index, response_desc.len).map_err(Error::Queue)?;
        match mem.write_obj(response,response_desc.addr){
            Ok(_) =>{}
            Err(e) => {
                return Err(Error::GuestMemory(e));
            }
        } 
        Ok(())
    }

    /* //write a function that takes a response and a U8Ptr and writes the response payload to the U8Ptr
    pub(crate) fn write_request_payload(&mut self, response:Response, request:&mut Request, offset: usize) -> Result<(), Error> {
        let mem = self.device_state.mem().unwrap();
        match request.get_response_pointer(mem) {
            Ok(addr) => {
                //copy the response payload to the U8Ptr
                unsafe { Ok(copy_nonoverlapping(request.as_slice().as_ptr(), addr.0.add(0), size_of::<RequestNotFormatted>() )) }
            },
            Err(e) => Err(e),
        }
    } */

   /*  //write a function that takes a response and a U8Ptr and writes the response payload to the U8Ptr
    pub(crate) fn write_response_payload_meta(&mut self,request:&mut Request, offset: usize) -> Result<(), Error> {
        let mem = self.device_state.mem().unwrap();
        let hello_world = String::from("Hello World!\0");
        //let hello_world = hello_world.as_bytes().as_ptr();
        let mut data2 = [0u8; 13]; // Initialize data2 variable
        let data3 = data2.as_mut_slice();
        mem.write_slice(hello_world.as_bytes(), request.response_address).expect("[FIRECRACKER]: Could not write at address");
    Ok(())
    } */

    //write a function that takes a response and a U8Ptr and writes the response payload to the U8Ptr
    pub(crate) fn write_response_payload(&mut self, response:Response, request:&mut Request, offset: usize) -> Result<(), Error> {
        let mem = self.device_state.mem().unwrap();
         let a: &[u8] = response.payload.as_slice();
         /*  unsafe {
            from_raw_parts(response.payload.0, response.payload_size as usize) 
        }; */
        
        //println!("[FIRECRACKER]:  We will write the response paylaod");
        match mem.write_slice(a, request.response_address) {
            Ok(_) => {
                let b = String::from_utf8_lossy(a).into_owned();
                //print response payload size
                //println!("[FIRECRACKER]:  Here is the response payload size {:?}", response.payload_size);
                //println!("[FIRECRACKER]:  bruh Here is the response payload {:?} batata", b);
                //println!("[FIRECRACKER]:  We wrote the response paylaod");
                Ok(())
            },
            Err(e) => Err(Error::GuestMemory(e)),
        }
    }

    //write a function that takes a response and a U8Ptr and writes the response payload to the U8Ptr
    pub(crate) fn write_response_payload_stream(&mut self, response:Response,stream:&Stream, request:&mut Request, offset: usize) -> Result<(), Error> {
        let mem = self.device_state.mem().unwrap();
        let a = response.payload.as_slice();
        match mem.write_slice(a, request.response_address.unchecked_add((offset as u64)*(stream.size as u64))) {
            Ok(_) => {
                //println!("[FIRECRACKER]:  We wrote the response paylaod on stream ");
                Ok(())
            },
            Err(e) => Err(Error::GuestMemory(e)),
            
        }
    }
}

