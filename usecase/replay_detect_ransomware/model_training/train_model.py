#!/usr/bin/env python3

import sys
import pandas as pd
import matplotlib.pyplot as plt
import numpy as np

from sklearn.decomposition import PCA
from sklearn.preprocessing import normalize
from sklearn.model_selection import train_test_split
from sklearn import svm
from sklearn.metrics import f1_score

""" meaning of csv colums:
0 - is_virus
1 - len
2 - read_count
3 - write_count
4 - war_count
5 - wss
"""

if len(sys.argv) != 2:
    print(f"Usage: {sys.argv[0]} <path_to_csv_analysis>")
    exit(0)

csv = pd.read_csv(sys.argv[1], header=None)

WINDOW_DURATION_S = 10 # each frame last 10s
TRAIN_SIZE = len(csv) // 4 # use 25% of data for training and 75% for testing

# compute chosen metrics, see the README in the root of the project.
csv['io_p_s'] = csv[1] / WINDOW_DURATION_S
csv['read_p_s'] = csv[2] / WINDOW_DURATION_S
csv['write_p_s'] = csv[3] / WINDOW_DURATION_S
csv['war_p_s'] = csv[4] / WINDOW_DURATION_S
csv['wss_ratio'] = csv[5] / csv[1]
csv['war_ratio'] = csv[4] / csv[1]

metrics = ['io_p_s', 'read_p_s', 'write_p_s', 'war_p_s', 'wss_ratio', 'war_ratio']

test_false = csv[csv[0] == False]
test_true= csv[csv[0] == True]

# prepare data for the training
data = csv[metrics]
outs = csv[0]

# separate data into training and testing sets.
# A new execution of the script will change the repartition, and may lead to a better model
data_train, data_test, outs_train, outs_test = train_test_split(data, outs, train_size=TRAIN_SIZE, stratify=outs)

data_true = test_true[metrics]
data_false = test_false[metrics]

# make the pca only on train data
pca = PCA(2)
data_train_T = pd.DataFrame.transpose(data_train)
pca_test = pca.fit_transform(normalize(data_train_T))

vec_u = pca_test[:,0]
vec_v = pca_test[:,1]

# normalize vectors
vec_u = normalize([ vec_u ])[0]
vec_v = normalize([ vec_v ])[0]

# invert u, v to match detector implementation
vec_u, vec_v = - vec_v, vec_u

# print vectors of the computed basis
print(f"metrics = {metrics}")
print(f"vec_u = {vec_u}")
print(f"vec_v = {vec_v}")

# train svm to find the division line
X = np.transpose([ np.dot(data_train, vec_u), np.dot(data_train, vec_v) ])
y = outs_train

clf = svm.SVC(kernel="linear", class_weight={True: 1, False: 6})
clf.fit(X, y)

W=clf.coef_[0]
I=clf.intercept_
a = -W[0]/W[1]
b = I[0]/W[1]
f = lambda x : a * x - b

# print separating line equation
print(f"separating line: f(x) = {a} * x + {-b}")

X_test = np.transpose([ np.dot(data_test, vec_u), np.dot(data_test, vec_v) ])
y_test = outs_test
y_test_pred = clf.predict(X_test)

f1 = f1_score(y_test, y_test_pred)

# print f1 score, rerun multiple times the script to try to have a better result
print(f"f1_score test = {f1}")

# plot results
false_proj_u = np.dot(data_false, vec_u)
false_proj_v = np.dot(data_false, vec_v)

true_proj_u = np.dot(data_true, vec_u)
true_proj_v = np.dot(data_true, vec_v)

plt.scatter(false_proj_u, false_proj_v, color='blue')
plt.scatter(true_proj_u, true_proj_v, color='red', marker='+')

plt.plot(true_proj_u, f(true_proj_u), color='green')

plt.xlabel("proj_u")
plt.ylabel("proj_v")

plt.show()
