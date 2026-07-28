use std::{any::Any, cmp, io::Write, ops::{Deref, DerefMut}, sync::{atomic::AtomicUsize, mpsc::Sender, Arc, Mutex}};

use log::{error, warn};
use serde::{Deserialize, Serialize};
use utils::{eventfd::EventFd, vm_memory::{ByteValued, GuestMemoryMmap}};
use crate::{devices::virtio::{obs_target::Error as ObsTargetDeviceError, ActivateError, DeviceState, IrqTrigger, IrqType, Queue, VirtioDevice, TYPE_OBSERVER_TARGET, TYPE_OBSERVER_TRANSPORTER}, logger::{IncMetric, METRICS}, observer::obs_transport::transport_controller::TransportController, vmm_config::observer::{TransporterInterface, TransporterType}};

use super::{NUM_QUEUES, OBSERVER_TARGET_ID, QUEUE_SIZES};


#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub(crate) struct ConfigSpace {
    pub reserved:u64
}
pub const TIMEOUT_DELAY:u32 = 90; //in total

/* pub static SENDER: [Arc<Mutex<Sender<i32>>>; 8] = [
    Arc::new(Mutex::new(Sender::new()));8
    // Répétez pour les 6 autres instances
];

pub static RECEIVER: [Arc<Mutex<Receiver<i32>>>; 8] = [
    Arc::new(Mutex::new(Receiver::new()));8
    // Répétez pour les 6 autres instances
]; */
// Safe because ConfigSpace only contains plain data.
unsafe impl ByteValued for ConfigSpace {}

// ObsTransporterDeviceStats holds statistics returned from the stats_queue.
#[derive(Clone, Default, Debug, PartialEq, Eq, Deserialize, Serialize)]
pub struct ObsTargetDeviceConfig {
    pub reserved:u64
}

type TransportControllerMutex = Option<Arc<Mutex<TransportController>>>;
//TODO create a second queue for the stream queue requests there always come with the stream object
pub struct ObsTargetDevice {
    // Virtio fields.
    pub(crate) avail_features: u64,
    pub(crate) acked_features: u64,
    pub(crate) config_space: ConfigSpace,
    pub(crate) activate_evt: EventFd,
    pub(crate) to_observer: Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>,
    // Transport related fields.
    pub(crate) queues: Vec<Queue>,
    pub(crate) queue_evts: [EventFd; NUM_QUEUES],
    pub(crate) device_state: DeviceState,
    pub(crate) irq_trigger: IrqTrigger,

    // Implementation specific fields.
    pub(crate) id: u32
}



impl ObsTargetDevice {
    pub fn new(
        reserved:u64
    ) -> Result<ObsTargetDevice, ObsTargetDeviceError> {
        //SETTING FEATURES AND QUEUES 
        let avail_features = 1u64;
        
        let queue_evts = [
            EventFd::new(libc::EFD_NONBLOCK).map_err(ObsTargetDeviceError::EventFd)?
            //EventFd::new(libc::EFD_NONBLOCK).map_err(ObsTransporterDeviceError::EventFd)?
        ];
        let queues: Vec<Queue> = QUEUE_SIZES.iter().map(|&s| Queue::new(s)).collect();


        Ok(ObsTargetDevice {
            avail_features,
            acked_features: 0u64,
            config_space: ConfigSpace {
                reserved,
            },
            queue_evts,
            queues,
            irq_trigger: IrqTrigger::new().map_err(ObsTargetDeviceError::EventFd)?,
            device_state: DeviceState::Inactive,
            activate_evt: EventFd::new(libc::EFD_NONBLOCK).map_err(ObsTargetDeviceError::EventFd)?,
            to_observer: None,
            id: 0, //use the observer that is linked to this as input in order to find the correct id but for the memoent they are all zeros. 
        })
      
       
       
    }

    pub(crate) fn config(&mut self) -> ObsTargetDeviceConfig {
        ObsTargetDeviceConfig {
            reserved: self.config_space.reserved,
        }
    }
 
    pub(crate) fn signal_used_queue(&self) -> Result<(), ObsTargetDeviceError> {
        self.irq_trigger.trigger_irq(IrqType::Vring).map_err(|e| {
            /* METRICS.observer_transporter.event_fails.inc(); */
            ObsTargetDeviceError::InterruptError(e)
        })
    }

    /// Tka the to_observer object from argument option variable if it's some if not return an error
    pub fn set_to_observer(&mut self, to_observer: Option<Arc<Mutex<Sender<Box<dyn Any + Send + Sync>>>>>) -> Result<(), ObsTargetDeviceError> {
        if self.to_observer.is_some() {
            return Err(ObsTargetDeviceError::ObserverAlreadySet);
        }
        if to_observer.is_none() {
            return Err(ObsTargetDeviceError::ObserverNotSet);
        }
        self.to_observer = to_observer;
        Ok(())
    }

