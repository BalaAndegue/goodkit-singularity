(* import Posix_time2 for Timespec.t *)
open Posix_time2

val block_size : int64
(** The size of Unix BLK devices block, in bytes *)

(** A blk device io operation is defined by its type (Read/Write), its logical
    block address, and the size of the operation *)
type ioblk =
  | Read of { lba : int64; size : int64 }
  | Write of { lba : int64; size : int64 }
[@@deriving show]

val string_of_ioblk : ioblk -> string
(** Return the string representation of an ioblk *)

val string_of_timespec : Timespec.t -> string
(** Return the string representation of a Timespec.t *)

(** Module to replay old IOS with the exact same duration between two
    consecutives IOs, used to simulate the execution of a ransomware from a
    dataset *)
module Replay : sig
  type ioblkSource = (Timespec.t * ioblk) list
  (** A source of ioblk with their timestamp, the durations between two ios will
      be replicated *)

  type ioblkReplay = ioblk -> unit
  (** A function that do anything with the io operation, for example: redo it on
      a disk *)

  type t
  (** The Replay type *)

  val init : ?replays:ioblkReplay list -> ioblkSource -> t
  (** Initialize a new replay
      @param replays
        a list of functions to replay ioblk (for example, write to a disk)
      @param source a source to get disk io logs *)

  val run : t -> unit
  (** Run the Replay from the start to the end *)
end

val stdout_writer : Replay.ioblkReplay
(** Basic replay that print the ioblk on the terminal *)
