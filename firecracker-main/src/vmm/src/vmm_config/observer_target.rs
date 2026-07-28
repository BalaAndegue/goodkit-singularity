// Copyright 2020 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0

use std::collections::VecDeque;
use std::fmt;
use std::sync::{Arc, Mutex};
use crate::devices::virtio::obs_target::device::{ObsTargetDevice, ObsTargetDeviceConfig};
use crate::devices::virtio::obs_target::Error as ObservationVirtioError;


//use downcast_rs::{impl_downcast, DowncastSync};
use serde::{Deserialize, Serialize};

type MutexObserverTargetDevice = Arc<Mutex<ObsTargetDevice>>;


/// Errors associated with the operations allowed on the obs_transporter device.
#[derive(Debug)]
pub enum TargetDeviceConfigError {
    /// The user made a request on an inexistent obs_transporter device.
    DeviceNotFound,
    /// Device not activated yet.
    DeviceNotActive,
    /// Failed to create a obs_transporter device.
    CreateFailure(crate::devices::virtio::obs_target::Error),
    /// Failed to update the configuration of the obs_transporter device.
    UpdateFailure(std::io::Error),
    /// Invalid transporter type 
    InvalidTransporterType
}
//TODO fill in all the required errors texts here
impl fmt::Display for TargetDeviceConfigError {
    fn fmt(&self, f: &mut fmt::Formatter) -> std::fmt::Result {
        use self::TargetDeviceConfigError::*;
        match self {
            DeviceNotFound => write!(f, "No Observer target device found."),
            DeviceNotActive => write!(
                f,
                "Device is inactive, check if Observer transporter driver is enabled in guest kernel."
            ),
            CreateFailure(e) => write!(f, "Error creating the Observer transporter device: {:?}", e),
            UpdateFailure(e) => write!(
                f,
                "Error updating the Observer transporter device configuration: {:?}",
                e
            ),
            InvalidTransporterType => write!(f, "Invalid transporter type id"),
            
        }
    }
}

impl From<ObservationVirtioError> for TargetDeviceConfigError {
    fn from(error: ObservationVirtioError) -> Self {
        match error {
            ObservationVirtioError::DeviceNotFound => Self::DeviceNotFound,
            ObservationVirtioError::DeviceNotActive => Self::DeviceNotActive,
            ObservationVirtioError::InterruptError(io_error) => Self::UpdateFailure(io_error),
            e => Self::CreateFailure(e),
        }
    }
}

type Result<T> = std::result::Result<T, TargetDeviceConfigError>;

/// This struct represents the strongly typed equivalent of the json body
/// from ObsTarget related requests.
#[derive(Clone, Debug, Default, PartialEq,Eq,Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ObsTargetConfigFromAPI {
    ///This is used to determine the type of Target : 0 for virtio
    pub reserved:u64,
}

impl From<ObsTargetDeviceConfig> for ObsTargetConfigFromAPI {
    fn from(state: ObsTargetDeviceConfig) -> Self {
        ObsTargetConfigFromAPI {
            reserved: state.reserved,
        }
    }
}

/// The data fed into a obs_Target update request.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ObsTargetDeviceUpdateConfig {
    ///This used to lock a rank until shutdown
    pub reserved:u64
}

/* #[derive(Default, Debug)]
/// A builder for `ObsTargetDevice` devices from 'ObsTargetConfigFromAPI'.
pub struct ObserverDeviceBuilder {
    //inner: Option<MutexObserverTargetDevice>,
    ///List of ObsTarget devices
    pub list: VecDeque<Arc<Mutex<Box<dyn TargetInterface>>>>
    //pub list: VecDeque<MutexObserverTargetDevice>
} */


#[derive(Default, Debug)]
/// A builder for `ObsTargetDevice` devices from 'ObsTargetConfigFromAPI'.
pub struct ObserverTargetDeviceBuilder {
    //inner: Option<MutexObserverTargetDevice>,
    ///List of ObsTransporter devices
    pub list: VecDeque<Arc<Mutex<Box<ObsTargetDevice>>>>
    //pub list: VecDeque<MutexObserverTargetDevice>
}


/* #[cfg(not(test))]
impl Default for ObserverDeviceBuilder {
    fn default() -> ObserverDeviceBuilder {
        ObserverDeviceBuilder { inner: None }
    }
} */

