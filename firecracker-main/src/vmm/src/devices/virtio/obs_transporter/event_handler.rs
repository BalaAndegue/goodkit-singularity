// Copyright 2020 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0

use std::os::unix::io::AsRawFd;

use event_manager::{EventOps, Events, MutEventSubscriber};
use log::{debug, error, warn};
use utils::epoll::EventSet;


use crate::{devices::virtio::VirtioDevice, logger::{IncMetric, METRICS}};

use super::{Error, ObsTransporterDevice, BLK_PROBE_QUEUE, STREAM_QUEUE, TRANSFER_QUEUE};

impl ObsTransporterDevice {
    fn register_runtime_events(&self, ops: &mut EventOps) {
        if let Err(e) = ops.add(Events::new(&self.queue_evts[TRANSFER_QUEUE], EventSet::IN)) {
            error!("Failed to register transfer queue event: {}", e);
        }
        if let Err(e) = ops.add(Events::new(&self.queue_evts[STREAM_QUEUE], EventSet::IN)) {
            error!("Failed to register transfer queue event: {}", e);
        }
        if let Err(e) = ops.add(Events::new(&self.queue_evts[BLK_PROBE_QUEUE], EventSet::IN)) {
            error!("Failed to register blk_probe queue event: {}", e);
        }
    }

    fn register_activate_event(&self, ops: &mut EventOps) {
        if let Err(e) = ops.add(Events::new(&self.activate_evt, EventSet::IN)) {
            error!("Failed to register activate event: {}", e);
        }
    }

    fn process_activate_event(&self, ops: &mut EventOps) {
        debug!("vpim: activate event");
        if let Err(e) = self.activate_evt.read() {
            error!("Failed to consume vpim activate event: {:?}", e);
        }
        self.register_runtime_events(ops);
        if let Err(e) = ops.remove(Events::new(&self.activate_evt, EventSet::IN)) {
            error!("Failed to un-register activate event: {}", e);
        }
    }
}
pub(crate) fn report_event_fail(err : Error) {
    error!("{:?}", err);
    METRICS.observer_transporter.event_fails.inc();
}
impl MutEventSubscriber for ObsTransporterDevice {
    fn process(&mut self, event: Events, ops: &mut EventOps) {
        let source = event.fd();
        let event_set = event.event_set();
        let supported_events = EventSet::IN;

        if !supported_events.contains(event_set) {
            warn!(
                "Received unknown event: {:?} from source: {:?}",
                event_set, source
            );
            return;
        }

        if self.is_activated() {
            let virtq_transfer_ev_fd = self.queue_evts[TRANSFER_QUEUE].as_raw_fd();
            let virtq_stream_ev_fd = self.queue_evts[STREAM_QUEUE].as_raw_fd();
            let virtq_blk_probe_ev_fd = self.queue_evts[BLK_PROBE_QUEUE].as_raw_fd();
            let activate_fd = self.activate_evt.as_raw_fd();

            // Looks better than C style if/else if/else.
            match source {
                _ if source == virtq_transfer_ev_fd => self
                    .handle_request()
                    .unwrap_or_else(report_event_fail),
                _ if source == virtq_stream_ev_fd => self
                    .handle_stream_request()
                    .unwrap_or_else(report_event_fail),
                _ if source == virtq_blk_probe_ev_fd => ( /* ignore blk_probe_queue events */ ),
                _ if activate_fd == source => self.process_activate_event(ops),
                _ => {
                    warn!("vpim: Spurious event received: {:?}", source);
                }
            };
        } else {
            warn!(
                "Observer Transporter (virtio): The device is not yet activated. Spurious event received: {:?}",
                source
            );
        }
    }

    fn init(&mut self, ops: &mut EventOps) {
        // This function can be called during different points in the device lifetime:
        //  - shortly after device creation,
        //  - on device activation (is-activated already true at this point),
        //  - on device restore from snapshot.
        if self.is_activated() {
            self.register_runtime_events(ops);
        } else {
            self.register_activate_event(ops);
        }
    }
}

#[cfg(test)]
pub mod tests {
    use std::sync::{Arc, Mutex};

    use event_manager::{EventManager, SubscriberOps};
    use utils::vm_memory::GuestAddress;

    use crate::devices::virtio::{obs_transporter::{test_utils::set_request, ObsTransporterDevice, TRANSFER_QUEUE}, test_utils::{default_mem, VirtQueue}, VirtioDevice};

    #[test]
    fn test_event_handler() {
        let mut event_manager = EventManager::new().unwrap();
        let mut dev = ObsTransporterDevice::new(0).unwrap();
        let mem = default_mem();
        let infq = VirtQueue::new(GuestAddress(0), &mem, 16);
        dev.set_queue(TRANSFER_QUEUE, infq.create_queue());

        let dev = Arc::new(Mutex::new(dev));
        let _id = event_manager.add_subscriber(dev.clone());

        // Push a queue event, use the increment queue in this test.
        {
            let addr = 0x100;
            set_request(&infq, 0, addr, 4, 0);
            dev.lock().unwrap().queue_evts[TRANSFER_QUEUE]
                .write(1)
                .unwrap();
        }

        // EventManager should report no events since vpim has only registered
        // its activation event so far (even though there is also a queue event pending).
        let ev_count = event_manager.run_with_timeout(50).unwrap();
        assert_eq!(ev_count, 0);

        // Manually force a queue event and check it's ignored pre-activation.
        {
            let b = dev.lock().unwrap();
            // Artificially push event.
            b.queue_evts[TRANSFER_QUEUE].write(1).unwrap();
            // Process the pushed event.
            let ev_count = event_manager.run_with_timeout(50).unwrap();
            // Validate there was no queue operation.
            assert_eq!(ev_count, 0);
            assert_eq!(infq.used.idx.get(), 0);
        }

        // Now activate the device.
        dev.lock().unwrap().activate(mem.clone()).unwrap();
        // Process the activate event.
        let ev_count = event_manager.run_with_timeout(50).unwrap();
        assert_eq!(ev_count, 1);

        // Handle the previously pushed queue event through EventManager.
        event_manager
            .run_with_timeout(100)
            .expect("Metrics event timeout or error.");
        // Make sure the data queue advanced.
        assert_eq!(infq.used.idx.get(), 1);
    }
}
