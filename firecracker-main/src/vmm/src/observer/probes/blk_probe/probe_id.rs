use crate::observer::probes_ids::OBSERVER_PROBE_TYPE_BLK;


///Probe name
pub const OBSERVER_PROBE_NAME_BLK: &str = "BLK PROBE";

// Probe events :
/// Start a stream
pub const BLK_START_STREAM:u32 =0x1;
/// Stop a stream
pub const BLK_STOP_STREAM: u32 = 0x2;
/// Read the counter content
pub const BLK_FLUSH_BLK : u32 = 0x3;
/// Pop a request from the request queue
pub const BLK_POP_REQ_QUEUE: u32 = 0x4;

// Request ids
///Request id start stream dummy 
pub const REG_BLK_START_STREAM :u32 = OBSERVER_PROBE_TYPE_BLK | BLK_START_STREAM;
/// Requet to stop stream
pub const REG_BLK_STOP_STREAM :u32 = OBSERVER_PROBE_TYPE_BLK | BLK_STOP_STREAM;
/// Request to get stats on virtual disk
pub const REG_FLUSH_BLK :u32 = OBSERVER_PROBE_TYPE_BLK | BLK_FLUSH_BLK;
/// Request to get blk requests, in order
pub const REG_POP_REQ_QUEUE :u32 = OBSERVER_PROBE_TYPE_BLK | BLK_POP_REQ_QUEUE;
