#!/bin/bash
# n.sh <cam> <camera> "w h"...: the noise numbers
cd ~/buntos-build/camera-apps; L=$PWD/py/usr/lib/aarch64-linux-gnu; export CAM=$1; c=$2; shift 2
for s in "$@"; do LD_LIBRARY_PATH=$L:$L/blas:$L/lapack PYTHONPATH=$PWD/py/usr/lib/python3/dist-packages timeout 60 python3 noise.py $c $s 2>&1 | tail -4; done
