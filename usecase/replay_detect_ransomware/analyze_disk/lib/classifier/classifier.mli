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

val classifier_acp_linearsvm_threshold :
  vec6 -> vec6 -> line2d -> float -> Pipeline.classify
(** Simple classifier that compute 6 metrics from frame statistics, then maps
    them to a 2D space, then use a threshold and a division line to select
    between VIRUS or BENIGN, see README at the root of the project for more
    information
    @param u the first vector of the 2D space base
    @param v the second vector of the 2D space base
    @param division_line the coefficients of the division line
    @param threshold the threshold value to reduce false detection rate *)

val example_classifier : Pipeline.classify
(** An example classifier whose values were given by the python script in
    "model_training" folder. An arbitrary threshold of 1300 has been added to
    reduce false alarm, see README at the root of the project for more
    information *)
