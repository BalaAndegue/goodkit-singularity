open Replay_disk

(** A module to have a replay function that replay io operation on a disk
    !!WARNING!! THIS WILL ERASE THE DATA ON THE DISK ! *)
module DiskReplay : sig
  type t
  (** The DiskReplay type *)

  val create : string -> t
  (** Create a new DiskReplay and opens the disk file
      @param disk_name the name of the disk (for example 'sda') *)

  val replay_fun : t -> Replay.ioblkReplay
  (** A replay function that will do the io operation to the disk file
      !!WARNING!! THIS WILL ERASE THE DATA ON THE DISK ! *)

  val close : t -> unit
  (** Free resources used by the module (close the disk file), !! DO NOT USE THE
      REPLAY_FUN AFTER CALLING THIS !! *)
end
