use std::{sync::{Arc, Mutex}};

use utils::vm_memory::{GuestMemoryMmap};

use crate::{observer::{controller::VMMProbeManager, request_parser::{get_probe_location, get_probe_type, OBSERVER_PROBE_LOCATION_VMM}, vcpu_handler::utils::ObservationError}};

use super::utils::{Request, Response};

///Transport controller interface, used by the transporter to send data to the observer. 
pub trait TransportControllerInterface {
    ///Dispatch a requests to hit the right probe
    fn request_dispatch(&mut self, request: Request,mem: &GuestMemoryMmap) -> Result<Response,ObservationError>;
}

/// Transport controller that handles the transport (incoming requests from the concrete transporter)
#[derive(Debug)]
pub struct TransportController {
    /// in order to get access to probes
    probe_manager : Arc<Mutex<VMMProbeManager>>
}

impl TransportController{
    ///Constructor of the transport controller
    /// argument :
    /// `probe_manager` : This is the object that creates and contains all the used probes in the observer
    pub fn new(probe_manager: Arc<Mutex<VMMProbeManager>>) ->  Result<TransportController, ObservationError> {
        Ok(
            TransportController{
                probe_manager,
            }
        )
    }
}

impl TransportControllerInterface for TransportController {

    //TODO can we just write data to the memory directly to avoid copies? this will imply to pass the memory object there
    fn request_dispatch(&mut self, request: Request, mem: &GuestMemoryMmap) -> Result<Response,ObservationError> {
        if get_probe_location(request.req_type) == OBSERVER_PROBE_LOCATION_VMM {
            let id = get_probe_type(request.req_type);
            match self.probe_manager.lock().unwrap().get_probe(&id) {
                Some(probe) => probe.handle_request(request, mem),
                None => Err(ObservationError::ProbeDoesNotExist)
            }
        } else {
            Err(ObservationError::ErrorLocationNotVMM)
        }
    }

}






