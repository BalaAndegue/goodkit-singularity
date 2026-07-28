// Copyright 2020 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0

//! Defines the structures needed for saving/restoring vpim devices.

use std::sync::atomic::AtomicUsize;
use std::sync::Arc;
/* use std::time::Duration;
use timerfd::{SetTimeFlags, TimerState}; */

use device::ObsTargetDevice;
use snapshot::Persist;
use utils::vm_memory::GuestMemoryMmap;
use versionize::{VersionMap, Versionize, VersionizeResult};
use versionize_derive::Versionize;

use super::*;

use crate::devices::virtio::obs_target::device::{ConfigSpace};
use crate::devices::virtio::persist::VirtioDeviceState;
use crate::devices::virtio::{DeviceState, TYPE_OBSERVER_TARGET};

#[derive(Clone, Versionize,Debug)]
// NOTICE: Any changes to this structure require a snapshot version bump.
pub(crate) struct ObsTargetConfigSpaceState {
    pub reserved: u64
}


#[derive(Clone, Versionize,Debug)]
// NOTICE: Any changes to this structure require a snapshot version bump.
pub struct ObsTargetDeviceState {
    config_space: ObsTargetConfigSpaceState,
    virtio_state: VirtioDeviceState,
}

pub struct ObsTargetConstructorArgs {
    pub mem: GuestMemoryMmap,
}

impl Persist<'_> for ObsTargetDevice {
    type State = ObsTargetDeviceState;
    type ConstructorArgs = ObsTargetConstructorArgs;
    type Error = super::Error;

    fn save(&self) -> Self::State {
        ObsTargetDeviceState {
            config_space: ObsTargetConfigSpaceState {
                reserved: self.config_space.reserved
            },
            virtio_state: VirtioDeviceState::from_device(self),
        }
    }

    fn restore(
        constructor_args: Self::ConstructorArgs,
        state: &Self::State,
    ) -> std::result::Result<Self, Self::Error> {

        let mut dev = ObsTargetDevice::new(0)?;

        let num_queues = NUM_QUEUES;
        dev.queues = state
            .virtio_state
            .build_queues_checked(&constructor_args.mem, TYPE_OBSERVER_TARGET, num_queues, QUEUE_SIZE)
            .map_err(|_| Self::Error::QueueRestoreError)?;
        dev.irq_trigger.irq_status =
            Arc::new(AtomicUsize::new(state.virtio_state.interrupt_status));
        dev.avail_features = state.virtio_state.avail_features;
        dev.acked_features = state.virtio_state.acked_features;
        dev.config_space = ConfigSpace {
            reserved: 0,
        };

        if state.virtio_state.activated {
            dev.device_state = DeviceState::Activated(constructor_args.mem);
        }

        Ok(dev)
    }
}
