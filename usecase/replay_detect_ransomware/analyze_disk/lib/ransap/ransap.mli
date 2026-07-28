val pipeline_source_of_dataset :
  ?sorted:bool -> string -> Analyze_disk.Pipeline.frameSource
(** Create a Pipeline source that returns frames, created with RanSAP dataset
    data
    @param sorted
      are the files of the dataset ordered by time yet (default is false)
    @param folder_path_str
      path to a folder of the RanSAP dataset, containing "ata_read.csv" and
      "ata_write.csv" *)

val replay_source_of_dataset :
  ?sorted:bool -> string -> Replay_disk.Replay.ioblkSource
(** Create a Replay source that returns io operations and their timestamp,
    created with RanSAP dataset data
    @param sorted
      are the files of the dataset ordered by time yet (default is false)
    @param folder_path_str
      path to a folder of the RanSAP dataset, containing "ata_read.csv" and
      "ata_write.csv" *)
