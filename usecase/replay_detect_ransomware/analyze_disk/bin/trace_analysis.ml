(** Construct the detector pipeline using the dataset folder as source and run
    it *)
let main ?(is_virus = false) ?(csv_filename = None) dataset_folder =
  let source = Ransap.pipeline_source_of_dataset dataset_folder
  and frameMetricsPrinters =
    match csv_filename with
    | None -> [ Analyze_disk.stdout_frameMetricsPrinter ]
    | Some filename ->
        [
          Analyze_disk.stdout_frameMetricsPrinter;
          Mycsv.csv_analysis_printer ~is_virus filename;
        ]
  in
  let pipeline = Analyze_disk.Pipeline.init ~frameMetricsPrinters source in
  Analyze_disk.Pipeline.run pipeline

(** Parse command line then start the program or print help *)
let () =
  match Array.length Sys.argv with
  | 2 -> main Sys.argv.(1)
  | 4 -> (
      match Sys.argv.(2) with
      | "virus" ->
          main Sys.argv.(1) ~is_virus:true ~csv_filename:(Some Sys.argv.(3))
      | "benign" ->
          main Sys.argv.(1) ~is_virus:false ~csv_filename:(Some Sys.argv.(3))
      | _ ->
          Printf.printf
            "ERROR, Invalid argument: '%s' is not in [ 'virus'; 'benign' ]\n"
            Sys.argv.(2))
  | _ ->
      Printf.printf
        {|Usage: %s <dataset_folder>
       %s <dataset_folder> virus/benign <csv_filename>
|}
        Sys.argv.(0) Sys.argv.(0)