/* 
#[cfg(test)]
mod tests {
use std::ptr::null_mut;

use utils::{eventfd::EventFd, vm_memory::GuestAddress};

use crate::{observer::{controller::VMMObserverProbe, probes::dummy_probe::probe_id::REG_GET_DUMMY_CONTENT, utils::U8Ptr}, VMM_PROBE};

use crate::PROBE_TYPE;
use crate::observer::request_parser::PROBE_TYPE_SHIFT;
use crate::observer::request_parser::PROBE_TYPE_MASK;
use super::*;


// Fonction utilitaire pour créer un gestionnaire de sondes avec des sondes fictives pour les tests
fn create_probe_manager() -> Arc<Mutex<VMMProbeManager>> {
let probe_manager = Arc::new(Mutex::new(VMMProbeManager::new().unwrap()));
{
let mut manager_lock = probe_manager.lock().unwrap();
manager_lock.add_dummy_probe(vec![]).unwrap(); // Ajouter une sonde factice pour les tests
let _ = manager_lock.observer_register_probe(2, Box::new(MockProbe { probe_id: 99 }));
}
probe_manager
}

// Sondes fictives pour les tests
struct MockProbe {
probe_id: u32,
}

impl VMMObserverProbe for MockProbe {
fn send(&mut self, _: u64) {}
fn start_observation(&mut self) {}
fn stop_observation(&mut self) {}
fn send_to_guest_observer(&mut self, _: u64) {}
fn get_name(&self) -> &str {
"Mock Probe"
}
fn get_probe_id(&self) -> u32 {
self.probe_id
}
fn handle_request(&mut self, _: Request) -> Result<Response, ObservationError> {
Ok(Response::default())
}
}

#[test]
fn test_new_transport_controller() {
// Créer un gestionnaire de sondes factice pour les tests
let probe_manager = create_probe_manager();

// Créer un contrôleur de transport
let transport_controller = TransportController::new(probe_manager.clone()).unwrap();

// Vérifier que le contrôleur de transport a été créé avec succès
assert!(transport_controller.probe_manager.lock().unwrap().get_nb_probes() == 2);
}

#[test]
fn test_request_dispatch_vmm_probe() {
// Créer un gestionnaire de sondes factice pour les tests
let probe_manager = create_probe_manager();

// Créer un contrôleur de transport
let mut transport_controller = TransportController::new(probe_manager.clone()).unwrap();

// Créer une demande pour une sonde VMM
let request = Request {
req_type: REG_GET_DUMMY_CONTENT, // Suppose que c'est une demande pour une sonde VMM
payload: GuestAddress(0),
req_id: 0,
    payload_size: 0,
    response_address: utils::vm_memory::GuestAddress(0),
    };

// Dispatch de la demande
let result = transport_controller.request_dispatch(request);

// Vérifier que la demande a été correctement acheminée à la sonde
assert!(result.is_ok());
}

#[test]
fn test_request_dispatch_non_vmm_probe() {
    // Créer un gestionnaire de sondes factice pour les tests
    let probe_manager = create_probe_manager();

    // Créer un contrôleur de transport
    let mut transport_controller = TransportController::new(probe_manager.clone()).unwrap();

    // Créer une demande pour une sonde non VMM
    let request = Request {
        req_type: 1, // Suppose que c'est une demande pour une sonde non VMM
        payload: GuestAddress(0),
        req_id: 0,
        payload_size: 0,
        response_address: GuestAddress(0),

    };

    // Dispatch de la demande
    let result = transport_controller.request_dispatch(request);

    // Vérifier qu'une erreur est renvoyée car la demande n'est pas destinée à une sonde VMM
    assert!(result.is_err());
    assert!(result.unwrap_err().is_error_location_not_vmm());
}

#[test]
fn test_request_dispatch_nonexistent_probe() {
    // Créer un gestionnaire de sondes vide pour les tests
    let probe_manager = Arc::new(Mutex::new(VMMProbeManager::new().unwrap()));

    // Créer un contrôleur de transport
    let mut transport_controller = TransportController::new(probe_manager.clone()).unwrap();

    // Créer une demande pour une sonde VMM avec une ID de sonde inexistante
    let request = Request {
        req_type: OBSERVER_PROBE_LOCATION_VMM | 999, // ID de sonde inexistante
        payload: GuestAddress(0),
        req_id: 0,
        payload_size: 0,
        response_address: GuestAddress(0),
    };

    // Dispatch de la demande
    let result = transport_controller.request_dispatch(request);

    // Vérifier qu'une erreur est renvoyée car la sonde n'existe pas
    assert!(result.is_err());
    assert!(result.unwrap_err().is_probe_does_not_exist());
}

#[test]
fn test_transport_controller_integration() {
    // Créer un gestionnaire de sondes factice pour les tests
    let probe_manager = create_probe_manager();

    // Créer un contrôleur de transport
    let mut transport_controller = TransportController::new(probe_manager.clone()).unwrap();

    // Créer une demande pour une sonde VMM
    let request_vmm = Request {
        req_type: REG_GET_DUMMY_CONTENT, // Suppose que c'est une demande pour une sonde VMM
        payload: GuestAddress(0),
        req_id: 0,
        payload_size: 0,
        response_address: GuestAddress(0),
    };

    // Créer une demande pour une sonde non VMM
    let request_non_vmm = Request {
        req_type: 0xFFFFFFFF & !OBSERVER_PROBE_LOCATION_VMM, // Suppose que c'est une demande pour une sonde non VMM
        payload: GuestAddress(0),
        req_id: 0,
        payload_size: 0,
        response_address:GuestAddress(0),
    };
    // Créer une demande pour une sonde non VMM
    let request_second = Request {
        req_type: VMM_PROBE!(2) | 0, // Suppose que c'est une demande pour une sonde non VMM
        payload: GuestAddress(0),
        req_id: 0,
        payload_size: 0,
        response_address: GuestAddress(0),
    };

    // Dispatch de la demande VMM
    let result_vmm = transport_controller.request_dispatch(request_vmm);
    // Dispatch de la demande non VMM
    let result_non_vmm = transport_controller.request_dispatch(request_non_vmm);
    let result_second = transport_controller.request_dispatch(request_second);

    // Vérifier que les demandes ont été correctement acheminées aux sondes respectives
    assert!(result_vmm.is_ok());
    assert!(result_non_vmm.is_err());
    println!("first {:x} azerty {:#?}", 0xFFFFFFFF & !OBSERVER_PROBE_LOCATION_VMM, result_non_vmm);
    assert!(result_non_vmm.unwrap_err().is_error_location_not_vmm());
    assert!(result_second.is_ok());
}
}
*/
