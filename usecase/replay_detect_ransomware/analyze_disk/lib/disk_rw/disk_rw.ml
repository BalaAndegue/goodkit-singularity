open Replay_disk

let ( ** ) = Int64.mul

(** Go to the offset in file corresponding to the Logical Block Address *)
let go_to_lba fd lba =
  ignore
    (Unix.lseek fd (Int64.to_int (lba ** Replay_disk.block_size)) Unix.SEEK_SET)

(** Generate a random byte sequence with at least size bytes *)
let random_bytes size =
  let next_8_mul = size + 8 - (size mod 8) in
  let bs = Bytes.create next_8_mul in
  let rec aux i =
    if i + 1 < size then (
      Bytes.set_int64_ne bs i (Random.bits64 ());
      aux (i + 8))
    else bs
  in
  aux 0

external read_unbuffered : Unix.file_descr -> bytes -> int -> int -> int
  = "stub_read_direct"
(** The O_DIRECT flag require the read buffer to be aligned to 512B, so we
    provide an alternative read function *)

external write_unbuffered : Unix.file_descr -> bytes -> int -> int -> int
  = "stub_write_direct"
(** The O_DIRECT flag require the write buffer to be aligned to 512B and the
    size of write to be also a multiple of 512B, so we provide an alternative
    read function. If the size is not a multiple of 512B, a padding of null
    bytes will be added *)

(** Apply the operation to the disk file *)
let apply_op ~(fd : Unix.file_descr) (io_op : ioblk) : unit =
  match io_op with
  | Read { lba; size } ->
      let size = Int64.to_int size in
      go_to_lba fd lba;
      ignore (read_unbuffered fd (Bytes.create size) 0 size)
  | Write { lba; size } ->
      let size = Int64.to_int size in
      go_to_lba fd lba;
      (* We write a random sequence of bytes to the disk
         to prevent OS optimizations *)
      ignore (write_unbuffered fd (random_bytes size) 0 size)

(** Disable disk "request batching" and "read ahead" to make sure the OS will
    not make unintended disk read operations *)
let disable_disk_request_batching_read_ahead disk_name =
  (* Output stream for nr_requests file *)
  let oc_nr_requests =
    open_out ("/sys/block/" ^ disk_name ^ "/queue/nr_requests")
  and oc_read_ahead_kb =
    open_out ("/sys/block/" ^ disk_name ^ "/queue/read_ahead_kb")
  in
  (* Echo "0" to the files to disable features, do not forget to close channels *)
  output_string oc_nr_requests "0\n";
  close_out oc_nr_requests;
  output_string oc_read_ahead_kb "0\n";
  close_out oc_read_ahead_kb

external openfile_unbuffered : string -> int -> Unix.file_descr
  = "stub_openfile_direct"
(** The O_DIRECT flag is not available in the ocaml Unix lib, so we use our own
    stub that will set the following flags: flags |= O_DIRECT | O_RDWR | O_SYNC
    | O_DSYNC | O_RSYNC; *)

(** A module to have a replay function that replay io operation on a disk
    !!WARNING!! THIS WILL ERASE THE DATA ON THE DISK ! *)
module DiskReplay = struct
  type t = Unix.file_descr
  (** The DiskReplay type *)

  (** Create a new DiskReplay and opens the disk file
      @param disk_name the name of the disk (for example 'sda') *)
  let create (disk_name : string) : t =
    (* Initialize the prng for the current domain *)
    Random.self_init ();
    (* Disable OS optimizations on the disk for better reproductability *)
    Printf.printf "INFO: Disable Request batching and read_ahead on disk %s\n"
      disk_name;
    flush stdout;
    disable_disk_request_batching_read_ahead disk_name;
    (* Open the file in read/write with correct flags and get a new file descriptor *)
    openfile_unbuffered ("/dev/" ^ disk_name) 0

  (** A replay function that will do the io operation to the disk file
      !!WARNING!! THIS WILL ERASE THE DATA ON THE DISK ! *)
  let replay_fun (fd : t) : Replay.ioblkReplay =
    Printf.printf
      "INFO: Start to replay the IO sequence on the disk, !!Previous data will \
       be lost!!\n";
    flush stdout;
    apply_op ~fd

  (** Free resources used by the module (close the disk file), !! DO NOT USE THE
      REPLAY_FUN AFTER CALLING THIS !! *)
  let close (fd : t) : unit = Unix.close fd
end
