# BLK based Windows ransomware classifier

This project aim to detect ransomware pattern in BLK (disk block read/write operations) IO logs.
A 'Support Vector Machine' (SVM) powered classifier is proposed trained on [RanSAP](https://github.com/manabu-hirano/RanSAP) dataset.
A program has been developed to replicate IO operations with the best accuracy to benchmark the classifier in live test environment.

## Folder content

- ./analyze_disk : main programs written in [OCaml](https://ocaml.org/) to analyze dataset, replicate IOs, classify IOs…
- ./model_training : python script to train detection model using [scikit learn](https://scikit-learn.org/)
- ./results_1100.txt : result when applying detection on the dataset with the model trained and a threshold of 1100 on the secondary axis (see "model_training")
- ./run.sh : run the classifier on the dataset
- ./dummyFS : a custom [Fuse](https://github.com/libfuse/libfuse) filesystem to emulate big files. It's useful to give the virtual machine a fake virtual disk of 128GiB to replicate ransomware IOs on

## Classifier creation method

1. The classifier has been trained on the 'original/win7-120gb-ssd' folder from the RanSAP dataset
2. The classifier works by collecting metrics on all IOs operations, sorted by increasing time, collected on disjoint intervals of 10s duration. This results in one sample per interval
3. around 25% of samples were used for model training, and 75% for model testing
4. The metrics space dimension is reduced to a 2D space by a 'Principle Component Analysis' (PCA)
5. The vectors of the 2D space are classified by an SVM with a linear kernel
6. To reduce the false detection rate, an arbitrary threshold has been added on the Y axis of the 2D space
7. The resulting classifier achieved an approximately F1 score of 0.7 (see pictures)

## Classifier inference method

1. Collect the same metrics in the same way as explained before
2. For each sample, project the coordinates on the 2 vectors ($u$, $v$) that define the 2D space computed by the PCA (plotted by the classifier creation script)
4. If the threshold on the $v$ coordinate is not reached, return "Benign"
5. Is the threshold is met, test if the sample is up ("Virus") or down ("Benign") the separator line computed by the SVM (the line equation is printed by the classifier creation script)

## Considered metrics

For each 10s interval, the following metrics are recorded, [inspired by an Alibaba paper](https://www.usenix.org/conference/osdi24/presentation/wang-zhongyu):

1. 'io_p_s' : number of BLK operation **of any type** in the batch divided by the batch duration
2. 'read_p_s' : number of BLK operation **of type "read" (R)** in the batch divided by the batch duration 
3. 'write_p_s' : number of BLK operation **of type "write" (W)** in the batch divided by the batch duration
4. 'war_p_s' : number of BLK operation **of type "write after read" (WAR)** (see explanation below) in the batch divided by the batch duration
5. 'wss_ratio' : number of distincts disk blocks of 512B accessed in the batch, called **"Working Set Size" (WSS)**, divided by the number of operations (of any type) in the batch
6. 'war_ratio' : number of BLK operation **of type "write after read" (WAR)** (see explanation below) in the batch divided by the number of operation (of any type) in the batch

### "Write After Read" (WAR) meaning

A WAR pattern consists of a "write" operation occurring just after a "read" operation from the point of view of a disk block in the same 10s batch.

In the BLK logs, what disk block is accessed (in read or write) is known thanks to the "Logical BLock Address" (LBA) and the size (a multiple of 512B, the size of one block) of the IO operation.

The number of WAR is increased each time the following pattern is seen in the 10s batch (disk operations are ordered by increasing time):
1. **Read** operation applied on the 512B disk block **whose index is $X$**
2. Any number of operation applied on 512B disk blocks whose indexes **are different from $X$**
3. **Write** operation applied on the 512B disk block **whose index is $X$**

This definition of WAR is more precise and detects more situations than the naive solution, which would only consider adjacent read and write operations.
But it causes more calculation work (see next section).

### Remark on WAR and WSS collection performance

The WAR and WSS measurements require far more computing work from the detection process than other metrics. As explained by the [Alibaba paper](https://www.usenix.org/conference/osdi24/presentation/wang-zhongyu), we need to maintain a [DIET](https://typelevel.org/cats-collections/diet.html) structure to track previous seen disk blocks of 512B (identified by their index) in the batch, leading to a $\mathcal{O}(n\log{n})$ time constraint.
The other metrics can be collected in $\mathcal{O}(1)$ computational time.
