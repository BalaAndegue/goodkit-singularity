# Model Training

This folder contains scripts to generate input for the classifier model and train it.
To learn more about the methods and the inner work of the scripts, see the README in the root of the project.

## Folder content

- ./collect_metrics.sh : bash script to run the analyzer program on all subfolder inside the "original/win7-120gb-ssd" folder of the [RanSAP](https://github.com/manabu-hirano/RanSAP) dataset. The output with all computed metrics is saved in "/tmp/a.csv" and can be used to train a new model
- ./train_model.py : train a new classifier model using the [python sklearn](https://scikit-learn.org/stable/index.html) and the CSV file output of the "collect_metrics.sh" script. It plots the result of the PCA and SVM with matplotlib. It prints in the console all computed objects needed to write a detector, these are:
    1. vec_u and vec_v used to project the metrics in a 2D space computed by the PCA
    2. $f(x) = a \times x + b$, the separation line equation computed by the SVM
- \*.png : screenshots of an execution of the "train_model.py" script
- ./shell.nix : a [Nix](https://nixos.org/) Devshell to get a python environment with required dependencies
