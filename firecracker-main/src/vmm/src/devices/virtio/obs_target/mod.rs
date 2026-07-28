// Copyright 2020 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0
//This is the file that describe the virtio-pim device as a module
pub mod device;
pub mod event_handler;
pub mod persist;
pub mod test_utils;
pub mod requests;

use utils::vm_memory::{self, ByteValued, GuestMemoryError};


use crate::observer::vcpu_handler::utils::ObservationError;

pub use self::device::ObsTargetDevice;
pub use self::event_handler::*;

/// Device ID used in MMIO device identification.
/// Because VPIM is unique per-vm, this ID can be hardcoded.
pub const OBSERVER_TRANSPORTER_ID: &str = "observer_transporter";
pub const OBSERVER_TARGET_ID: &str = "observer_target";
pub const CONFIG_SPACE_SIZE: usize = 8;
pub const QUEUE_SIZE: u16 = 256;
pub const NUM_QUEUES: usize = 1;
pub const OBSERVER_QUEUES: usize = 2;
pub const QUEUE_SIZES: &[u16] = &[256];

pub const TRANSFER_QUEUE: usize = 0;
pub const STREAM_QUEUE: usize =1;
//pub const CONTROL_QUEUE: usize = 1;
// The feature bitmap for virtio balloon.
//const VIRTIO_PIM_F_SAFE_MODE: u64 = 0; // Enable statistics.
//const VIRTIO_PIM_F_PERF_MODE: u64 = 1; // Deflate balloon on OOM.

#[derive(Debug)]
pub enum Error {
//TODO : Add more error types from dpu_error.h
    /// Activation error.
    Activate(super::ActivateError),
    /// Guest gave us bad memory addresses.
    GuestMemory(GuestMemoryError),
    /// Device not activated yet.
    DeviceNotActive,
    /// EventFd error.
    EventFd(std::io::Error),
    /// Received error while sending an interrupt.
    InterruptError(std::io::Error),
    /// Guest gave us a malformed descriptor.
    MalformedDescriptor,
    /// Guest gave us a malformed payload.
    MalformedPayload(GuestMemoryError),
    /// Error restoring the device queues.
    QueueRestoreError,
    /// Error while processing the virt queues.
    Queue(super::QueueError),
    /// No PIM device found.
    DeviceNotFound,
    /// unsupported request
    UnsupportedRequest,
    /// Response not allocated
    ResponseNotAllocated,
    /// Transporter controller not set
    ControllerNotSet,
    /// Observer channel aleardy set
    ObserverAlreadySet,
    /// Observer channel not set
    ObserverNotSet,
    /// Request not satisfied
    RequestNotSatisfied,
    /// Observation failed
    ObservationFailed(ObservationError)
}

#[repr(C)]
#[derive(Debug, Default, Copy, Clone)]
pub struct ProcessInfo {
    pub virt_addr_init: u64,
    pub phys_addr_init: u64,
    pub virt_addr_task: u64,
    pub phys_addr_task: u64,
    pub target_pid: u32
}

unsafe impl ByteValued for ProcessInfo {}