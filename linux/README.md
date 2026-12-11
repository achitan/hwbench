# hwbench for Linux (older PCs)

A separate Linux version of hwbench, written for older hardware such as a 2011
Sandy Bridge laptop with a Fermi GeForce. It shares no code with the Windows version.
It runs on Ubuntu 22.04 with the NVIDIA 390 legacy driver, and on any other x86-64
Linux with GCC 7 or newer.

| Area | Tests | How |
|---|---|---|
| CPU ↔ RAM | read, non-temporal write, copy: all threads, **one thread per core** (Hyper-Threading comparison), each NUMA node, one thread | SSE2 or AVX kernels, chosen at runtime (no AVX2 needed) |
| CPU caches | L1 / L2 / L3 read bandwidth, one thread and one thread per core | working set of half the cache, bytes/cycle per core |
| Memory latency | L1, L2, L3 and RAM load-to-use latency | random pointer chasing over 64-byte lines |
| CPU ↔ GPU | host → device, device → host | CUDA driver API (pinned memory), OpenGL buffer copies |
| GPU ↔ VRAM | device → device copy | CUDA, OpenGL |
| Disk | sequential write and read, **random 4 KiB reads** (QD1 latency and IOPS, QD32 IOPS) | `O_DIRECT` + kernel AIO, temporary file |
| Disk → RAM → GPU | streaming upload of the test file | CUDA (pinned) and OpenGL |

Results are printed next to the theoretical maximums, as in the Windows version, and
saved to `results/<host>_<date>_<time>.txt` next to the executable. The report ends
with the top 5 programs using RAM, CPU and GPU while the test ran.

## Build

```sh
sudo apt install build-essential cmake
./build.sh
```

The build needs no GPU SDK or `-dev` packages. CUDA (`libcuda.so.1`), OpenGL
(`libGL.so.1`, `libEGL.so.1`, `libX11.so.6`) and NVML (`libnvidia-ml.so.1`) are loaded
when hwbench starts, and an API whose library is missing is skipped. The binary
contains no CPU-specific code paths that would crash on an old CPU (no `-march=native`).

## Run

```sh
./build/hwbench                 # everything
./build/hwbench --list          # detected hardware and GPU APIs only
./build/hwbench --modules memory,cache,latency
./build/hwbench --modules gpu --gpu-api cuda
./build/hwbench --help          # all options
```

- **sudo** (`sudo -E ./build/hwbench`) lets hwbench read the RAM modules' speed from
  SMBIOS, see other users' processes in the system-load summary, and test disks whose
  filesystems your user cannot write to. `-E` keeps `$DISPLAY` for OpenGL. The report
  file is handed back to your user.
- **Storage:** a 1 GiB temporary file `hwbench_<pid>.tmp` is created in your home
  folder, `/tmp` or the disk's mount point, then deleted at once. The kernel frees it
  even if hwbench is killed. Disks with no mounted filesystem are skipped. Use
  `--storage-dir <path>` to test one particular filesystem.
- **OpenGL** uses the X display (GLX) when there is one, otherwise headless EGL (NVIDIA
  device platform or Mesa surfaceless), so it also works over SSH. It tests the GPU
  that drives the display.
- **Old SSDs** with SandForce controllers compress data, so the disk test writes random
  data.

## NVIDIA driver for Fermi GPUs (GeForce 400/500, e.g. GTX 560M)

Fermi GPUs have no Vulkan, and NVIDIA's last driver for them is the **390.xx legacy**
branch. It provides CUDA, OpenGL 4.6 and NVML. Ubuntu packages it up to **22.04**:

```sh
sudo apt install nvidia-driver-390
sudo reboot
```

If the driver module fails to build on a newer HWE kernel, install the 22.04 GA kernel
(`linux-generic`) and boot that kernel. With the open-source `nouveau` driver, Fermi
GPUs stay at boot clocks, so their GPU results would mean little. hwbench prints the
driver in use under *GPUs*.

## Theoretical maximums

| Path | Source |
|---|---|
| CPU ↔ RAM | DIMM speed × bus width from SMBIOS (needs sudo), capped by the CPU's published limit in `specs.json`; without sudo, the `specs.json` value |
| CPU ↔ GPU | negotiated PCIe link (gen 1/2: 8b/10b encoding), re-read after warm-up because idle GPUs slow their link down; integrated GPUs: RAM |
| GPU ↔ VRAM | `specs.json`; otherwise memory clock × bus width reported by CUDA |
| Disk | `specs.json` datasheet; otherwise the SATA link (1.5 / 3 / 6 Gb/s) or NVMe PCIe link. HDDs are slower than their interface |
| Caches, latency | none; the notes give bytes/cycle and cycles at the CPU's max clock |

`config/specs.json` is copied next to the executable at build time. Linux reports
only the first 16 characters of SATA model names, so storage entries match on short
names such as `Samsung SSD 850`.

## Testing aids

| Variable | Effect |
|---|---|
| `HWBENCH_KERNELS=sse2` | use the SSE2 kernels even when AVX is available (pre-AVX behaviour) |
| `HWBENCH_DMI_TABLE=<file>` | parse a saved SMBIOS table instead of `/sys/firmware/dmi/tables/DMI` |

## Code layout

```
linux/
  CMakeLists.txt, build.sh, config/specs.json
  src/common    strings, units/stats/barrier/page buffers, JSON, results
  src/sysinfo   CPU topology and caches, SMBIOS memory, PCI/PCIe, disks and mounts, system load
  src/specs     spec database, theoretical maximums
  src/gpu       IGpuDevice interface, CUDA driver API backend, OpenGL (GLX/EGL) backend
  src/bench     modules: memory, cache, latency, gpu, storage (+ kernels, direct I/O)
  src/report    console tables and the system-load summary
  src/app       options and main (module registry, report file)
```

Each module implements `IBenchmarkModule` (`src/bench/module.h`) and is listed in
`src/app/main.cpp`. A GPU API implements `IGpuBackend` / `IGpuDevice`
(`src/gpu/gpu_device.h`).
