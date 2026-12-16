@echo off
setlocal
echo [libexcavator v1.1.1] Building Hardened Zero-Float C11 V-PACK Benchmark on Windows...

where cl >nul 2>nul
if %ERRORLEVEL% EQU 0 (
    cl /O2 /W4 /std:c11 libexcavator.c bench_game_pcie_vpack.c /Fe:excavator_bench.exe
    excavator_bench.exe --selftest
    excavator_bench.exe %*
    goto :check_cuda
)

where gcc >nul 2>nul
if %ERRORLEVEL% EQU 0 (
    gcc -std=c11 -O3 -march=native -Wall -Wextra -Werror libexcavator.c bench_game_pcie_vpack.c -o excavator_bench.exe
    excavator_bench.exe --selftest
    excavator_bench.exe %*
    goto :check_cuda
)

echo ERROR: Neither MSVC (cl.exe) nor MinGW (gcc.exe) found in PATH.
exit /b 1

:check_cuda
where nvcc >nul 2>nul
if %ERRORLEVEL% EQU 0 (
    nvcc -O3 libexcavator.c gpu_vpack_stream_bench.cu -o excavator_gpu_nvidia.exe
    excavator_gpu_nvidia.exe
)
endlocal
