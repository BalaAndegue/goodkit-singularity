open Posix_time2

(** Syntactic sugar for option.bind *)
let ( |?> ) = Option.bind

(** Syntactic sugar for option.bind *)
let ( // ) = Int64.div

(** Syntax sugar for Int64.add *)
let ( ++ ) = Int64.add

type fds = { ata_read : in_channel; ata_write : in_channel }
(** Structure for storing input_channels for dataset files *)

(** This module represents a line in a csv of the ransap dataset *)
module IOblk = struct
  type my_timespec = Timespec.t = private { tv_sec : int64; tv_nsec : int64 }
  [@@deriving show]
  (** Type to make timespec printable *)

  type io_metadata = { time : my_timespec; lba : int64; size : int64 }
  [@@deriving show]
  (** A line in a csv of the ransap dataset *)

  (** The IOblk type is the data stored in a line in a CSV of the dataset where
      the operation type (Read/Write) was added, whether the CSV is named
      "ata_read.csv" or "ata_write.csv" *)
  type t = Read of io_metadata | Write of io_metadata [@@deriving show]

  (** Return the timespec of the line *)
  let time (x : t) : Timespec.t = match x with Read x | Write x -> x.time

  (* WORKS, BUT CURRENTLY UNUSED

  (** Print the IOblk type as a CSV line (useful to merge "ata_read.csv" and
      "ata_write.csv" files into one): time(s),time(ns),lba,size,'r' if read
      else 'w' *)
  let to_csv_str (io_op : t) : string =
    match io_op with
    | Read { time = { tv_sec; tv_nsec }; lba; size } ->
        Printf.sprintf "%Lu,%Lu,%Lu,%Lu,r" tv_sec tv_nsec lba size
    | Write { time = { tv_sec; tv_nsec }; lba; size } ->
        Printf.sprintf "%Lu,%Lu,%Lu,%Lu,w" tv_sec tv_nsec lba size

  *)

  let to_analyse_disk_ioblk (io_op : t) : Analyze_disk.ioblk list =
    match io_op with
    | Read { lba; size; _ } ->
        List.init
          (Int64.to_int (size // Analyze_disk.block_size))
          (fun i -> Analyze_disk.Read (lba ++ Int64.of_int i))
    | Write { lba; size; _ } ->
        List.init
          (Int64.to_int (size // Analyze_disk.block_size))
          (fun i -> Analyze_disk.Write (lba ++ Int64.of_int i))

  let to_replay_disk_ioblk (io_op : t) : Replay_disk.ioblk =
    match io_op with
    | Read { lba; size; _ } -> Replay_disk.Read { lba; size }
    | Write { lba; size; _ } -> Replay_disk.Write { lba; size }
end

(** This module is used to merge two files "ata_read.csv" and "ata_write.csv"
    into one Sequence of IOblk ordered by increasing time *)
module DataSetStream = struct
  open IOblk

  type t = {
    read_seq : io_metadata Seq.t;
    write_seq : io_metadata Seq.t;
    sorted : bool;
  }
  (** The DataSetStream type *)

  (** Read next line of csv and parse it into a io_metadata return None if
      End_of_file or invalid syntax *)
  let next_op_of_file (ic : in_channel) : io_metadata option =
    let str_to_io_metadata line =
      String.split_on_char ',' line |> List.filter_map Int64.of_string_opt
      |> function
      | [ tv_sec; tv_nsec; lba; size ] ->
          Some { time = Timespec.create tv_sec tv_nsec; lba; size }
      | _ ->
          Printf.printf "error, line in file is invalid !!!!\n";
          None
    and read_next_line_of_file ic =
      try Some (input_line ic)
      with End_of_file ->
        close_in ic;
        None
    in
    read_next_line_of_file ic |?> str_to_io_metadata

  (** Returns respectively the sequences to read ata_read and ata_write
      (Warning! input channels will be consumed) *)
  let each_file_seq { ata_read; ata_write } =
    ( Seq.unfold
        (fun () -> Option.map (fun x -> (x, ())) (next_op_of_file ata_read))
        (),
      Seq.unfold
        (fun () -> Option.map (fun x -> (x, ())) (next_op_of_file ata_write))
        () )

  (** Build a new stream from files descriptors to dataset files The optional
      "sorted" parameter indicates whether files are already sorted by ascending
      timestamp (this is not the case in the RanSAP dataset) *)
  let create ?(sorted = false) (fds : fds) : t =
    let read_seq, write_seq = each_file_seq fds in
    { read_seq; write_seq; sorted }

  (** Retrieve a stream that returns read and write operations in timestamp
      order THIS SEQUENCE CAN ONLY BE USED ONCE! USE Seq.memoize if you need to
      read the sequence several times (performance impact) (Caution! consumes
      input channels) *)
  let to_op_seq ({ read_seq; write_seq; sorted; _ } : t) =
    let sort_seq seq =
      List.of_seq seq
      |> List.fast_sort
           (fun (a : IOblk.io_metadata) (b : IOblk.io_metadata) : int ->
             Timespec.compare a.time b.time)
      |> List.to_seq
    in
    Seq.sorted_merge
      (fun a b -> Timespec.compare (IOblk.time a) (IOblk.time b))
      (* If the sorted parameter is set to false, don't forget to sort the
         sequences, as the files are not already sorted. This will affect
         performance if the files are very large. *)
      (Seq.map
         (fun x -> Read x)
         (if sorted then read_seq else sort_seq read_seq))
      (Seq.map
         (fun x -> Write x)
         (if sorted then write_seq else sort_seq write_seq))
end

(** Open dataset files from folder path *)
let open_files folder_path_str =
  let files_paths (folder_str : string) : string * string =
    (folder_str ^ "/" ^ "ata_read.csv", folder_str ^ "/" ^ "ata_write.csv")
  in
  files_paths folder_path_str |> function
  | ata_read, ata_write ->
      { ata_read = open_in ata_read; ata_write = open_in ata_write }

(** Create a Pipeline source that returns frames, created with RanSAP dataset
    data
    @param sorted
      are the files of the dataset ordered by time yet (default is false)
    @param folder_path_str
      path to a folder of the RanSAP dataset, containing "ata_read.csv" and
      "ata_write.csv" *)
let pipeline_source_of_dataset ?(sorted = false) folder_path_str :
    Analyze_disk.Pipeline.frameSource =
  let fds = open_files folder_path_str in
  let memoized_seq =
    Seq.memoize (DataSetStream.to_op_seq (DataSetStream.create ~sorted fds))
  in
  Seq.group
    (fun (x : IOblk.t) (y : IOblk.t) : bool ->
      (IOblk.time x).tv_sec // Analyze_disk.Frame.frame_duration
      = (IOblk.time y).tv_sec // Analyze_disk.Frame.frame_duration)
    memoized_seq
  |> Seq.map (fun seq ->
         let l = List.of_seq seq in
         List.flatten (List.map IOblk.to_analyse_disk_ioblk l)
         |> Analyze_disk.Frame.of_list)

(** Create a Replay source that returns io operations and their timestamp,
    created with RanSAP dataset data
    @param sorted
      are the files of the dataset ordered by time yet (default is false)
    @param folder_path_str
      path to a folder of the RanSAP dataset, containing "ata_read.csv" and
      "ata_write.csv" *)
let replay_source_of_dataset ?(sorted = false) folder_path_str :
    Replay_disk.Replay.ioblkSource =
  let fds = open_files folder_path_str in
  List.of_seq (DataSetStream.to_op_seq (DataSetStream.create ~sorted fds))
  |> List.map (fun op -> (IOblk.time op, IOblk.to_replay_disk_ioblk op))
