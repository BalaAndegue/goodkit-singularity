use std::fs::OpenOptions;
use std::io::{self, Read, Write};
use std::os::unix::io::IntoRawFd;
use std::os::unix::io::FromRawFd;
use std::os::unix::net::UnixStream;

fn custom_tty3_reader() -> io::Result<UnixStream> {
    let file = OpenOptions::new().read(true).open("/dev/tty3")?;
    let raw_fd = file.into_raw_fd();
    unsafe {
        Ok(UnixStream::from_raw_fd(raw_fd))
    }
}

fn custom_tty3_writer() -> io::Result<UnixStream> {
    let file = OpenOptions::new().write(true).open("/dev/tty3")?;
    let raw_fd = file.into_raw_fd();
    unsafe {
        Ok(UnixStream::from_raw_fd(raw_fd))
    }
}

//create a function that returns a tuple of the reader and writer
fn custom_tty3() -> io::Result<(UnixStream, UnixStream)> {
    let reader = custom_tty3_reader()?;
    let writer = custom_tty3_writer()?;
    Ok((reader, writer))
}