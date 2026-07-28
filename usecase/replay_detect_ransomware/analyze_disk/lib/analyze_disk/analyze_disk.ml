(** If the environnment variable VERBOSE=1 is set, we print more informations to
    stdout *)
let verbosity : bool =
  match Sys.getenv_opt "VERBOSE" with Some "1" -> true | _ -> false

(** The size of Unix BLK devices block, in bytes *)
let block_size = 512L

(** A blk device io operation is defined by its type (Read/Write) and its
    logical block address *)
type ioblk = Read of int64 | Write of int64 [@@deriving show]

(** Return the string representation of an ioblk *)
let string_of_ioblk = show_ioblk

(** A set of disk blocks. The set is implemented as an mutable Hashtbl whose
    keys are the logical block address (lba) *)
module BlockSet = struct
  (** dummy type to put inside the Hashtbl *)
  type block = BLOCK

  type t = (int64, block) Hashtbl.t
  (** The BlockSet type *)

  (** Add a disk block to the set
      @param set the set to modify
      @param lba the logical block address *)
  let add (set : t) (lba : int64) = Hashtbl.replace set lba BLOCK

  (** Remove a disk block to the set
      @param set the set to modify
      @param lba the logical block address *)
  let remove (set : t) (lba : int64) = Hashtbl.remove set lba

  (** Returs the cardinal of the block set *)
  let cardinal (set : t) = Int64.of_int (Hashtbl.length set)

  (** Test if a block is present in the set
      @param set the set to modify
      @param lba the logical block address *)
  let exist (set : t) lba =
    Hashtbl.find_opt set lba |> function Some _ -> true | None -> false

  (** Create a new block set by creating a new Hashtbl. The init size is 10000
      because it works well with RanSAP dataset *)
  let init () = Hashtbl.create 10000
end

(** A frame is a collection of all ioblk that happened during an interval of
    seconds *)
module Frame = struct
  type frame_stats = {
    len : int64; (* number of ioblk inside the frame *)
    read_count : int64; (* number of read operations *)
    write_count : int64; (* number of write operation *)
    war_count : int64;
        (* number of "write-after-read" patterns, see project readme *)
    wss : int64; (* "working set size", see project readme *)
  }
  [@@deriving show]

  (** The computed statistics on all IOs of the frame *)
  type t = { content : ioblk Seq.t; memo_stats : frame_stats option ref }
  (** The Frame type *)

  (** The duration of a frame (in seconds) *)
  let frame_duration = 10L

  (** Initialize a Frame from a list of blk operations, the list MUST be ordered
      by increasing time *)
  let of_list (l : ioblk list) : t =
    if verbosity then
      List.iter
        (function
          | Write lba -> Printf.printf "write,%Lu\n" lba
          | Read lba -> Printf.printf "read,%Lu\n" lba)
        l;
    { content = List.to_seq l; memo_stats = ref None }

  (** Initialize a Frame from a sequence of blk operations, the sequence MUST be
      ordered by increasing time *)
  let of_seq (seq : ioblk Seq.t) : t =
    if verbosity then
      Seq.iter
        (function
          | Write lba -> Printf.printf "write,%Lu\n" lba
          | Read lba -> Printf.printf "read,%Lu\n" lba)
        seq;
    { content = Seq.memoize seq; memo_stats = ref None }

  type frame_stats_acc = {
    len : int64; (* number of ioblk inside the frame *)
    read_count : int64; (* number of read operations *)
    write_count : int64; (* number of write operation *)
    war_count : int64;
        (* number of "write-after-read" patterns, see project readme *)
    wss : BlockSet.t; (* set of all accessed blocks *)
    last_reads : BlockSet.t; (* set of last read but not write blocks *)
  }
  (** Type use during the calculation of the frame_stats *)

  (** calculer les stats d'une sequence d'IOblk *)
  let compute_stats (seq : ioblk Seq.t) : frame_stats =
    let ( +@ ) = BlockSet.add
    and ( -@ ) = BlockSet.remove
    and ( ++ ) = Int64.add in
    Seq.fold_left
      (fun (acc : frame_stats_acc) (op : ioblk) ->
        match op with
        | Read lba ->
            acc.last_reads +@ lba;
            acc.wss +@ lba;
            { acc with len = acc.len ++ 1L; read_count = acc.read_count ++ 1L }
        | Write lba ->
            let war_increment =
              if BlockSet.exist acc.last_reads lba then 1L else 0L
            in
            acc.wss +@ lba;
            acc.last_reads -@ lba;
            {
              acc with
              len = acc.len ++ 1L;
              write_count = acc.write_count ++ 1L;
              war_count = acc.war_count ++ war_increment;
            })
      {
        len = 0L;
        read_count = 0L;
        write_count = 0L;
        war_count = 0L;
        wss = BlockSet.init ();
        last_reads = BlockSet.init ();
      }
      seq
    |> fun { len; read_count; write_count; war_count; wss; _ } ->
    { len; read_count; write_count; war_count; wss = BlockSet.cardinal wss }

  (** Compute the statistics of the frame *)
  let get_stats (frame : t) : frame_stats =
    match !(frame.memo_stats) with
    | None ->
        let res = compute_stats frame.content in
        frame.memo_stats := Some res;
        res
    | Some x -> x
