#!/usr/bin/env bash
set -euo pipefail

echo "[libexcavator v1.1.1] Building Hardened Zero-Float C11 V-PACK Benchmark..."
CC_BIN="${CC:-gcc}"
if ! command -v "$CC_BIN" >/dev/null 2>&1; then
    CC_BIN="clang"
fi

"$CC_BIN" -std=c11 -O3 -march=native -Wall -Wextra -Werror \
    libexcavator.c bench_game_pcie_vpack.c -o bench_vpack

./bench_vpack --selftest
./bench_vpack "$@"

if command -v nvcc >/dev/null 2>&1; then
    echo ""
    echo "[libexcavator v1.1.1] NVIDIA CUDA (nvcc) detected! Running hardware PCIe+VRAM benchmark..."
    nvcc -O3 -std=c++14 libexcavator.c gpu_vpack_stream_bench.cu -o bench_gpu_nvidia
    ./bench_gpu_nvidia
fi

if command -v hipcc >/dev/null 2>&1; then
    echo ""
    echo "[libexcavator v1.1.1] AMD ROCm (hipcc) detected! Running hardware PCIe+VRAM benchmark..."
    hipcc -O3 -D__USE_HIP__ libexcavator.c gpu_vpack_stream_bench.cu -o bench_gpu_amd
    ./bench_gpu_amd
fi

if command -v glslangValidator >/dev/null 2>&1; then
    echo ""
    echo "[libexcavator v1.1.1] Validating Vulkan Compute shader to SPIR-V..."
    glslangValidator -V vpack_patch_vulkan.comp -o vpack_patch_vulkan.spv
fi
