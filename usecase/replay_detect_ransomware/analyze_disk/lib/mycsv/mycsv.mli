open Analyze_disk

val csv_analysis_printer :
  is_virus:bool -> string -> Pipeline.frameMetricsPrinter
(** Create a new csv printer to an external file
    @param is_virus value of the "is_virus" column in the resulting csv
    @param filename path to the output csv file *)
