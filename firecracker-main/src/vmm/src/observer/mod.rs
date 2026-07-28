///This module contains the comunication tool with the guest OS.
pub mod obs_transport;
///Vcpu probes. access the vcpu content. 
pub mod vcpu_handler;
///Request router and parser
pub mod request_parser;
///Module for probes
pub mod probes;
///Probe ids
pub mod probes_ids;
/// controller
pub mod controller;
/// for utilities
pub mod utils;