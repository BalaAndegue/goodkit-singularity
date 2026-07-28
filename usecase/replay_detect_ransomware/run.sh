#!/usr/bin/env bash

if [ $# -ne 1 ]
  then
    echo "Usage: $0 <ransap_root_folder>"
    exit
fi

RANSAP="$1/original/win7-120gb-ssd"

# (see paper page 7)
# Benign workloads:
BENIGN="AESCrypt SDelete Zip Excel Firefox"

# Virus workloads:
VIRUS="TeslaCrypt TeslaCrypt-largefiles TeslaCrypt-w10dirs Cerber Cerber-largefiles Cerber-w10dirs WannaCry WannaCry-largefiles WannaCry-w10dirs GandCrab4 GandCrab4-largefiles GandCrab4-w10dirs Ryuk Ryuk-largefiles Ryuk-w10dirs Sodinokibi Sodinokibi-largefiles Sodinokibi-w10dirs Darkside Darkside-largefiles Darkside-w10dirs"

OCAML_ANALYSIS_BIN="./analyze_disk/_build/default/bin/trace_detector.exe"

for folder in $BENIGN;
do
  echo "${folder}"
  for subfolder in "${RANSAP}/${folder}"/*;
  do
    echo "${subfolder}"
    ${OCAML_ANALYSIS_BIN} "${subfolder}"
  done
done

for folder in $VIRUS;
do
  echo "${folder}"
  for subfolder in "${RANSAP}/${folder}"/*;
  do
    echo "${subfolder}"
    ${OCAML_ANALYSIS_BIN} "${subfolder}"
  done
done
