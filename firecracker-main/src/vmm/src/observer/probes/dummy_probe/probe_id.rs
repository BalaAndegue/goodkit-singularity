use crate::observer::probes_ids::OBSERVER_PROBE_TYPE_DUMMY;


///Probe name
pub const OBSERVER_PROBE_NAME_DUMMY: &str = "DUMMY PROBE";

// Probe events :
/// Start a stream
pub const DUMMY_START_STREAM:u32 =0x1;
/// Stop a stream
pub const DUMMY_STOP_STREAM: u32 = 0x2;
/// Get a Dummy content
pub const DUMMY_GET_DUMMY_CONTENT: u32 = 0x3;

// Request ids
///Request id start stream dummy 
pub const REG_DUMMY_START_STREAM :u32 = OBSERVER_PROBE_TYPE_DUMMY | DUMMY_START_STREAM;
/// Requet to stop stream
pub const REG_DUMMY_STOP_STREAM :u32 = OBSERVER_PROBE_TYPE_DUMMY | DUMMY_STOP_STREAM;
/// Request to get content
pub const REG_GET_DUMMY_CONTENT :u32 = OBSERVER_PROBE_TYPE_DUMMY | DUMMY_GET_DUMMY_CONTENT;
