#!/bin/sh
set -e
cd usecase/diamorphine
make
cd ..
cd spy
make
cd ..
cd adore-ng
make
cd ..
cd sutekh
make
cd ..
cd singularity
make
cd ../..
ls usecase/*/*.ko
cp usecase/*/*.ko images_builder/guest-bloated
