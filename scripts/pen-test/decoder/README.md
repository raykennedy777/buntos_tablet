# Decoder for the pressure of the pen

The format is in the head of `novatek-nvt-pen.h`, which the patch here adds to the touch driver (after patch 0420).

| File | Job |
|---|---|
| `seg.py`, `fit.py` | Read the recordings in `~/pen-test/results` and fit the table level ↔ code. `fit.py 6`: 6 puts full force at level 63 |
| `online.py`, `tune.py`, `vit.py`, `sparse.py` | The decoder in Python, step by step to the integer form. `sparse.py <time of a recording>` keeps that recording out of the fit and tests with it |
| `fine.py`, `sweep.py` | A finer table, and other limits for jumps: both no gain (2026-12-27) |
| `gen.py` | Prints the tables in C. The header is `head.txt` + tables + `tail.txt` |
| `tables.h` | The tables in the driver. A second fit without the 7/8 values of the firmware gave worse ones: its level 6 took codes of other levels |
| `test.c`, `cmp.py` | Run the C decoder on the recordings and compare versions with the best estimate over the whole stroke |
| `ch.sh`, `mk.sh` | Build chroot without root, and the build of the module for kernel `-21`, in `~/buntos-build/pen` |

They need numpy (a folder `np/` next to them is enough) and `SP=<this folder>` in the environment. The recordings and compiled files are not for git.
