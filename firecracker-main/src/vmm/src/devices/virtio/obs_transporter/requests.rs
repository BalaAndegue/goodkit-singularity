use std::{ mem::size_of, sync::{Arc, Mutex} };

use utils::vm_memory::{Address, ByteValued, Bytes, GuestMemoryError, GuestMemoryMmap};

use crate::{devices::virtio::{IrqTrigger, IrqType, Queue}, observer::obs_transport::{transport_controller::TransportControllerInterface, utils::{concatenate_response_status, Request, RequestNotFormatted, RequestNotFormattedIoctl, Response, ResponseStatus, Stream}}};

use super::{Error, ObsTransporterDevice, BLK_PROBE_QUEUE, STREAM_QUEUE, TRANSFER_QUEUE};



unsafe impl ByteValued for RequestNotFormatted {}
unsafe impl ByteValued for Stream {}
unsafe impl ByteValued for Request {}





impl ObsTransporterDevice {

    pub(crate) fn handle_request(&mut self) -> Result<(), Error> {
        self.queue_evts[TRANSFER_QUEUE]
        .read()
        .map_err(Error::EventFd)?;
        match self.next_content::<RequestNotFormatted>() {
            Ok(output ) => {
                match Request::try_from(output) {
                    Ok(mut request) => {
                        if self.transport_controller.is_some() {
                            let controller = self.transport_controller.as_ref().unwrap().clone();
                            let result = controller.lock().unwrap().request_dispatch(request,self.device_state.mem().unwrap());
                            match result {
                                Ok(response) => {
                                    let response_status = concatenate_response_status(ResponseStatus::RequestStatusOk, response.status);
                                    let res = self.write_response_payload(response, &mut request, size_of::<RequestNotFormattedIoctl>());
                                    let _ = self.commit_response::<u32>(response_status);
                                    match self.signal_used_queue() {
                                        Ok(_) => {res},
                                        Err(e) => {
                                            println!("firecracker:  here is the error on signaling {:?}", e);
                                            Err(e)
                                        }
                                    }
                                },
                                Err(e) => {
                                    let response_status = concatenate_response_status(ResponseStatus::RequestStatusErrorFailureFromProbe, e as u32);
                                    let _ = self.commit_response::<u32>(response_status);
                                    match self.signal_used_queue() {
                                        Ok(_) => {Err(Error::ObservationFailed(e))},
                                        Err(e) => {
                                            println!("firecracker:  here is the error on signaling {:?}", e);
                                            Err(e)
                                        }
                                    }
                                },
                            }
                        } else {
                            let response_status = concatenate_response_status(ResponseStatus::RequestStatusErrorInternalVmm, 0);
                            let _ = self.commit_response::<u32>(response_status);
                            match self.signal_used_queue() {
                                Ok(_) => {Err(Error::ControllerNotSet)},
                                Err(e) => {
                                    println!("firecracker:  here is the error on signaling {:?}", e);
                                    Err(e)
                                }
                            }
                            
                        }
                    },
                    Err(e) => Err(e),
                }
            },
            Err(e) => Err(e),
        }
    
    }

    //handle_stream_request which reads an object stream then an object request from the queue, 
    //and then when it comes to call the transporter_controller to perform the request, we use the stream attribute takes in order to
    //loop on the call of the transporter to perform the request a certain number of times to get data and then write it to the queue
    pub(crate) fn handle_stream_request(&mut self) -> Result<(), Error> {
        self.queue_evts[STREAM_QUEUE] // USE THE STREAM QUEUE
        .read()
        .map_err(Error::EventFd)?;
        match self.next_content_stream::<Stream>() {
            Ok(stream ) => {
                if self.transport_controller.is_some() {
                    let controller = self.transport_controller.as_ref().unwrap().clone();
                    let mut result = Ok(());
                    let request = self.next_content_stream::<RequestNotFormatted>();
                        match request {
                            Ok(request) => {
                                let request = Request::try_from(request);
                                match request {
                                    Ok(mut request) => {
                                        for index in 0..stream.take {
                                            let response = controller.lock().unwrap().request_dispatch(request,self.device_state.mem().unwrap() );
                                            match response {
                                                Ok(response) => {
                                                    let result = self.write_response_payload_stream(response,&stream, &mut request, index as usize);
                                                    
                                                },
                                                Err(e) => {
                                                    result = Err(Error::ObservationFailed(e));
                                                    break;
                                                },
                                            }
                                        }
                                        let res = self.commit_response_stream::<u32>(stream.index);
                                        match self.signal_used_queue() {
                                            Ok(_) => {return res;},
                                            Err(e) => {
                                                println!("firecracker:  here is the error on signaling {:?}", e);
                                                return Err(e);
                                            }
                                        }
                                    },
                                    Err(e) => {
                                        let res = self.commit_response_stream::<u32>(stream.index);
                                        match self.signal_used_queue() {
                                            Ok(_) => {result = Err(e);},
                                            Err(e) => {
                                                println!("firecracker:  here is the error on signaling {:?}", e);
                                                return Err(e);
                                            }
                                        }
                                        
                                    },
                                }
                            },
                            Err(e) => {
                                result = Err(e);
                            },
                        }
                    
                    result
                } else {
                    let _ = self.commit_response_stream::<u32>(stream.index);
                    match self.signal_used_queue() {
                        Ok(_) => { Err(Error::ControllerNotSet)},
                        Err(e) => {
                            println!("firecracker:  here is the error on signaling {:?}", e);
                            return Err(e);
                        }
                    }
                    
                }
                
            },
            Err(e) => Err(e),
        }
    }

