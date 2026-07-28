use std::{collections::HashSet, ffi::CString, fmt, mem::size_of, os::fd::{AsRawFd, RawFd}, ptr::null_mut, sync::{Arc, Mutex}};

use kvm_bindings::{KVMIO, _IOC_DIRSHIFT, _IOC_NRSHIFT, _IOC_SIZESHIFT, _IOC_TYPESHIFT, _IOC_WRITE};
use utils::{ioctl_ioc_nr, ioctl_iow_nr, vm_memory::{ByteValued, GuestAddress}};
use kvm_ioctls::VcpuFd;
use super::obs_transport::utils::RingBufferAddr;
use utils::ioctl::ioctl_with_ref;
/// Wrapper for mutable pointer to u64
#[derive(Clone, Copy, Debug)]
pub struct U64Ptr(pub *mut u64);

/// Safety: Allows sending U64Ptr between threads
unsafe impl Send for U64Ptr {}

/// Safety: Allows sharing U64Ptr between threads
unsafe impl Sync for U64Ptr {}

impl Default for U64Ptr {
    fn default() -> Self {
        Self(std::ptr::null_mut())
    }
}

impl U64Ptr {
    /// Converts to mutable pointer to u8
    pub fn to_u8_ptr(&self) -> U8Ptr {
        U8Ptr(self.0 as *mut u8)
    }

    /// Converts to mutable pointer to u32
    pub fn to_u32_ptr(&self) -> U32Ptr {
        U32Ptr(self.0 as *mut u32)
    }

    /// Duplicates the pointer
    pub fn duplicate(&self) -> U64Ptr {
        U64Ptr(self.0)
    }

    /// Creates U64Ptr from const pointer to u64
    pub fn from_const_ptr(ptr: *const u64) -> U64Ptr {
        U64Ptr(ptr as *mut u64)
    }

    /// Creates U64Ptr from array of u8
    pub fn from_array(array: &mut [u8]) -> U64Ptr {
        U64Ptr(array.as_mut_ptr() as *mut u64)
    }

    /// Creates U64Ptr from array of u64
    pub fn from_array_u64(array: &mut [u64]) -> U64Ptr {
        U64Ptr(array.as_mut_ptr())
    }
}

/// Wrapper for mutable pointer to u32
#[derive(Clone, Copy, Debug)]
pub struct U32Ptr(pub *mut u32);

/// Safety: Allows sending U32Ptr between threads
unsafe impl Send for U32Ptr {}

/// Safety: Allows sharing U32Ptr between threads
unsafe impl Sync for U32Ptr {}

impl Default for U32Ptr {
    fn default() -> Self {
        Self(std::ptr::null_mut())
    }
}

impl U32Ptr {
    /// Converts to mutable pointer to u8
    pub fn to_u8_ptr(&mut self) -> U8Ptr {
        U8Ptr(self.0 as *mut u8)
    }

    /// Converts to mutable pointer to u64
    pub fn to_u64_ptr(&mut self) -> U64Ptr {
        U64Ptr(self.0 as *mut u64)
    }

    /// Creates U32Ptr from array of u8
    pub fn from_array(array: &mut [u8]) -> U32Ptr {
        U32Ptr(array.as_mut_ptr() as *mut u32)
    }

    /// Creates U32Ptr from array of u64
    pub fn from_array_u64(array: &mut [u64]) -> U64Ptr {
        U64Ptr(array.as_mut_ptr())
    }
}

/// Wrapper for mutable pointer to i32
#[derive(Clone, Copy, Debug)]
pub struct I32Ptr(pub *mut i32);

/// Safety: Allows sending I32Ptr between threads
unsafe impl Send for I32Ptr {}

/// Safety: Allows sharing I32Ptr between threads
unsafe impl Sync for I32Ptr {}




impl Default for I32Ptr {
    fn default() -> Self {
        Self(std::ptr::null_mut())
    }
}

impl I32Ptr {
    /// Converts to mutable pointer to u8
    pub fn to_u8_ptr(&mut self) -> U8Ptr {
        U8Ptr(self.0 as *mut u8)
    }

