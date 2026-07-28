#!/usr/bin/env bash

JOBS_LIMIT=10

if [ $# -ne 2 ]
  then
    echo "Usage: $0 <ransap_root_folder> <generated_csv_path>"
    exit
fi

RANSAP="$1/original/win7-120gb-ssd"

OUTPUT_CSV=$2

# (see paper page 7)
# Benign workloads:
BENIGN="AESCrypt SDelete Zip Excel Firefox"

# Virus workloads:
VIRUS="TeslaCrypt TeslaCrypt-largefiles TeslaCrypt-w10dirs Cerber Cerber-largefiles Cerber-w10dirs WannaCry WannaCry-largefiles WannaCry-w10dirs GandCrab4 GandCrab4-largefiles GandCrab4-w10dirs Ryuk Ryuk-largefiles Ryuk-w10dirs Sodinokibi Sodinokibi-largefiles Sodinokibi-w10dirs Darkside Darkside-largefiles Darkside-w10dirs"

OCAML_ANALYSIS_BIN="../analyze_disk/_build/default/bin/trace_analysis.exe"

rm -f "${OUTPUT_CSV}"

for folder in $BENIGN;
do
  echo "${folder}"
  for subfolder in "${RANSAP}/${folder}"/*;
  do
    echo "${subfolder}"
    ${OCAML_ANALYSIS_BIN} "${subfolder}" benign "${OUTPUT_CSV}" &

    # wait until less than JOBS_LIMIT subtasks are running
    while [ "$(jobs -rp | wc -l)" -ge $JOBS_LIMIT ]
    do
	sleep 1
    done
  done
done

for folder in $VIRUS;
do
  echo "${folder}"
  for subfolder in "${RANSAP}/${folder}"/*;
  do
    echo "${subfolder}"
    ${OCAML_ANALYSIS_BIN} "${subfolder}" virus "${OUTPUT_CSV}" &

    # wait until less than JOBS_LIMIT subtasks are running
    while [ "$(jobs -rp | wc -l)" -ge $JOBS_LIMIT ]
    do
        sleep 1
    done
  done
done
