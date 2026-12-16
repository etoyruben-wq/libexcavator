# libexcavator V-PACK

**V-PACK** — це C/CUDA-бібліотека для зберігання розрідженого світу у форматі fixed-point
Q2.14 та передачі невеликих кадрів змін без створення повного dense-буфера кожного разу.

Реліз `v1.1.1` містить перевірений C11 core і референсні бенчмарки для CPU, NVIDIA CUDA,
AMD ROCm/HIP та Vulkan Compute.

## Основні можливості

- Розріджений arena з блоками по 64 клітинки.
- Значення у форматі fixed-point **Q2.14** без float-операцій у core.
- 64-бітні бітові маски активних клітинок.
- Щільне зберігання лише ненульових значень.
- Перевірка структури arena через `exc_arena_validate()`.
- Патч-пакети H2D розміром 8 байт.
- Захист від недійсних вказівників, блокування клітинок і переповнення.
- Вбудовані самоперевірки CRC32 та arena-корупції.

## Структура проєкту

| Файл | Призначення |
| --- | --- |
| `libexcavator.h` | Публічний C API та структури даних |
| `libexcavator.c` | Реалізація arena, CRC32 та застосування патчів |
| `bench_game_pcie_vpack.c` | CPU/DDR benchmark і 15 перевірок |
| `gpu_vpack_stream_bench.cu` | CUDA або ROCm/HIP GPU benchmark |
| `vpack_patch_vulkan.comp` | Референсний Vulkan Compute shader |
| `run_all.sh` | Автоматична збірка й запуск у Linux/macOS |
| `build_windows.bat` | Автоматична збірка в Windows |
| `FORUM_POSTS_EN_UA.md` | Форумний опис англійською та українською |
| `LICENSE` | MIT-ліцензія для публічного base-layer |

## Вимоги

### CPU benchmark

- GCC або Clang з підтримкою C11.
- Linux, macOS або Windows.

### Опціональні GPU backends

- **NVIDIA:** NVCC та сумісний GPU-драйвер.
- **AMD:** HIP/ROCm та сумісний AMD GPU.
- **Vulkan:** `glslangValidator` для перевірки shader у SPIR-V.

## Швидкий запуск

### Linux або macOS

```bash
chmod +x run_all.sh
./run_all.sh
```

Для швидкого benchmark:

```bash
./bench_vpack --quick
```

Для великого тесту:

```bash
./bench_vpack --large
```

Для запуску лише перевірок:

```bash
./bench_vpack --selftest
```

Якщо встановлено NVCC або HIPCC, `run_all.sh` збере відповідний GPU benchmark
автоматично. Якщо встановлено `glslangValidator`, скрипт також перевірить Vulkan shader.

### Windows

Відкрийте **Developer Command Prompt for VS** або термінал із MinGW у каталозі проєкту:

```bat
build_windows.bat
```

Скрипт використає MSVC, якщо доступний `cl.exe`, інакше спробує MinGW `gcc.exe`.

## Ручна збірка CPU benchmark

### GCC або Clang

```bash
gcc -std=c11 -O3 -march=native \
  -Wall -Wextra -Werror \
  libexcavator.c bench_game_pcie_vpack.c \
  -o bench_vpack

./bench_vpack --selftest
./bench_vpack --quick
```

### MSVC

```bat
cl /O2 /W4 /std:c11 libexcavator.c bench_game_pcie_vpack.c /Fe:excavator_bench.exe
excavator_bench.exe --selftest
excavator_bench.exe --quick
```

## Ручна збірка GPU

### NVIDIA CUDA

```bash
nvcc -O3 -std=c++14 \
  libexcavator.c gpu_vpack_stream_bench.cu \
  -o bench_gpu_nvidia

./bench_gpu_nvidia
```

### AMD ROCm/HIP

```bash
hipcc -O3 -D__USE_HIP__ \
  libexcavator.c gpu_vpack_stream_bench.cu \
  -o bench_gpu_amd

./bench_gpu_amd
```

### Vulkan SPIR-V

```bash
glslangValidator -V vpack_patch_vulkan.comp -o vpack_patch_vulkan.spv
```

## Формат даних

- Блок містить максимум 64 клітинки.
- Кожному ненульовому значенню відповідає один біт у `active_mask64`.
- Ненульові Q2.14-значення зберігаються послідовно в `payload_pool`.
- `pool_offset` визначає початок блоку в payload pool.
- Patch містить `node_idx`, `new_val_q14` та `tag`.

Типи та API оголошені у [`libexcavator.h`](libexcavator.h).

## Важливо перед використанням

- Передавайте дані лише від перевірених джерел або спочатку викликайте
  `exc_arena_validate()`.
- Результати бенчмарків залежать від CPU, оперативної пам'яті, PCIe і GPU.
- GPU бенчмарки на NVIDIA та AMD включені як готові до використання програми,
  але реальні швидкості залежать від апаратного середовища.
- Окремі proprietary R&D-модулі не входять у цей публічний пакет.

## Ліцензія

Публічний base-layer розповсюджується за MIT License зі **сферичною обмеженою
визначеністю:** ліцензія поширюється лише на файли, включені в цей архів.
Дивіться [`LICENSE`](LICENSE).
