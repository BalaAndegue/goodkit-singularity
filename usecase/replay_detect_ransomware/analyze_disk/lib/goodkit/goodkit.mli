(* This library is used to interface with Linux drivers of the libgoodkit project *)

(** Operation types for a virtio_blk device *)
type blk_op_type = In | Out | Flush | GetDeviceID | Unsupported of int

val string_of_blk_op_type : blk_op_type -> string
(** Return the string representation of a blk_op_type *)

type virtio_blk_probe_response = {
  op_type : blk_op_type;
  sector : int64;
  size : int;
  disk_id : int;
}
(** A response from the blk_probe that contains data about a virtio_blk request
    logged by the hypervisor. It contains the operation type, the sector where
    the operation start, the size of the operation, and the disk concerned by
    the operation *)

val string_of_virtio_blk_probe_response : virtio_blk_probe_response -> string
(** Return the string representation of a virtio_blk_probe_response *)

val read_virtio_blk_probe : Unix.file_descr -> virtio_blk_probe_response option
(** Get the next virtio_blk_probe_response struct from the Firecracker buffer of
    intercepted requests
    @param fd a read/write file descriptor to /dev/obs_transporter
    @return
      Some(req) if the operation succeed, None if the buffer is empty or there
      was an error *)

val flush_virtio_blk_stream : Unix.file_descr -> unit
(** Force sending of events not yet sent by blk_probe to the stream
    @param fd a read/write file descriptor to /dev/obs_transporter *)

open Analyze_disk

val pipeline_source_of_goodkit : disk_ids:int list -> Pipeline.frameSource
(** Get a source for a pipeline that collects IOs using libgoodkit and wait
    frame_duration seconds between each measurements
    @param disk_ids filter to keep only IOs on these disks
    @return a frameSource that can be used for a pipeline *)

val pipeline_source_of_goodkit_stream :
  disk_ids:int list -> Pipeline.frameSource
(** Get a source for a pipeline that collects IOs by reading /dev/blk_probe
    stream and wait frame_duration seconds between each measurements
    @param disk_ids filter to keep only IOs on these disks
    @return a frameSource that can be used for a pipeline *)
