#!/bin/sh
# Builds and runs the hardware-free unit tests (needs g++ and python3).
set -e
cd "$(dirname "$0")"
mkdir -p build
python3 - <<'PY'
import csv
with open("build/test_route.csv", "w", newline="") as f:
    w = csv.writer(f)
    n = 91
    for i in range(n):
        w.writerow([35.0 + 0.009 * i / (n - 1), 33.0, 50.0 * i / (n - 1)])
PY
python3 ../tools/make_route.py build/test_route.csv build/test.rte --id 7 --name "Test route"
g++ -std=c++17 -Wall -Wextra -O1 -o build/test_core test_core.cpp
./build/test_core build/test.rte
