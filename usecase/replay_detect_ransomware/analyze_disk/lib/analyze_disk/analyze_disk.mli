val block_size : int64
(** The size of Unix BLK devices block, in bytes *)

(** A blk device io operation is defined by its type (Read/Write) and its
    logical block address *)
type ioblk = Read of int64 | Write of int64

val string_of_ioblk : ioblk -> string
(** Return the string representation of an ioblk *)

(** A frame is a collection of all ioblk that happened during an interval of
    seconds *)
module Frame : sig
  type t
  (** The Frame type *)

  val frame_duration : int64
  (** The duration of a frame *)

  type frame_stats = {
    len : int64; (* number of ioblk inside the frame *)
    read_count : int64; (* number of read operations *)
    write_count : int64; (* number of write operation *)
    war_count : int64;
        (* number of "write-after-read" patterns, see project readme *)
    wss : int64; (* "working set size", see project readme *)
  }
  (** The computed statistics on all IOs of the frame *)

  val of_list : ioblk list -> t
  (** Initialize a Frame from a list of blk operations, the list MUST be ordered
      by increasing time *)

  val of_seq : ioblk Seq.t -> t
  (** Initialize a Frame from a sequence of blk operations, the sequence MUST be
      ordered by increasing time *)

  val get_stats : t -> frame_stats
  (** Compute the statistics of the frame *)
end

(** A pipeline is a process that do the following until the source is empty:
    Read the next frame from source -> Compute the frame metrics -> Print the
    frame metrics with one or multiple printers -> classify the frame using a
    classifier -> print the class result with one or multiple printers *)
module Pipeline : sig
  type frameSource = Frame.t Seq.t
  (** A source of frames, for example, a blocking process that observe blk
      operations and return them in batch every <frame_duration> seconds *)

  type classes =
    | VIRUS
    | BENIGN  (** The two classes: is a virus or detected or a benign process *)

  type classify = Frame.frame_stats -> classes
  (** Function to assign a class to the frame *)

  type frameMetricsPrinter = Frame.frame_stats -> unit
  (** A function to output computed frame stats, for example, print to stdout or
      append to a csv *)

  type classResultPrinter = classes -> unit
  (** A function to output detected class (VIRUS/BENIGN), for example, print to
      stdout *)

  type t
  (** The Pipeline type *)

  val init :
    ?classify:classify option ->
    ?frameMetricsPrinters:frameMetricsPrinter list ->
    ?classResultPrinters:classResultPrinter list ->
    frameSource ->
    t
  (** Initialize a new pipeline
      @param classify
        if None no classifier will be applied and only frame statistics will be
        computed
      @param frameMetricsPrinter a list of functions to print frame statistics
      @param classResultPrinter
        a list of function to print the result of the detection (executed only
        if classify is Some x)
      @param source a source to get disk io logs *)

  val run : t -> unit
  (** Run the Pipeline from the start to the end *)
end

open Pipeline

val dummy_source : int -> frameSource
(** Build a source that return n empty frames before stop *)

val dummy_classifier : classes -> classify
(** Build a classifier that always give the specified answer *)

val stdout_frameMetricsPrinter : frameMetricsPrinter
(** Print frame_stats struct to stdout *)

val stdout_classResultPrinter : classResultPrinter
(** Print Classifier.classes type to stdout *)

val dummy_pipeline : int -> classes -> Pipeline.t
(** Pipeline that return n times the class specified and print everything to
    stdout
    @param n the length of the dummy frame source
    @param class__ the class responded *)
