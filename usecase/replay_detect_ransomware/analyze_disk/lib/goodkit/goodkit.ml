(** Operation types for a virtio_blk device *)
type blk_op_type = In | Out | Flush | GetDeviceID | Unsupported of int
[@@deriving show]

(** Return the string representation of a blk_op_type *)
let string_of_blk_op_type (op : blk_op_type) : string = show_blk_op_type op

type virtio_blk_probe_response = {
  op_type : blk_op_type;
  sector : int64;
  size : int;
  disk_id : int;
}
[@@deriving show]
(** A response from the blk_probe that contains data about a virtio_blk request
    logged by the hypervisor. It contains the operation type, the sector where
    the operation start, the size of the operation, and the disk concerned by
    the operation *)

(** Return the string representation of a virtio_blk_probe_response *)
let string_of_virtio_blk_probe_response (req : virtio_blk_probe_response) :
    string =
  show_virtio_blk_probe_response req

(** Convert the unsigned int got from the C code into a blk_op_type *)
let blk_op_type_of_int (t : int) : blk_op_type =
  match t with
  | 0 -> In
  | 1 -> Out
  | 3 -> Flush
  | 4 -> GetDeviceID
  | x -> Unsupported x

type internal_virtio_blk_probe_response = {
  op_type : int;
  sector : int64;
  size : int;
  disk_id : int;
}
(** Internal representation of the virtio_blk_probe_response as returned by the
    C stub *)

external read_virtio_blk_probe_c :
  Unix.file_descr -> internal_virtio_blk_probe_response option
  = "stub_read_virtio_blk_probe"
(** C stub for read_virtio_blk_probe that call ioctl *)

(** Get the next virtio_blk_probe_response struct from the Firecracker buffer of
    intercepted requests
    @param fd a read/write file descriptor to /dev/obs_transporter
    @return
      Some(virtio_blk_probe_response) if the operation succeed, None if the
      buffer is empty or there was an error *)
let read_virtio_blk_probe (fd : Unix.file_descr) :
    virtio_blk_probe_response option =
  read_virtio_blk_probe_c fd
  |> Option.map
       (fun { op_type; sector; size; disk_id } : virtio_blk_probe_response ->
         { op_type = blk_op_type_of_int op_type; sector; size; disk_id })

external flush_virtio_blk_stream : Unix.file_descr -> unit
  = "stub_flush_virtio_blk_stream"
(** Force sending of events not yet sent by blk_probe to the stream
    @param fd a read/write file descriptor to /dev/obs_transporter *)

open Analyze_disk
open Posix_time2

(** Syntax sugar for Int64.add *)
let ( ++ ) = Int64.add

(** Get the sequence that read all saved blk_probe logs from the hypervisor *)
let get_probe_response_seq fd =
  Seq.unfold
    (fun () -> Option.map (fun x -> (x, ())) (read_virtio_blk_probe fd))
    ()

(** Get a frame from a sequence that read data from the hypervisor and filter on
    the disk ids
    @param disk_ids the selected disks to filter virtio operations on
    @return the frame with statistics on the filtered ios *)
let frame_of_probe_response_seq ~(disk_ids : int list)
    (seq : virtio_blk_probe_response Seq.t) =
  (* Filter on disk ids *)
  Seq.filter
    (fun ({ disk_id; _ } : virtio_blk_probe_response) ->
      List.exists (fun x -> x = disk_id) disk_ids)
    seq
  |> Seq.flat_map
       (fun ({ op_type; sector; size; _ } : virtio_blk_probe_response) ->
         let n =
           size / Int64.to_int block_size
           (* Divide io size into number of written 512B blocks *)
         in
         (* Create one ioblk per disk block used *)
         Seq.init n (fun i ->
             let lba = sector ++ Int64.of_int i in
             match op_type with
             | In -> Some (Read lba)
             | Out -> Some (Write lba)
             | _ -> None)
         |> Seq.filter_map (fun x -> x))
  |> Frame.of_seq

(** Get a source for a pipeline that collects IOs using libgoodkit and wait
    frame_duration seconds between each measurements
    @param disk_ids filter to keep only IOs on these disks
    @return a frameSource that can be used for a pipeline *)