    /// Converts to mutable pointer to u64
    pub fn to_u64_ptr(&mut self) -> U64Ptr {
        U64Ptr(self.0 as *mut u64)
    }

    /// Creates I32Ptr from U64Ptr
    pub fn from_u64_ptr(ptr: U64Ptr) -> I32Ptr {
        I32Ptr(ptr.0 as *mut i32)
    }

    /// Creates I32Ptr from array of u8
    pub fn from_array(array: &mut [u8]) -> U32Ptr {
        U32Ptr(array.as_mut_ptr() as *mut u32)
    }

    /// Creates I32Ptr from array of u64
    pub fn from_array_u64(array: &mut [u64]) -> U64Ptr {
        U64Ptr(array.as_mut_ptr())
    }
}

/// Wrapper for mutable pointer to u8
#[derive(Clone, Copy, Debug)]
pub struct U8Ptr(pub *mut u8);

/// Safety: Allows sending U8Ptr between threads
unsafe impl Send for U8Ptr {}

/// Safety: Allows sharing U8Ptr between threads
unsafe impl Sync for U8Ptr {}

impl Default for U8Ptr {
    fn default() -> Self {
        Self(std::ptr::null_mut())
    }
}

impl U8Ptr {
    /// Converts to mutable pointer to u64
    pub fn to_u64_ptr(&mut self) -> U64Ptr {
        U64Ptr(self.0 as *mut u64)
    }

    /// Converts to mutable pointer to u32
    pub fn to_u32_ptr(&mut self) -> U32Ptr {
        U32Ptr(self.0 as *mut u32)
    }

    /// Creates U8Ptr from array of u8
    pub fn from_array(array: &mut [u8]) -> U8Ptr {
        U8Ptr(array.as_mut_ptr())
    }

    /// Creates U8Ptr from array of u64
    pub fn from_array_u64(array: &mut [u64]) -> U64Ptr {
        U64Ptr(array.as_mut_ptr())
    }

    /// Converts pointer to u64
    pub fn to_u64(&mut self) -> u64 {
        self.0 as u64
    }

    /// Creates U8Ptr from u64 value
    pub fn from_u64(value: u64) -> U8Ptr {
        U8Ptr(value as *mut u8)
    }
}

///vCPU fd wrapper
pub struct VcpuFdWrapper(pub Arc<Mutex<*mut VcpuFd>>);

/// Safety: Allows sending U8Ptr between threads
unsafe impl Send for VcpuFdWrapper {}

/// Safety: Allows sharing U8Ptr between threads
unsafe impl Sync for VcpuFdWrapper {}


impl Default for VcpuFdWrapper {
    fn default() -> Self {
        Self(Arc::new(Mutex::new(std::ptr::null_mut())))
    }
}

impl VcpuFdWrapper {
    /// Converts to mutable pointer to u64
    pub fn to_fd(&mut self) -> &VcpuFd {
        unsafe {
            &**(self.0.lock().unwrap())
        }
    }
    /// Duplicate this pointer to kvm run
    pub fn duplicate(&mut self) -> Self {
        VcpuFdWrapper(self.0.clone())
    }
}
impl fmt::Debug for VcpuFdWrapper {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        unsafe {
            write!(f, "Vcpu FD {:#?} \n }}", self.0)
        }
    }
}

///This is a wrapper for variables that are file descriptors
#[derive(Debug, Clone, Copy)]
pub struct FdWrapper(pub RawFd);
impl AsRawFd for FdWrapper {
    fn as_raw_fd(&self) -> RawFd {
        self.0
    }
}

type HostAddress = u64;


/// Description of the guest memory regions taken from observer memory
#[derive(Debug, Clone)]
pub struct TargetMemoryDescriptor {
    /// The memory regions of the guest. a vector of (Start host address, start guest address, size, flags)
    pub regions : Vec<(HostAddress,HostAddress,u64, u64)>
}


/// Description of the target memory in observer
#[derive(Debug, Clone, Copy, Default)]
pub struct TargetMemoryRegionDescriptor {
    /// Start address
    pub start : u64,
    /// Size of the memory region
    pub size : u64,
    /// flags
    pub flags : i32,
}

