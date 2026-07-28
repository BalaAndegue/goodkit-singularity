

use crate::observer::request_parser::PROBE_TYPE_MASK;
use crate::observer::request_parser::PROBE_TYPE_SHIFT;
use crate::observer::request_parser::OBSERVER_PROBE_LOCATION_VMM;
use crate::PROBE_TYPE;
pub use crate::VMM_PROBE;


/*
Probes have an id that goes from 0 to 255. That id is shifted to the left by 8. in order to fit in request type ids. 
*/

///Id for the observer configuration probe. This is used to configure the obserever features in the VMM from the observer
/// It can also be used to inject events from the VMM to the observer
pub const OBSERVER_PROBE_TYPE_CONF:u32 = VMM_PROBE!(0);
///Id for a dummy probe.
pub const OBSERVER_PROBE_TYPE_DUMMY:u32 = VMM_PROBE!(1);
///Id for a blk probe.
pub const OBSERVER_PROBE_TYPE_BLK:u32 = VMM_PROBE!(2);