let pipeline_source_of_goodkit ~(disk_ids : int list) : Pipeline.frameSource =
  let fd = Unix.openfile "/dev/obs_transporter" [ O_RDWR ] 0 in
  let rec seq_builder wait_time =
    clock_nanosleep ~absolute:true ~clock:`Monotonic wait_time;
    let next_wait_time =
      clock_gettime `Monotonic |> Timespec.add_sec Frame.frame_duration
    in
    fun () ->
      Seq.Cons
        ( get_probe_response_seq fd |> frame_of_probe_response_seq ~disk_ids,
          seq_builder next_wait_time )
  in
  seq_builder (clock_gettime `Monotonic)

(** Syntax sugar to throw an exception when Core_unix.Linux_ext functions fail
*)
let ( !! ) = Core.Or_error.ok_exn

open Linux_ext

external read_blk_probe_file_reversed_c :
  Unix.file_descr -> virtio_blk_probe_response list
  = "stub_read_virtio_blk_stream"
(** Read all available data from the stream and return as a list of
    virtio_blk_probe_response. WARNING: THE LIST IS IN REVERSE ORDER
    @param fd a read O_NONBLOCK file descriptor to /dev/blk_probe
    @return the reversed list of last available blk events *)

let read_blk_probe_file (fd : Unix.file_descr) : virtio_blk_probe_response Seq.t
    =
  List.rev (read_blk_probe_file_reversed_c fd) |> List.to_seq

(** Wait then read and compute the next frame of the blk_probe stream
    @param disk_ids filter to keep only IOs on these disks
    @param blk_probe_fd the read O_NONBLOCK file descriptor on /dev/blk_probe
    @param transport_fd the read/write file descriptor on /dev/obs_transporter
    @param epoll_fd the epoll that observe both blk_probe_fd and timer_fd
    @param timer_fd the repeating timer every Frame.frame_duration seconds
    @return the next Frame.t of the blk_probe stream *)
let next_frame_of_stream ~disk_ids blk_probe_fd transport_fd epoll_fd timer_fd :
    Frame.t =
  let rec aux curr_seq =
    match Epoll.wait epoll_fd ~timeout:`Never with
    | `Ok ->
        let timer_reacted, updated_seq =
          Epoll.fold_ready epoll_fd
            ~init:((false, curr_seq) : bool * virtio_blk_probe_response Seq.t)
            ~f:(fun
                ((timer_reacted, acc_seq) :
                  bool * virtio_blk_probe_response Seq.t)
                fd
                _
              ->
              if fd = blk_probe_fd then
                (* there is new data from the blk_probe *)
                ( timer_reacted,
                  Seq.append acc_seq (read_blk_probe_file blk_probe_fd) )
              else (
                (* the timer has been triggered, flush the probe before reading to get all remaining data *)
                flush_virtio_blk_stream transport_fd;
                (* read the timer to ack the fire event *)
                let buf = Bytes.create 10 in
                ignore (Unix.read (Timerfd.to_file_descr timer_fd) buf 0 10);
                (* update timer_reacted and read the stream *)
                (true, Seq.append acc_seq (read_blk_probe_file blk_probe_fd))))
        in
        if timer_reacted then updated_seq else aux updated_seq
    | `Timeout -> failwith "epoll has timeout when it shouldn't"
  in
  aux Seq.empty |> frame_of_probe_response_seq ~disk_ids

(** Get a source for a pipeline that collects IOs by reading /dev/blk_probe
    stream and wait frame_duration seconds between each measurements
    @param disk_ids filter to keep only IOs on these disks
    @return a frameSource that can be used for a pipeline *)
let pipeline_source_of_goodkit_stream ~(disk_ids : int list) :
    Pipeline.frameSource =
  (* open the libgoodkit virtual files *)
  let transport_fd = Unix.openfile "/dev/obs_transporter" [ O_RDWR ] 0
  and blk_probe_fd = Unix.openfile "/dev/blk_probe" [ O_RDONLY; O_NONBLOCK ] 0
  (* create the timer *)
  and timer_fd = !!Timerfd.create Timerfd.Clock.monotonic
  (* create the epoll *)
  and epoll_fd = !!Epoll.create ~num_file_descrs:10 ~max_ready_events:100 in
  (* set the timer to fire an event every Frame.frame_duration seconds *)
  Timerfd.set_repeating timer_fd
    (Core.Time_ns.Span.create ~sec:(Int64.to_int Frame.frame_duration) ());
  (* add the file descriptors to the epoll *)
  Epoll.set epoll_fd blk_probe_fd Epoll.Flags.in_;
  Epoll.set epoll_fd (Timerfd.to_file_descr timer_fd) Epoll.Flags.in_;
  (* drop previous data of the stream *)
  flush_virtio_blk_stream transport_fd;
  ignore (read_blk_probe_file blk_probe_fd ());
  (* build the sequence *)
  Seq.forever (fun () ->
      next_frame_of_stream ~disk_ids blk_probe_fd transport_fd epoll_fd timer_fd)
