(* import Posix_time2 for Timespec.t *)
open Posix_time2

(** The size of Unix BLK devices block, in bytes *)
let block_size = 512L

(** A blk device io operation is defined by its type (Read/Write), its logical
    block address, and the size of the operation *)
type ioblk =
  | Read of { lba : int64; size : int64 }
  | Write of { lba : int64; size : int64 }
[@@deriving show]

(** Return the string representation of an ioblk *)
let string_of_ioblk = show_ioblk

(** Derive show function for Timespec to be able to print them *)
module My_timespec = struct
  type t = Timespec.t = private { tv_sec : int64; tv_nsec : int64 }
  [@@deriving show]
end

(** Return the string representation of a Timespec.t *)
let string_of_timespec (x : Timespec.t) = My_timespec.show x

(** Module to replay old IOS with the exact same duration between two
    consecutives IOs, used to simulate the execution of a ransomware from a
    dataset *)
module Replay = struct
  type ioblkSource = (Timespec.t * ioblk) list
  (** A source of ioblk with their timestamp, the durations between two ios will
      be replicated *)

  type ioblkReplay = ioblk -> unit

  type t = { source : ioblkSource; replays : ioblkReplay list }
  (** The Replay type *)

  (** Initialize a new replay
      @param replays
        a list of functions to replay ioblk (for example, write to a disk)
      @param source a source to get disk io logs *)
  let init ?(replays = []) (source : ioblkSource) : t = { source; replays }

  (** Run the Replay from the start to the end *)
  let run (replay : t) : unit =
    let ( - ) = Timespec.sub and ( + ) = Timespec.add in
    (* Calculate the minimum timestamp from the source to initialize the
       reference time *)
    let min_trace_time =
      List.fold_left
        (fun acc (t, _) -> if Timespec.compare t acc < 0 then t else acc)
        (Timespec.create Int64.max_int 0L)
        replay.source
    and
        (* Time when the replay start *)
        exec_start_time =
      clock_gettime `Monotonic
    in
    List.iter
      (fun (t, ioblk) ->
        (* Use clock_nanosleep to wait with an absolute clock. Compute the next
           time to wait by mapping the min_trace_time to exec_start_time *)
        clock_nanosleep ~absolute:true ~clock:`Monotonic
          (t - min_trace_time + exec_start_time);
        List.iter (fun f -> f ioblk) replay.replays)
      replay.source
end

(** Basic writer that print the ioblk on the terminal *)
let stdout_writer (ioblk : ioblk) : unit =
  Printf.printf "\027[30m ==== IO OPERATION ====\n%s\n" (string_of_ioblk ioblk);
  flush stdout
