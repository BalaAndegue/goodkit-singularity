open Analyze_disk

type vec6 = {
  x0 : float;
  x1 : float;
  x2 : float;
  x3 : float;
  x4 : float;
  x5 : float;
}
(** A float vector type with 6 coordinates *)

type line2d = { a : float; b : float }
(** A line in 2D space whose equation is y = a*x + b *)

(** Scalar product of 2 vec6 *)
let vec6_dot (a : vec6) (b : vec6) : float =
  (a.x0 *. b.x0) +. (a.x1 *. b.x1) +. (a.x2 *. b.x2) +. (a.x3 *. b.x3)
  +. (a.x4 *. b.x4) +. (a.x5 *. b.x5)

(** Compute the actual metrics used by the classifier, see README at the root of
    the project for more information *)
let compute_classifier_metrics
    ({ len; read_count; write_count; war_count; wss; _ } : Frame.frame_stats) :
    vec6 =
  let window_duration_s = Int64.to_float Frame.frame_duration
  and ( !. ) = Int64.to_float in
  let io_p_s = !.len /. window_duration_s
  and read_p_s = !.read_count /. window_duration_s
  and write_p_s = !.write_count /. window_duration_s
  and war_p_s = !.war_count /. window_duration_s
  and wss_ratio = !.wss /. !.len
  and war_ratio = !.war_count /. !.len in
  {
    x0 = io_p_s;
    x1 = read_p_s;
    x2 = write_p_s;
    x3 = war_p_s;
    x4 = wss_ratio;
    x5 = war_ratio;
  }

(** Simple classifier that compute 6 metrics from frame statistics, then maps
    them to a 2D space, then use a threshold and a division line to select
    between VIRUS or BENIGN, see README at the root of the project for more
    information
    @param u the first vector of the 2D space base
    @param v the second vector of the 2D space base
    @param division_line the coefficients of the division line
    @param threshold the threshold value to reduce false detection rate *)
let classifier_acp_linearsvm_threshold (u : vec6) (v : vec6)
    (division_line : line2d) (threshold : float) (stats : Frame.frame_stats) :
    Pipeline.classes =
  let metrics_vec = compute_classifier_metrics stats in
  let u_coord = vec6_dot u metrics_vec and v_coord = vec6_dot v metrics_vec in
  (if v_coord <= threshold then false
   else v_coord >= (division_line.a *. u_coord) +. division_line.b)
  |> function
  | true -> Pipeline.VIRUS
  | false -> Pipeline.BENIGN

(** An example classifier whose values were given by the python script in
    "model_training" folder. An arbitrary threshold has been added to reduce
    false alarm, see README at the root of the project for more information *)
let example_classifier =
  let u =
    {
      x0 = 0.10519531;
      x1 = 0.17304703;
      x2 = 0.03068847;
      x3 = -0.51710629;
      x4 = 0.68243861;
      x5 = -0.47426313;
    }
  and v =
    {
      x0 = 0.39790852;
      x1 = 0.44313162;
      x2 = 0.26483797;
      x3 = -0.03618377;
      x4 = -0.56427307;
      x5 = -0.50542128;
    }
  and division_line = { a = 3.95089160063713; b = -2.0248155369488923 }
  and threshold = 6000. in
  classifier_acp_linearsvm_threshold u v division_line threshold