    /// Process device virtio queue(s).
    pub fn process_virtio_queues(&mut self) {
        //TODO fill this if needed
        println!("Queue has been filled");
        let _ = self.signal_used_queue();
    }

    pub fn id(&mut self, _id:u16) -> u32 {
        TYPE_OBSERVER_TARGET
    }

}

impl VirtioDevice for ObsTargetDevice {
    fn device_type(&self) -> u32 {
        TYPE_OBSERVER_TARGET
    }

    fn queues(&self) -> &[Queue] {
        &self.queues
    }
    
    fn queues_mut(&mut self) -> &mut [Queue] {
        &mut self.queues
    }

    fn queue_events(&self) -> &[EventFd] {
        &self.queue_evts
    }

    fn interrupt_evt(&self) -> &EventFd {
        &self.irq_trigger.irq_evt
    }

    fn interrupt_status(&self) -> Arc<AtomicUsize> {
        self.irq_trigger.irq_status.clone()
    }


    fn avail_features(&self) -> u64 {
        self.avail_features
    }

    fn acked_features(&self) -> u64 {
        self.acked_features
    }

    fn set_acked_features(&mut self, acked_features: u64) {
        self.acked_features = acked_features;
    }

    fn read_config(&self, offset: u64, mut data: &mut [u8]) {
        let config_space_bytes = self.config_space.as_slice();
        let config_len = config_space_bytes.len() as u64;
        if offset >= config_len {
            error!("Failed to read config space");
            return;
        }

        if let Some(end) = offset.checked_add(data.len() as u64) {
            // This write can't fail, offset and end are checked against config_len.
            data.write_all(
                &config_space_bytes[offset as usize..cmp::min(end, config_len) as usize],
            )
            .unwrap();
        }
    }

    fn write_config(&mut self, offset: u64, data: &[u8]) {
        let data_len = data.len() as u64;
        let config_space_bytes = self.config_space.as_mut_slice();
        let config_len = config_space_bytes.len() as u64;
        if offset + data_len > config_len {
            error!("Failed to write config space");
            return;
        }
        config_space_bytes[offset as usize..(offset + data_len) as usize].copy_from_slice(data);
    }

    fn is_activated(&self) -> bool {
        self.device_state.is_activated()
    }

    fn activate(&mut self, mem: GuestMemoryMmap) ->  Result<(), ActivateError> {
        println!("PRINTING THE FACT THAT WE ARE ACTIVATING");
        self.device_state = DeviceState::Activated(mem);
        if self.activate_evt.write(1).is_err() {
            error!("ObsTargetDevice: Cannot write to activate_evt");
            //METRICS.observer_transporter.activate_fails.inc();
            self.device_state = DeviceState::Inactive;
            return Err(super::super::ActivateError::BadActivate);
        }

        Ok(())
    }

    fn has_feature(&self, feature: u64) -> bool {
        (self.acked_features() & 1 << feature) != 0
    }

    fn avail_features_by_page(&self, page: u32) -> u32 {
        let avail_features = self.avail_features();
        match page {
            // Get the lower 32-bits of the features bitfield.
            0 => avail_features as u32,
            // Get the upper 32-bits of the features bitfield.
            1 => (avail_features >> 32) as u32,
            _ => {
                warn!("Received request for unknown features page.");
                0u32
            }
        }
    }

    fn ack_features_by_page(&mut self, page: u32, value: u32) {
        let mut v = match page {
            0 => u64::from(value),
            1 => u64::from(value) << 32,
            _ => {
                warn!("Cannot acknowledge unknown features page: {}", page);
                0u64
            }
        };

        // Check if the guest is ACK'ing a feature that we didn't claim to have.
        let avail_features = self.avail_features();
        let unrequested_features = v & !avail_features;
        if unrequested_features != 0 {
            warn!("Received acknowledge request for unknown feature: {:x}", v);
            // Don't count these features as acked.
            v &= !unrequested_features;
        }
        self.set_acked_features(self.acked_features() | v);
    }

    fn reset(&mut self) -> Option<(EventFd, Vec<EventFd>)> {
        None
    }
}


