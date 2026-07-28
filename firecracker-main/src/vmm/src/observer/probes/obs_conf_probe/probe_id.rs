use crate::observer::probes_ids::OBSERVER_PROBE_TYPE_CONF;


///Probe name
pub const OBSERVER_PROBE_NAME_CONF: &str = "OBSERVER CONFIGURATION PROBE";

// Probe events :

// Request ids
/// id for the setup second EPT request. It adds mappings to a ring buffer on a vcpu. 
pub const REQ_SETUP_SECOND_EPT :u32 = OBSERVER_PROBE_TYPE_CONF | 0x1;

/// const to represent the target memory
pub const REQ_SETUP_TARGET_MEMORY :u32 = OBSERVER_PROBE_TYPE_CONF | 0x2;

///const to represent the request of symbols table 
pub const REQ_SETUP_SYMBOLS_TABLE :u32 = OBSERVER_PROBE_TYPE_CONF | 0x3;

///Probe log in terminal 
pub const REQUEST_LOG_IN_VMM_TERMINAL :u32 = OBSERVER_PROBE_TYPE_CONF | 0x41;

///Probe log to external source 
pub const REQUEST_LOG_TO_EXTERNAL_DESTINATION: u32 = OBSERVER_PROBE_TYPE_CONF | 0x42;

///Requesting a target reboot
pub const REQUEST_TARGET_REBOOT: u32 = OBSERVER_PROBE_TYPE_CONF | 0x5;

/// Requesting list of function
pub const REQUEST_SETUP_ALLOWED_FUNCTION :u32 = OBSERVER_PROBE_TYPE_CONF | 0x6;