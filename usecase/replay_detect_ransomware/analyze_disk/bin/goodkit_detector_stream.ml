(** Construct the detector pipeline using the dataset folder as source and run
    it *)
let main disk_ids =
  let source = Goodkit.pipeline_source_of_goodkit_stream ~disk_ids
  and classify = Some Classifier.example_classifier
  and frameMetricsPrinters = [ Analyze_disk.stdout_frameMetricsPrinter ]
  and classResultPrinters = [ Analyze_disk.stdout_classResultPrinter ] in
  let pipeline =
    Analyze_disk.Pipeline.init ~classify ~frameMetricsPrinters
      ~classResultPrinters source
  in
  Analyze_disk.Pipeline.run pipeline

(** Parse command line then start the program or print help *)
let () =
  if Array.length Sys.argv >= 2 then
    main (List.map int_of_string (List.tl (Array.to_list Sys.argv)))
  else Printf.printf "Usage: %s <disk_id0> <disk_id1>...\n" Sys.argv.(0)
