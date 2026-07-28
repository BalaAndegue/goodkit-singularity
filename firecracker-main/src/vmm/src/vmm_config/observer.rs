// Copyright 2020 Amazon.com, Inc. or its affiliates. All Rights Reserved.
// SPDX-License-Identifier: Apache-2.0

use std::collections::VecDeque;
use std::fmt;
use std::sync::{Arc, Mutex};
use crate::devices::virtio::obs_transporter::device::{ObsTransporterDevice, ObsTransporterDeviceConfig};
use crate::devices::virtio::obs_transporter::Error as ObservationVirtioError;


//use downcast_rs::{impl_downcast, DowncastSync};
use serde::{Deserialize, Serialize};

type MutexObserverTransportDevice = Arc<Mutex<dyn TransporterInterface>>;
///The type of the transporter 
#[derive(Clone,Copy)]
pub enum TransporterType {
    ///Virtio transporter type
    Virtio,
    ///Dummy type
    Dummy,
}

impl std::fmt::Debug for TransporterType {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Virtio => write!(f, "Virtio"),
            Self::Dummy => write!(f, "Dummy")
        }
    }
}

impl TryFrom<u64> for TransporterType {
    type Error = TransporterDeviceConfigError;
    fn try_from(v: u64) -> Result<TransporterType> {
        match v {
            0 => Ok(TransporterType::Virtio),
            1 => Ok(TransporterType::Dummy),
            _ => Err(TransporterDeviceConfigError::InvalidTransporterType),
        }
    }

    
}


///This is used in order to handle multiple transporters
pub trait TransporterInterface:std::fmt::Debug + Send + Sync /* + DowncastSync */ {
    /// Gives the type of a transporter
    fn kind(&self) -> TransporterType;
    /// Configures the transporter for it to be used with the guest Observer
    fn config(&mut self) -> ObsTransporterDeviceConfig;
    /// Transporter id
    fn id(&self) -> u32;
    /// as any
    fn as_any(&self) -> &dyn std::any::Any;
    /*/// to concrete virtio device 
    fn as_virtio(self) -> Option<Box<ObsTransporterDevice>>;
     /// accept a visitor
    fn accept(&mut self, visitor: &mut dyn TransporterVisitor); */
}

//impl_downcast!(sync TransporterInterface);
/* 
pub trait TransporterVisitor {
    fn visit_virtio(&mut self, transporter: &ObsTransporterDevice);
}
 */
/// Errors associated with the operations allowed on the obs_transporter device.
#[derive(Debug)]
pub enum TransporterDeviceConfigError {
    /// The user made a request on an inexistent obs_transporter device.
    DeviceNotFound,
    /// Device not activated yet.
    DeviceNotActive,
    /// Failed to create a obs_transporter device.
    CreateFailure(crate::devices::virtio::obs_transporter::Error),
    /// Failed to update the configuration of the obs_transporter device.
    UpdateFailure(std::io::Error),
    /// Invalid transporter type 
    InvalidTransporterType
}
//TODO fill in all the required errors texts here
impl fmt::Display for TransporterDeviceConfigError {
    fn fmt(&self, f: &mut fmt::Formatter) -> std::fmt::Result {
        use self::TransporterDeviceConfigError::*;
        match self {
            DeviceNotFound => write!(f, "No Observer transporter device found."),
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

impl From<ObservationVirtioError> for TransporterDeviceConfigError {
    fn from(error: ObservationVirtioError) -> Self {
        match error {
            ObservationVirtioError::DeviceNotFound => Self::DeviceNotFound,
            ObservationVirtioError::DeviceNotActive => Self::DeviceNotActive,
            ObservationVirtioError::InterruptError(io_error) => Self::UpdateFailure(io_error),
            e => Self::CreateFailure(e),
        }
    }
}

type Result<T> = std::result::Result<T, TransporterDeviceConfigError>;

/// This struct represents the strongly typed equivalent of the json body
/// from ObsTransporter related requests.
#[derive(Clone, Debug, Default, PartialEq,Eq,Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ObsTransporterConfigFromAPI {
    ///This is used to determine the type of transporter : 0 for virtio
    pub reserved:u64,
}

impl From<ObsTransporterDeviceConfig> for ObsTransporterConfigFromAPI {
    fn from(state: ObsTransporterDeviceConfig) -> Self {
        ObsTransporterConfigFromAPI {
            reserved: state.reserved,
        }
    }
}

/// The data fed into a obs_transporter update request.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ObsTransporterDeviceUpdateConfig {
    ///This used to lock a rank until shutdown
    pub reserved:u64
}

/* #[derive(Default, Debug)]
/// A builder for `ObsTransporterDevice` devices from 'ObsTransporterConfigFromAPI'.
pub struct ObserverDeviceBuilder {
    //inner: Option<MutexObserverTransportDevice>,
    ///List of ObsTransporter devices
    pub list: VecDeque<Arc<Mutex<Box<dyn TransporterInterface>>>>
    //pub list: VecDeque<MutexObserverTransportDevice>
} */


#[derive(Default, Debug)]
/// A builder for `ObsTransporterDevice` devices from 'ObsTransporterConfigFromAPI'.
pub struct ObserverDeviceBuilder {
    //inner: Option<MutexObserverTransportDevice>,
    ///List of ObsTransporter devices
    pub list: VecDeque<Arc<Mutex<Box<ObsTransporterDevice>>>>
    //pub list: VecDeque<MutexObserverTransportDevice>
}


/* #[cfg(not(test))]
impl Default for ObserverDeviceBuilder {
    fn default() -> ObserverDeviceBuilder {
        ObserverDeviceBuilder { inner: None }
    }
} */

impl ObserverDeviceBuilder {
     /// Constructor for transporter devices. It initializes an empty LinkedList.
     pub fn new() -> Self {
        Self {
            //list: VecDeque::<MutexObserverTransportDevice>::new(),
            //list: VecDeque::<Arc<Mutex<Box<dyn TransporterInterface>>>>::new(),
            list: VecDeque::<Arc<Mutex<Box<ObsTransporterDevice>>>>::new(),
        }
    }