/// Observers memory descritor 
#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct ObserverMemoryRegionDescriptor {
    /// Start address of the memory region
    pub start : u64,
    /// Size of the memory region
    pub size : u64,
    /// Flags for the memory region
    pub flags : i32,
}


/// Description of the guest memory regions taken from observer memory
#[derive(Debug, Clone)]
pub struct ObserverMemoryDescriptor {
    /// The memory regions of the guest. a vector of (Start host address, start guest address, size, flags)
    pub regions : Vec<(HostAddress,HostAddress,u64, u64)>
}
 

/// Size of the symbols table
#[derive(Debug, Clone, Copy, Default)]
pub struct SymbolsSize {
    /// Size of the strings table
    pub symbol_names_size : u64,
    /// Size of the symbols table
    pub symbol_table_size : u64,
}

/// addresses of the symbol tables in target
#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct SymbolsAddrs {
    /// Addr of the strings table
    pub symbol_names_addrs : u64,
    /// Addr of the symbols table
    pub symbol_table_addrs : u64,
}

unsafe impl ByteValued for SymbolsAddrs {}

/// addresses of function whitelist
/// 
/// todo extend to symbole
#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct FuncWhitelist {
    /// Location of the whitelist
    pub addr : u64,
    /// Addr of the symbols table
    pub size : u64,
}

unsafe impl ByteValued for FuncWhitelist {}



///Implementation of symbol sizes
impl SymbolsSize {
    /// Creates a new instance of SymbolSize
    pub fn new() -> Self {
        SymbolsSize {
            symbol_names_size: 0,
            symbol_table_size: 0,
        }
    }

    ///Transform the struct to a Vec of u8 and return that vec 
    pub fn symbols_size_to_vec(&self) -> Vec<u8> {
        let mut vec = Vec::new();
        vec.extend_from_slice(&self.symbol_names_size.to_ne_bytes());
        vec.extend_from_slice(&self.symbol_table_size.to_ne_bytes());
        vec
    }
}

unsafe impl ByteValued for SymbolsSize {}
unsafe impl Send for SymbolsSize {}
unsafe impl Sync for SymbolsSize {}


unsafe impl ByteValued for TargetMemoryRegionDescriptor {}
unsafe impl Send for TargetMemoryDescriptor {}
unsafe impl Sync for TargetMemoryDescriptor {}


//IOCTL UTILS
const VCPU_EPT_SETUP: u32 = 0xde;
/* #[allow(missing_docs)]
#[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
ioctl_iow_nr!(KVM_VCPU_SETUP_MAPPINGS,KVMIO, VCPU_EPT_SETUP,[RingBufferAddr;2]); */
///IOCTL that sets up the mappings for vmfunc in the target VM
#[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
pub fn kvm_vcpu_setup_mappings() -> ::std::os::raw::c_ulong {
    let mut res = (size_of::<[RingBufferAddr;2]>() << _IOC_SIZESHIFT ) as u32;
        res = res 
        | _IOC_WRITE << _IOC_DIRSHIFT
        | KVMIO << _IOC_TYPESHIFT
        | VCPU_EPT_SETUP << _IOC_NRSHIFT;

    let mut res2: u64 = 0;
    res2 = res.into();
    return res2;
}
/* pub const fn ioctl_expr(
    dir: c_uint,
    ty: c_uint,
    nr: c_uint,
    size: c_uint,
) -> ::std::os::raw::c_ulong {
    (dir << crate::ioctl::_IOC_DIRSHIFT
        | ty << crate::ioctl::_IOC_TYPESHIFT
        | nr << crate::ioctl::_IOC_NRSHIFT
        | size << crate::ioctl::_IOC_SIZESHIFT) as ::std::os::raw::c_ulong
} */


///declare the function that creates ioctl : 
#[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
pub fn declare_ioctl_set_mapping_vcpu(vcpu_fd: &VcpuFd, rbuffers: &[RingBufferAddr;2]) -> i32 {
   

    let mut ret =0;
    ret = unsafe {
        ioctl_with_ref(vcpu_fd, kvm_vcpu_setup_mappings(), rbuffers)
    };
    return ret;
}

//TODO continue this with other pointers and then go in the transport folder to continue to implemen it in order to have the right request structure. we will then write the handle_request function. 

