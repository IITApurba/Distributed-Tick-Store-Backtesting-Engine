#!/usr/bin/env bash
# Build, generate a small dataset and run one backtest.
set -euo pipefail
cd "$(dirname "$0")/.."

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/tsctl generate --data data/demo --events 100000
./build/tsctl info --data data/demo
./build/tsctl backtest --data data/demo --strategy momentum --workers 4