      /// Inserts an existing  device.
      /* pub fn add_device(&mut self, obs_transporter_device: MutexObserverTransportDevice) {
        self.list.push_back(obs_transporter_device);

    } */
    /* pub fn add_device(&mut self, obs_transporter_device: Arc<Mutex<Box<dyn TransporterInterface>>>) {
        self.list.push_back(obs_transporter_device);

    } */
    pub fn add_device(&mut self, obs_transporter_device: Arc<Mutex<Box<ObsTransporterDevice>>>) {
        self.list.push_back(obs_transporter_device);

    }
    /// Gets the index of the device with the specified `id` if it exists in the list.
    fn get_index_from_transporter_id(&self, id:u32) -> Option<usize> {
        self.list
            .iter()
            .position(|b| b.lock().expect("Poisoned lock").id().eq(&id))
    }
     /// Inserts a device in the devices list using the specified configuration.
    /// If a device with the same id already exists, it will overwrite it.
    pub fn insert(&mut self, config: ObsTransporterConfigFromAPI) -> Result<()> {
        // check the type of the transporter

        //TODO use this code in order to make this more flexible and create various transporter types
        match TransporterType::try_from(config.reserved) {
            Ok(kind) => {
                //let obs_transporter_dev: Arc<Mutex<Box<dyn TransporterInterface>>>;
                let obs_transporter_dev: Arc<Mutex<Box<ObsTransporterDevice>>>;
                let data;
                match kind {
                    TransporterType::Virtio => {
                        data = Self::create_obs_transporter_virtio_device(config);
                        if data.is_ok() {
                            //obs_transporter_dev = Arc::new(Mutex::new(data.unwrap()));
                            obs_transporter_dev = Arc::new(Mutex::new(Box::new(data.unwrap())));
                            self.list.push_back(obs_transporter_dev); 
                            Ok(())
                        } else {
                            Err(data.unwrap_err())
                        }
                    
                    },
                    TransporterType::Dummy => {
                        data = Self::create_obs_transporter_virtio_device(config);
                        if data.is_ok() {
                            obs_transporter_dev = Arc::new(Mutex::new(Box::new(data.unwrap())));
                            self.list.push_back(obs_transporter_dev); 
                            Ok(())
                        } else {
                            Err(data.unwrap_err())
                        }
                    },
                }
            },
            Err(e) => Err(e),
        }
/*         let obs_transporter_dev = Arc::new(Mutex::new(Self::create_obs_transporter_device(config)?));
        self.list.push_back(obs_transporter_dev);  */
/*         Ok(()) */
    }
    ///Creates a new virtio device 
    pub fn create_obs_transporter_virtio_device( obs_transporter_config:ObsTransporterConfigFromAPI ) -> Result<ObsTransporterDevice> {
        ObsTransporterDevice::new(obs_transporter_config.reserved)
        .map_err(TransporterDeviceConfigError::CreateFailure)
    }

   /// Returns a vec with the structures used to configure the devices.
    pub fn configs(&self) -> Vec<ObsTransporterConfigFromAPI> {
        let mut ret = vec![];
        for obs_transporter in &self.list {
            ret.push(ObsTransporterConfigFromAPI::from(obs_transporter.lock().unwrap().config()));
        }
        ret
    }

}

#[cfg(test)]
pub(crate) mod tests {
    use std::ops::Deref;

    use crate::devices;

    use super::*;

    pub(crate) fn default_config() -> ObsTransporterConfigFromAPI {
        ObsTransporterConfigFromAPI {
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
        let config = ObsTransporterDeviceConfig::default();
        let mut devs = ObserverDeviceBuilder::new();
        assert!(devs.insert(config.into()).is_ok());
        assert_eq!(devs.list.len(), 1);
    }

    #[test]
    fn test_device_config() {
        let config = ObsTransporterDeviceConfig::default();
        let mut devs = ObserverDeviceBuilder::new();
        assert!(devs.insert(config.into()).is_ok());
        let configs = devs.configs();
        assert_eq!(configs.len(),1);
    }

    #[test] 
    fn test_add_device() {
        let mut devs = ObserverDeviceBuilder::new();
        let transporter = ObsTransporterDevice::new(0).unwrap();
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