// handle target symbol table 

///Structure representing a symbol table entry
#[repr(C)]
#[derive(Debug, Clone)]
pub struct SymbolEntry {
    ///The name of the symbol
    pub name: String,
    ///The address of the symbol
    pub address: u64,
    ///The size of the symbol
    pub size: u64,
    ///The type of the symbol
    pub symbol_type: u8
}

///Structure representing a symbol table entry raw
#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct SymbolEntryRaw {
    ///The name of the symbol
    pub name_offset: u32,
    ///The address of the symbol
    pub address: u64,
    ///The size of the symbol
    pub size: u64,
    ///The type of the symbol
    pub symbol_type: u8
}

unsafe impl ByteValued for SymbolEntryRaw {}

impl std::fmt::Display for SymbolEntry {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        write!(
            f,
            "Nom: {}, Adresse: {:#x}, Taille: {}, Type: {}",
            self.name, self.address, self.size, self.symbol_type
        )
    }
}

impl std::fmt::Display for SymbolEntryRaw {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        write!(
            f,
            "Offset string : {}, Adresse: {:#x}, Taille: {}, Type: {}",
            self.name_offset, self.address, self.size, self.symbol_type
        )
    }
}

///Structure representing a symbol table
#[repr(C)]
#[derive(Debug, Clone)]
pub struct SymbolTable {
    ///The entries in the symbol table
    pub symbols: Vec<SymbolEntry>
}

///Structure representing a symbol table
#[repr(C)]
#[derive(Debug, Clone)]
pub struct SymbolTableRaw {
    ///number of symbols
    pub nb_symbols: u64,
    ///The entries in the symbol table
    pub symbols: Vec<SymbolEntryRaw>,
    ///The symbol names
    pub symbols_names: Vec<String>,
    ///Size of symbols 
    pub symbols_size: u64,
    /// Size of strings
    pub strings_size: u64
}

impl SymbolTableRaw{
    /// strip out symbol in the white list
    /// verry dirty whay we blank symbol name 
    pub fn filter(&mut self, whitelist:Vec<String>){
        let org : HashSet<String> =  whitelist.into_iter().map(|mut f| {f.push('\0');f}).collect();
        for symb in  self.symbols_names.iter_mut(){
            if !org.contains(symb) {
                //dirty way to hide it
                symb.make_ascii_uppercase(); //keep same size but will not match
            }
        }
        // println!("list remaining symbol {:?}",self.symbols_names.iter().filter(|a|!a.is_empty()).collect::<Vec<&String>>());
    }
}

impl std::fmt::Display for SymbolTableRaw {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        for (i,symbol) in self.symbols.iter().enumerate() {
            write!(f, "Name: {}, {}\n", self.symbols_names[i], symbol)?;
        }
        Ok(())
    }
}

impl std::fmt::Display for SymbolTable {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        for symbol in self.symbols.iter() {
            write!(f, "{}\n", symbol)?;
        }
        Ok(())
    }
}

/// Implémentation de la structure `SymbolTable`
impl SymbolTable {
    /// Constructeur de la structure `SymbolTable`
    pub fn new() -> Self {
        SymbolTable {
            symbols: Vec::new()
        }
    }
    /// Méthode pour ajouter un symbole à la table
    pub fn add_symbol(&mut self, symbol: SymbolEntry) {
        self.symbols.push(symbol);
    }

    /// Méthode pour rechercher un symbole par son nom et le retourner
    pub fn find_symbol(&self, symbol_name: &str) -> Option<&SymbolEntry> {
        self.symbols.iter().find(|sym| sym.name == symbol_name)
    }

    /// Méthode pour afficher les informations d'un symbole
    pub fn print_symbol(&self, symbol_name: &str) {
        if let Some(symbol) = self.find_symbol(symbol_name) {
            println!("{}", symbol);
        } else {
            println!("Symbole '{}' introuvable dans la table des symboles.", symbol_name);
        }
    }
}
/// Constante représentant la section de la table des symboles
pub const SHT_SYMTAB: u32 = 2;
/// Cosntante représentant la section de la table des noms de symboles 
pub const SHT_STRTAB: u32 = 3;
