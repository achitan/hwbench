#!/bin/sh
# Builds hwbench for Linux into linux/build/. Needs: build-essential cmake
set -e
cd "$(dirname "$0")"
for tool in cmake g++ make; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Missing $tool. Install the build tools with:"
        echo "    sudo apt install build-essential cmake"
        exit 1
    fi
done
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
echo
echo "Built: $(pwd)/build/hwbench"
echo "Run:   ./build/hwbench          (sudo -E ./build/hwbench adds the RAM module speeds)"
