(** Construct the detector pipeline using the dataset folder as source and run
    it *)
let main ?(disk_name = None) dataset_folder =
  let source = Ransap.replay_source_of_dataset dataset_folder
  and diskReplay =
    (* open the disk file *)
    Option.map Disk_rw.DiskReplay.create disk_name
  in
  let replays =
    match diskReplay with
    | None -> [ Replay_disk.stdout_writer ]
    | Some diskReplay -> [ Disk_rw.DiskReplay.replay_fun diskReplay ]
  in
  let replay = Replay_disk.Replay.init ~replays source in

  (* Wait 20s before replaying IOs *)
  Option.iter
    (fun _ ->
      Printf.printf
        "The disk has been opened and the replay will start in 20s. Previous \
         IOs must be ignored\n";
      flush stdout;
      Unix.sleep 20)
    diskReplay;

  (* Replay the IOs *)
  Replay_disk.Replay.run replay;

  (* Wait 20s and close the disk file *)
  Option.iter
    (fun fd ->
      Printf.printf
        "The disk will be closed in 20 seconds, which will cause a few IOs \
         that must be ignored\n";
      flush stdout;
      Unix.sleep 20;
      Disk_rw.DiskReplay.close fd)
    diskReplay

(** Parse command line then start the program or print help *)
let () =
  match Array.length Sys.argv with
  | 2 -> main Sys.argv.(1)
  | 3 -> main Sys.argv.(1) ~disk_name:(Some Sys.argv.(2))
  | _ ->
      Printf.printf
        {|Usage: %s <dataset_folder>
       %s <dataset_folder> <disk_name>
|}
        Sys.argv.(0) Sys.argv.(0)
