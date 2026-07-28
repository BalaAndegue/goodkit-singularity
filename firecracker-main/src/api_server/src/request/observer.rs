use vmm::logger::{IncMetric, METRICS};
use vmm::vmm_config::boot_source::BootSourceConfig;
use vmm::cpu_config::templates::CustomCpuTemplate;
use vmm::vmm_config::drive::{BlockDeviceConfig, BlockDeviceUpdateConfig};
use vmm::vmm_config::machine_config::{MachineConfig, MachineConfigUpdate};
use vmm::vmm_config::observer::ObsTransporterConfigFromAPI;

use super::super::VmmAction;
use crate::parsed_request::{method_to_error, Error, ParsedRequest, checked_id};
use crate::request::{Body, StatusCode,Method};
//TODO add observer commands to swagger
pub(crate) fn parse_put_observer_boot_source(body: &Body) -> Result<ParsedRequest, Error> {
    METRICS.put_api_requests.boot_source_count.inc();
    Ok(ParsedRequest::new_sync(VmmAction::ConfigureObserverBootSource(
        serde_json::from_slice::<BootSourceConfig>(body.raw()).map_err(|err| {
            METRICS.put_api_requests.boot_source_fails.inc();
            err
        })?,
    )))
}
//Machine config
pub(crate) fn parse_get_observer_machine_config() -> Result<ParsedRequest, Error> {
    METRICS.get_api_requests.machine_cfg_count.inc();
    Ok(ParsedRequest::new_sync(VmmAction::GetObserverMachineConfig))
}


pub(crate) fn parse_put_observer_machine_config(body: &Body) -> Result<ParsedRequest, Error> {
    METRICS.put_api_requests.machine_cfg_count.inc();
    let config = serde_json::from_slice::<MachineConfig>(body.raw()).map_err(|err| {
        METRICS.put_api_requests.machine_cfg_fails.inc();
        err
    })?;

    // Check for the presence of deprecated `cpu_template` field.
    let mut deprecation_message = None;
    if config.cpu_template.is_some() {
        // `cpu_template` field in request is deprecated.
        METRICS.deprecated_api.deprecated_http_api_calls.inc();
        deprecation_message = Some("PUT /machine-config: cpu_template field is deprecated.");
    }

    // Convert `MachineConfig` to `MachineConfigUpdate`.
    let config_update = MachineConfigUpdate::from(config);
    println!("Parsed machine config update: {:?}", config_update);
    // Construct the `ParsedRequest` object.
    let mut parsed_req = ParsedRequest::new_sync(VmmAction::UpdateObserverConfiguration(config_update));
    // If `cpu_template` was present, set the deprecation message in `parsing_info`.
    if let Some(msg) = deprecation_message {
        parsed_req.parsing_info().append_deprecation_message(msg);
    }
    Ok(parsed_req)
}

pub(crate) fn parse_patch_observer_machine_config(body: &Body) -> Result<ParsedRequest, Error> {
    METRICS.patch_api_requests.machine_cfg_count.inc();
    let config_update =
        serde_json::from_slice::<MachineConfigUpdate>(body.raw()).map_err(|err| {
            METRICS.patch_api_requests.machine_cfg_fails.inc();
            err
        })?;

    if config_update.is_empty() {
        return method_to_error(Method::Patch);
    }

    // Check for the presence of deprecated `cpu_template` field.
    let mut deprecation_message = None;
    if config_update.cpu_template.is_some() {
        // `cpu_template` field in request is deprecated.
        METRICS.deprecated_api.deprecated_http_api_calls.inc();
        deprecation_message = Some("PATCH /machine-config: cpu_template field is deprecated.");
    }

    // Construct the `ParsedRequest` object.
    let mut parsed_req = ParsedRequest::new_sync(VmmAction::UpdateObserverConfiguration(config_update));
    // If `cpu_template` was present, set the deprecation message in `parsing_info`.
    if let Some(msg) = deprecation_message {
        parsed_req.parsing_info().append_deprecation_message(msg);
    }

    Ok(parsed_req)
}


//CPu
pub(crate) fn parse_put_observer_cpu_config(body: &Body) -> Result<ParsedRequest, Error> {
    METRICS.put_api_requests.cpu_cfg_count.inc();

    // Convert the API request into a a deserialized/binary format
    Ok(ParsedRequest::new_sync(VmmAction::PutObserverCpuConfiguration(
        CustomCpuTemplate::try_from(body.raw()).map_err(|err| {
            METRICS.put_api_requests.cpu_cfg_fails.inc();
            Error::SerdeJson(err)
        })?,
    )))
}

//Drives

pub(crate) fn parse_put_observer_drive(
    body: &Body,
    id_from_path: Option<&str>,
) -> Result<ParsedRequest, Error> {
    //TODO include metrics
    METRICS.put_api_requests.drive_count.inc();
    let id = if let Some(id) = id_from_path {
        checked_id(id)?
    } else {
        METRICS.put_api_requests.drive_fails.inc();
        return Err(Error::EmptyID);
    };

    let device_cfg = serde_json::from_slice::<BlockDeviceConfig>(body.raw()).map_err(|err| {
        METRICS.put_api_requests.drive_fails.inc();
        err
    })?;
    
    if id != device_cfg.drive_id {
        METRICS.put_api_requests.drive_fails.inc();
        Err(Error::Generic(
            StatusCode::BadRequest,
            "The id from the path does not match the id from the body!".to_string(),
        ))
    } else {
        Ok(ParsedRequest::new_sync(VmmAction::InsertObserverBlockDevice(
            device_cfg,
        )))
    }
}

pub(crate) fn parse_patch_observer_drive(
    body: &Body,
    id_from_path: Option<&str>,
) -> Result<ParsedRequest, Error> {
    METRICS.patch_api_requests.drive_count.inc();
    let id = if let Some(id) = id_from_path {
        checked_id(id)?
    } else {
        METRICS.patch_api_requests.drive_fails.inc();
        return Err(Error::EmptyID);
    };

    let block_device_update_cfg: BlockDeviceUpdateConfig =
        serde_json::from_slice::<BlockDeviceUpdateConfig>(body.raw()).map_err(|err| {
            METRICS.patch_api_requests.drive_fails.inc();
            err
        })?;

    if id != block_device_update_cfg.drive_id {
        METRICS.patch_api_requests.drive_fails.inc();
        return Err(Error::Generic(
            StatusCode::BadRequest,
            String::from("The id from the path does not match the id from the body!"),
        ));
    }

    // Validate request - we need to have at least one parameter set:
    // - path_on_host
    // - rate_limiter
    if block_device_update_cfg.path_on_host.is_none()
        && block_device_update_cfg.rate_limiter.is_none()
    {
        METRICS.patch_api_requests.drive_fails.inc();
        return Err(Error::Generic(
            StatusCode::BadRequest,
            String::from(
                "Please specify at least one property to patch: path_on_host, rate_limiter.",
            ),
        ));
    }

    Ok(ParsedRequest::new_sync(VmmAction::UpdateObserverBlockDevice(
        block_device_update_cfg,
    )))
}

//TODO add an observer id to this request such that each observer has a specific transporter. 
//transporters have different parameters
/// Set the transporter to use for the observer 
pub(crate) fn parse_put_transporter_observer(
    body: &Body
)-> Result<ParsedRequest, Error> {
    
    let config = serde_json::from_slice::<ObsTransporterConfigFromAPI>(body.raw()).map_err(|err| {
            METRICS.put_api_requests.machine_cfg_fails.inc();
            err
        })?;
    Ok(ParsedRequest::new_sync(VmmAction::InsertObsTransporterDevice(config)))
}


