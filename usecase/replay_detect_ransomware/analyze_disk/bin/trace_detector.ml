(** Construct the detector pipeline using the dataset folder as source and run
    it *)
let main dataset_folder =
  let source = Ransap.pipeline_source_of_dataset dataset_folder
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
  if Array.length Sys.argv = 2 then main Sys.argv.(1)
  else Printf.printf "Usage: %s <dataset folder>\n" Sys.argv.(0)
