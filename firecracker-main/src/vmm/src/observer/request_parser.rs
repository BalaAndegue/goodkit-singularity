/// Mask for unused bits
pub const UNUSED_MASK: u32 = 0xFFFFFFF;

/// Observer request mask 
pub const OBSERVER_REQUEST_MASK: u32 = 0x01FE0000;

/// Mask for probe location
pub const PROBE_LOCATION_MASK: u32 = 0x00010000;

/// Mask for probe type
pub const PROBE_TYPE_MASK: u32 = 0xFF00;

/// Mask for request type
pub const REQUEST_TYPE_MASK: u32 = 0xFF;

/// Shift for unused bits
pub const UNUSED_SHIFT: u32 = 25;

///Observer request shift
pub const OBSERVER_REQUEST_SHIFT: u32 = 17;

/// Shift for probe location
pub const PROBE_LOCATION_SHIFT: u32 = 16;

/// Shift for probe type
pub const PROBE_TYPE_SHIFT: u32 = 8;

/// Probe location in VMM observer
pub const OBSERVER_PROBE_LOCATION_VMM: u32 = 0x10000;

/// Probe location in guest observer
pub const OBSERVER_PROBE_LOCATION_GUEST_OBSERVER: u32 = 0x0;

 /// Macro to generate the probe type from mask
 #[macro_export]
 macro_rules! PROBE_TYPE {
     ($probe_type:expr) => {
         (($probe_type) << PROBE_TYPE_SHIFT) & PROBE_TYPE_MASK
     };
 }

 ///  Macro to generate the 'lcoated at VMM' from mask
 #[macro_export]
 macro_rules! PROBE_LOCATION {
     ($vmm:expr) => {
         (($vmm) << PROBE_LOCATION_SHIFT) & PROBE_LOCATION_MASK
     };
 }

 ///  Macro to generate the request type from mask
 #[macro_export]
 macro_rules! REQUEST_TYPE {
     ($request_type:expr) => {
         ($request_type) & REQUEST_TYPE_MASK
     };
 }

 ///A VMM probe type
 #[macro_export]
 macro_rules! VMM_PROBE {
     ($probe_type:expr) => {
         OBSERVER_PROBE_LOCATION_VMM | PROBE_TYPE!($probe_type)
     };
 }

 /// observer request type 
#[macro_export]
macro_rules! OBSERVER_REQUEST {
    ($probe_type:expr) => {
        (($probe_type) << OBSERVER_REQUEST_SHIFT) & OBSERVER_REQUEST_MASK
    };
}


/// Get probe location 1 there are constants for them : 
/// 
/// 
/// - `OBSERVER_PROBE_LOCATION_VMM` for the VMM 
/// - `OBSERVER_PROBE_LOCATION_GUEST_OBSERVER` for the guest observer
pub fn get_probe_location(data: u32) -> u32 {
    data  & PROBE_LOCATION_MASK
}

/// Get probe type.
pub fn get_probe_type(data: u32) -> u32 {
    (data & PROBE_TYPE_MASK) >> PROBE_TYPE_SHIFT
}

/// Get the observer request type
pub fn get_observer_request(data: u32) -> u32 {
    (data & OBSERVER_REQUEST_MASK) >> OBSERVER_REQUEST_SHIFT
}

/// Get the probe request type
pub fn get_request_type(data: u32) -> u32 {
    data & REQUEST_TYPE_MASK
}


#[cfg(test)]
mod tests {
    use super::*;

    /// Test scenario: Get probe location from data.
    #[test]
    fn test_get_probe_location() {
        // Normal case: VMM probe location
        let data_vmm = VMM_PROBE!(5);
        assert_eq!(get_probe_location(data_vmm), OBSERVER_PROBE_LOCATION_VMM);

        // Boundary case: Guest observer probe location
        let data_guest_observer = OBSERVER_PROBE_LOCATION_GUEST_OBSERVER | PROBE_TYPE!(5);
        assert_eq!(get_probe_location(data_guest_observer), OBSERVER_PROBE_LOCATION_GUEST_OBSERVER);
    }

    /// Test scenario: Get probe type from data.
    #[test]
    fn test_get_probe_type() {
        // Normal case
        let data_normal = VMM_PROBE!(5);
        assert_eq!(get_probe_type(data_normal), 5);

        // Boundary case: Lowest possible value
        let data_lowest = PROBE_TYPE!(0);
        assert_eq!(get_probe_type(data_lowest), 0);

        // Boundary case: Highest possible value
        let data_highest = PROBE_TYPE!(0xFF);
        assert_eq!(get_probe_type(data_highest), 0xFF);
    }

    /// Test scenario: Get request type from data.
    #[test]
    fn test_get_request_type() {
        // Normal case
        let data_normal = VMM_PROBE!(5) | 0x42;
        assert_eq!(get_request_type(data_normal), 0x42);

        // Boundary case: Lowest possible value
        let data_lowest = VMM_PROBE!(5) | 0x00;
        assert_eq!(get_request_type(data_lowest), 0x00);

        // Boundary case: Highest possible value
        let data_highest = VMM_PROBE!(5) | 0xFF;
        assert_eq!(get_request_type(data_highest), 0xFF);
    }
}