impl ObserverTargetDeviceBuilder {
     /// Constructor for Target devices. It initializes an empty LinkedList.
     pub fn new() -> Self {
        Self {
            //list: VecDeque::<MutexObserverTargetDevice>::new(),
            //list: VecDeque::<Arc<Mutex<Box<dyn TargetInterface>>>>::new(),
            list: VecDeque::<Arc<Mutex<Box<ObsTargetDevice>>>>::new(),
        }
    }


      /// Inserts an existing  device.
      /* pub fn add_device(&mut self, obs_target_device: MutexObserverTargetDevice) {
        self.list.push_back(obs_Target_device);

    } */
    /* pub fn add_device(&mut self, obs_Target_device: Arc<Mutex<Box<dyn TargetInterface>>>) {
        self.list.push_back(obs_Target_device);

    } */
    pub fn add_device(&mut self, obs_target_device: Arc<Mutex<Box<ObsTargetDevice>>>) {
        self.list.push_back(obs_target_device);

    }
    /// Gets the index of the device with the specified `id` if it exists in the list.
    fn get_index_from_obs_target_id(&self, id:u32) -> Option<usize> {
        self.list
            .iter()
            .position(|b| b.lock().expect("Poisoned lock").id(0).eq(&id))
    }
     /// Inserts a device in the devices list using the specified configuration.
    /// If a device with the same id already exists, it will overwrite it.
    pub fn insert(&mut self, config: ObsTargetConfigFromAPI) -> Result<()> {
        // check the type of the transporter
        let obs_target_dev: Arc<Mutex<Box<ObsTargetDevice>>>;
        let data;
        data = Self::create_obs_target_virtio_device(config);
        if data.is_ok() {
            //obs_transporter_dev = Arc::new(Mutex::new(data.unwrap()));
            obs_target_dev = Arc::new(Mutex::new(Box::new(data.unwrap())));
            self.list.push_back(obs_target_dev); 
            Ok(())
        } else {
            Err(data.unwrap_err())
        }
    
/*         let obs_transporter_dev = Arc::new(Mutex::new(Self::create_obs_transporter_device(config)?));
        self.list.push_back(obs_transporter_dev);  */
/*         Ok(()) */
    }
    ///Creates a new virtio device 
    pub fn create_obs_target_virtio_device( obs_target_config:ObsTargetConfigFromAPI ) -> Result<ObsTargetDevice> {
        ObsTargetDevice::new(obs_target_config.reserved)
        .map_err(TargetDeviceConfigError::CreateFailure)
    }

   /// Returns a vec with the structures used to configure the devices.
    pub fn configs(&self) -> Vec<ObsTargetConfigFromAPI> {
        let mut ret = vec![];
        for obs_transporter in &self.list {
            ret.push(ObsTargetConfigFromAPI::from(obs_transporter.lock().unwrap().config()));
        }
        ret
    }

}

/* #[cfg(test)]
pub(crate) mod tests {
    use std::ops::Deref;

    use crate::devices;

    use super::*;

    pub(crate) fn default_config() -> ObsTargetConfigFromAPI {
        ObsTargetConfigFromAPI {
            reserved: 0,
        }
    }

    #[test]
    fn test_create_transporter_devs() {
        let devs = ObserverDeviceBuilder::new();
        assert_eq!(devs.list.len(),0);
    }

    #[test]
    fn test_add_transporter_device() {
        let config = ObsTargetDeviceConfig::default();
        let mut devs = ObserverDeviceBuilder::new();
        assert!(devs.insert(config.into()).is_ok());
        assert_eq!(devs.list.len(), 1);
    }

    #[test]
    fn test_device_config() {
        let config = ObsTargetDeviceConfig::default();
        let mut devs = ObserverDeviceBuilder::new();
        assert!(devs.insert(config.into()).is_ok());
        let configs = devs.configs();
        assert_eq!(configs.len(),1);
    }

    #[test] 
    fn test_add_device() {
        let mut devs = ObserverDeviceBuilder::new();
        let transporter = ObsTargetDevice::new(0).unwrap();
        devs.add_device(Arc::new(Mutex::new(Box::new(transporter))));
        assert_eq!(devs.list.len(),1);
        assert_eq!(
            devs.list
                .pop_back()
                .unwrap()
                .lock()
                .unwrap()
                .deref()
                .id(),
                0
        );
    }
}
 */