    pub(crate) fn next_content<T:ByteValued>(&mut self) -> Result<T, Error>{
        let mem = self.device_state.mem().unwrap();
        let queue = &mut self.queues[TRANSFER_QUEUE];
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
    pub(crate) fn next_content_stream<T:ByteValued>(&mut self) -> Result<T, Error>{
        let mem = self.device_state.mem().unwrap();
        let queue = &mut self.queues[STREAM_QUEUE];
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
    pub(crate) fn commit_response_stream<T:ByteValued>(&mut self, response:T)-> Result<(), Error>{
        let mem = self.device_state.mem().unwrap();
        let queue = &mut self.queues[STREAM_QUEUE];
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

    //write a function that takes a response and a U8Ptr and writes the response payload to the U8Ptr
    pub(crate) fn write_response_payload(&mut self, response:Response, request:&mut Request, _: usize) -> Result<(), Error> {
        let mem = self.device_state.mem().unwrap();
        let a: &[u8] = response.payload.as_slice();

        match mem.write_slice(a, request.response_address) {
            Ok(_) => Ok(()),
            Err(e) => Err(Error::GuestMemory(e)),
        }
    }

    //write a function that takes a response and a U8Ptr and writes the response payload to the U8Ptr
    pub(crate) fn write_response_payload_stream(&mut self, response:Response,stream:&Stream, request:&mut Request, offset: usize) -> Result<(), Error> {
        let mem = self.device_state.mem().unwrap();
        let a = response.payload.as_slice();
        match mem.write_slice(a, request.response_address.unchecked_add((offset as u64)*(stream.size as u64))) {
            Ok(_) => Ok(()),
            Err(e) => Err(Error::GuestMemory(e)),

        }
    }
}


#[derive(Debug)]
pub(crate) struct VirtioProbeOutputStream {
    mem : Result<GuestMemoryMmap, Arc<Mutex<Box<ObsTransporterDevice>>>>,
    queue : Result<Queue, Arc<Mutex<Box<ObsTransporterDevice>>>>,
    curr_offset: u32,
    irq_trigger: IrqTrigger,
}

/// Get a mut_ref on the Ok() value of a Result type
fn mut_ref_unwrap<T1,T2>(x : &mut Result<T1, T2>) -> &mut T1 {
    match x {
        Ok(ref mut x) => x,
        Err(_) => panic!("cas impossible"),
    }
}

impl VirtioProbeOutputStream {

    /// Create new output stream from ObsTransporterDevice
    pub fn new(transporter : &Arc<Mutex<Box<ObsTransporterDevice>>>) -> VirtioProbeOutputStream {
        let transporter_val = transporter.lock().expect("couldn't lock observer_controller");
        VirtioProbeOutputStream {
            mem: Err(transporter.clone()), // delay the copy of mem from the transporter
            queue: Err(transporter.clone()), // delay the copy of queue from the transporter
            curr_offset: 4, // reserve space to add written length
            irq_trigger: transporter_val.irq_trigger.try_clone().expect("VirtioProbeOutputStream - failed to clone irq_trigger"),
        }
    }

    /// Delayed copy of the GuestMemoryMmap because it doesn't exist at struct creation
    fn update_mem(&mut self) {
        if self.mem.is_err() {
            let mem = match &self.mem {
                Ok(_) => panic!("cas impossible"),
                Err(transporter) => {
                    let transporter = transporter.lock().expect("couldn't lock observer_controller");
                    GuestMemoryMmap::clone(transporter.device_state.mem().expect("Guest memory not activated yet"))
                }
            };
            self.mem = Ok(mem);
        }
    }

    /// Delayed copy of the Queue otherwise we would have a non ready copy
    fn update_queue(&mut self) {
        if self.queue.is_err() {
            let queue = match &self.queue {
                Ok(_) => panic!("cas impossible"),
                Err(transporter) => {
                    let transporter = transporter.lock().expect("couldn't lock observer_controller");
                    Queue::clone(&transporter.queues[BLK_PROBE_QUEUE])
                }
            };
            self.queue = Ok(queue);
        }
    }

    /// Write slice to stream to be received by the observer VM. Automatically add used buffers if
    /// full. Do nothing if there is no remaining virtio buffers to write on.
    ///
    /// Try first to write slice to current descriptor. If it is full or
    /// does not exist, send back current descriptor to the guest and then pop the next descriptor
    /// from the queue. Retry. If the queue is empty this second time, do nothing
    pub fn write(&mut self, buf: &[u8]) -> Result<(),Error> {
        
        // be sure mem and queue has been copied
        self.update_mem();
        self.update_queue();

        // get mut refs on mem and queue
        let mem = mut_ref_unwrap(&mut self.mem);
        let queue = mut_ref_unwrap(&mut self.queue);

        // get head buffer
        let curr_desc = queue.pop(&mem);
        let buf_len = buf.len() as u32;

        // If self.curr_offset does not have enough remaining space, send it and pop next
        // descriptor from the queue
        let curr_desc = match curr_desc {
            Some(desc) => {
                if buf_len + self.curr_offset > desc.len {
                    // write the number of written bytes at the beginning of the current buffer
                    mem.write_slice(self.curr_offset.as_slice(), desc.addr).map_err(|e| {Error::GuestMemory(e)})?;
                    // send current descriptor to the guest before popping the next descriptor
                    queue.add_used(&mem,  desc.index, desc.len).expect("add_used - failed to send back virtio buffer");
                    // notify the observer VM
                    self.irq_trigger.trigger_irq(IrqType::Vring).expect("trigger_irq - failed to notify used queue");

                    self.curr_offset = 4; // reserve space to add written length
                    queue.pop(&mem)
                } else {
                    Some(desc)
                }
            }
            None => None
        };

        // write slice if desc is not none and there is enough space remaining
        match curr_desc {
            Some(desc) => {
                if buf_len + self.curr_offset <= desc.len {
                    mem.write_slice(buf, desc.addr.unchecked_add(self.curr_offset as u64)).map_err(|e| {Error::GuestMemory(e)})?;
                    self.curr_offset = self.curr_offset + buf_len;

                    // buffer not full, call undo_pop to keep it in the queue
                    queue.undo_pop();
                } else {
                    println!("[FIRECRACKER]: no space in stream buffer, data is lost")
                }
            }
            None => println!("[FIRECRACKER]: no space in stream buffer, data is lost")
        };

        Ok(())
    }

    /// Send back head buffer even if it is not full
    pub fn flush(&mut self) -> Result<(),Error> {

        // be sure mem and queue has been copied
        self.update_mem();
        self.update_queue();

        // get mut refs on mem and queue
        let mem = mut_ref_unwrap(&mut self.mem);
        let queue = mut_ref_unwrap(&mut self.queue);

        // get head buffer
        let curr_desc = queue.pop(&mem);

        match curr_desc {
            Some(desc) => {
                // write the number of written bytes at the beginning of the current buffer
                mem.write_slice(self.curr_offset.as_slice(), desc.addr).map_err(|e| {Error::GuestMemory(e)})?;
                // send current descriptor to the guest before popping the next descriptor
                queue.add_used(&mem, desc.index, desc.len).expect("add_used - failed to send back virtio buffer");
                // notify the observer VM
                self.irq_trigger.trigger_irq(IrqType::Vring).expect("trigger_irq - failed to notify used queue");
            }
            None => {}
        };

        self.curr_offset = 4; // reserve space to add written length

        Ok(())
    }

}
