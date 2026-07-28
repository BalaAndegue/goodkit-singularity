// Copyright 2018 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0
//
// Portions Copyright 2017 The Chromium OS Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the THIRD-PARTY file.

//! Handles routing to devices in an address space.


use std::io::{self, Seek};
use std::fs::File;
use std::io::Write;
use std::path::Path;

use event_manager::MutEventSubscriber;

use super::legacy::EventFdTrigger;

#[derive(Debug)]
pub struct FileSerialDevice {
    pub file: File,
    interupt_evt: EventFdTrigger,
}

impl FileSerialDevice {
    pub fn new<P: AsRef<Path>>(path: P,interupt_evt:EventFdTrigger) -> io::Result<FileSerialDevice> {
        let file = File::open(path)?;
        Ok(FileSerialDevice { file, interupt_evt })
    }

    pub fn interupt_evt(&self) -> &EventFdTrigger {
        &self.interupt_evt
    }
}


impl FileSerialDevice {
    pub fn bus_read(&mut self, offset: u64, data: &mut [u8]) {
        //TODO maybe complete
    }

    pub fn bus_write(&mut self, offset: u64, data: &[u8]) {
        if let file = self {
            if let Err(e) = file.file.seek(io::SeekFrom::Start(offset)) {
                eprintln!("Failed to seek to offset {}: {}", offset, e);
                return;
            }

            if let Err(e) = file.file.write_all(data) {
                eprintln!("Failed to write data to file: {}", e);
            }
        }
    }
}

//serial input
impl MutEventSubscriber for FileSerialDevice {
    fn process(&mut self, _events: event_manager::Events, _ops: &mut event_manager::EventOps) {}

    fn init(&mut self, _ops: &mut event_manager::EventOps) {}
}