end

(** A pipeline is a process that do the following until the source is empty:
    Read the next frame from source -> Compute the frame metrics -> Print the
    frame metrics with one or multiple printers -> classify the frame using a
    classifier -> print the class result with one or multiple printers *)
module Pipeline = struct
  type frameSource = Frame.t Seq.t
  (** A source of frames, for example, a blocking process that observe blk
      operations and return them in batch every <frame_duration> seconds *)

  (** The two classes: is a virus or detected or a benign process *)
  type classes = VIRUS | BENIGN [@@deriving show]

  type classify = Frame.frame_stats -> classes
  (** Function to assign a class to the frame *)

  type frameMetricsPrinter = Frame.frame_stats -> unit
  (** A function to output computed frame stats, for example, print to stdout or
      append to a csv *)

  type classResultPrinter = classes -> unit
  (** A function to output detected class (VIRUS/BENIGN), for example, print to
      stdout *)

  type t = {
    source : frameSource;
    classify : classify option;
    frameMetricsPrinters : frameMetricsPrinter list;
    classResultPrinters : classResultPrinter list;
  }
  (** The Pipeline type *)

  (** Initialize a new pipeline
      @param classify
        if None no classifier will be applied and only frame statistics will be
        computed
      @param frameMetricsPrinter a list of functions to print frame statistics
      @param classResultPrinter
        a list of function to print the result of the detection (executed only
        if classify is Some x)
      @param source a source to get disk io logs *)
  let init ?(classify = None) ?(frameMetricsPrinters = [])
      ?(classResultPrinters = []) (source : frameSource) : t =
    { source; classify; frameMetricsPrinters; classResultPrinters }

  (** Run the Pipeline from the start to the end *)
  let run (pipeline : t) : unit =
    Seq.iter
      (fun frame ->
        let stats = Frame.get_stats frame in
        List.iter (fun f -> f stats) pipeline.frameMetricsPrinters;
        match pipeline.classify with
        | Some classify ->
            let chosen_class = classify stats in
            List.iter (fun f -> f chosen_class) pipeline.classResultPrinters
        | None -> ())
      pipeline.source
end

open Pipeline

(** Build a source that return n empty frames before stop *)
let dummy_source (n : int) : frameSource =
  Seq.init n (fun _ -> Frame.of_list [])

(** Build a classifier that always give the specified answer *)
let dummy_classifier (respond_class : classes) : classify =
 fun _ -> respond_class

(** Print frame_stats struct to stdout *)
let stdout_frameMetricsPrinter : frameMetricsPrinter =
 fun frame ->
  Printf.printf "\027[30m ==== FRAME_STATS ====\n%s\n"
    (Frame.show_frame_stats frame);
  flush stdout

(** Print Classifier.classes type to stdout *)
let stdout_classResultPrinter : classResultPrinter =
 fun chosen_class ->
  Printf.printf "\n%s >>> CHOSEN CLASS %s\n"
    (match chosen_class with VIRUS -> "\027[31m " | BENIGN -> "\027[32m ")
    (show_classes chosen_class);
  flush stdout

(** Pipeline that return n times the class specified and print everything to
    stdout
    @param n the length of the dummy frame source
    @param class__ the class responded *)
let dummy_pipeline (n : int) (class__ : classes) : Pipeline.t =
  Pipeline.init (dummy_source n)
    ~classify:(Some (dummy_classifier class__))
    ~frameMetricsPrinters:[ stdout_frameMetricsPrinter ]
    ~classResultPrinters:[ stdout_classResultPrinter ]
