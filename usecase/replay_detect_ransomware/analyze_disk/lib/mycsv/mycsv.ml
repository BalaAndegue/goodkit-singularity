open Analyze_disk

(** Converts a frame_stats into a csv line whose fields are (in order):
    is_virus,len,read_count,write_count,war_count,wss *)
let frame_stats_to_csv ~(is_virus : bool)
    ({ len; read_count; write_count; war_count; wss } : Frame.frame_stats) :
    string =
  Printf.sprintf "%b,%Lu,%Lu,%Lu,%Lu,%Lu" is_virus len read_count write_count
    war_count wss

(** Create a new csv printer to an external file
    @param is_virus value of the "is_virus" column in the resulting csv
    @param filename path to the output csv file *)
let csv_analysis_printer ~(is_virus : bool) (filename : string) :
    Pipeline.frameMetricsPrinter =
  let oc = open_out_gen [ Open_append; Open_creat; Open_text ] 0o666 filename in
  fun stats -> output_string oc (frame_stats_to_csv ~is_virus stats ^ "\n")