impl std::fmt::Debug for ObsTargetDevice {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("ObsTargetDevice")
        .field("avail_features", &self.avail_features)
        .field("acked_features", &self.acked_features)
        .field("config_space", &self.config_space)
        .field("activate_evt", &self.activate_evt)
        .field("queues", &self.queues)
        .field("queue_evts", &self.queue_evts)
        .field("device_state", &self.device_state)
        .field("irq_trigger", &self.irq_trigger)
        .finish()
    }
}
/* impl TransporterInterface for ObsTargetDevice {
    fn kind(&self) -> TransporterType {
        TransporterType::Virtio
    }

    fn config(&mut self) -> ObsTargetDeviceConfig {
        ObsTargetDeviceConfig {
          reserved: self.config_space.reserved
        }
    }

    fn id(&self) -> u32 {
        self.id
    }
    
    fn as_any(&self) -> &dyn std::any::Any {
        self
    }
    
  /*   fn as_virtio(self) -> Option<Box<ObsTargetDevice>> {
        let dev = Box::new(self);
        Some(dev)
    }
    
    fn accept(&mut self, visitor: &mut dyn crate::vmm_config::observer::TargetVisitor) {
        visitor.visit_virtio(self);
    } */
    
}
 */
/* #[cfg(test)]
mod tests {
    use super::*;
    use crate::devices::virtio::obs_transporter::test_utils::{check_request_completion, invoke_handler_for_queue_event, set_request};
    use crate::devices::virtio::obs_transporter::TRANSFER_QUEUE;
    use crate::devices::virtio::test_utils::{default_mem, VirtQueue};
    use crate::devices::virtio::{VIRTQ_DESC_F_NEXT, VIRTQ_DESC_F_WRITE};
    use std::u32;
    use utils::vm_memory::{Bytes, GuestAddress};

    const SIZE_OF_U32: usize = std::mem::size_of::<u32>();

    impl ObsTargetDevice {
        pub(crate) fn set_queue(&mut self, idx: usize, q: Queue) {
            self.queues[idx] = q;
        }
    }

/*     #[test]
    fn test_invalid_request() {
        let mut dev = ObsTargetDevice::new(0).unwrap();

        let mem = default_mem();
        // Only initialize the increment queue to demonstrate invalid request handling.
        let infq = VirtQueue::new(GuestAddress(0), &mem, 16);
        dev.set_queue(TRANSFER_QUEUE, infq.create_queue());
        dev.activate(mem.clone()).unwrap();

        // Fill the second page with non-zero bytes.
        for i in 0..0x1000 {
            assert!(mem.write_obj::<u32>(45, GuestAddress((1 << 12) + i)).is_ok());
        }

        // Will write the page frame number of the affected frame at this
        // arbitrary address in memory.
        let page_addr = 0x12; // 18 in decimal

        // Invalid case: the descriptor is write-only.
        {
            mem.write_obj::<u32>(15, GuestAddress(page_addr)).unwrap();
            let mut value = mem.read_obj::<u32>(GuestAddress(page_addr)).unwrap();
            println!("THE NUMBER BEFORE UPDATE : {:?}", value);
            set_request(
                &infq,
                0,
                page_addr,
                SIZE_OF_U32 as u32,
                VIRTQ_DESC_F_NEXT | VIRTQ_DESC_F_WRITE,
            );
            invoke_handler_for_queue_event(&mut dev, TRANSFER_QUEUE);
            println!("eee: queue.used.idx.get() = {}", infq.used.idx.get());

            value = mem.read_obj::<u32>(GuestAddress(page_addr)).unwrap();
            println!("THE NUMBER AFTER UPDATE : {:?}", value);
            check_request_completion(&infq, 0);
            // Check that the page was not zeroed.
            for i in 0..0x1000 {
                assert_eq!(mem.read_obj::<u8>(GuestAddress((1 << 12) + i)).unwrap(), 1);
            }
        }

        // Invalid case: descriptor len is not a multiple of 'SIZE_OF_U32'.
        {
            mem.write_obj::<u32>(0x1, GuestAddress(page_addr)).unwrap();
            set_request(
                &infq,
                1,
                page_addr,
                SIZE_OF_U32 as u32 + 1,
                VIRTQ_DESC_F_NEXT,
            );

            invoke_handler_for_queue_event(&mut dev, TRANSFER_QUEUE);
            check_request_completion(&infq, 1);

            // Check that the page was not zeroed.
            for i in 0..0x1000 {
                assert_eq!(mem.read_obj::<u8>(GuestAddress((1 << 12) + i)).unwrap(), 1);
            }
        }
    }
 */

    #[test]
    fn test_process_vpim_queues() {
        let mut vpim = ObsTargetDevice::new(0).unwrap();
        let mem = default_mem();
        vpim.activate(mem).unwrap();
        vpim.process_virtio_queues()
    }
}
 */