# hwbench

A hardware throughput benchmark for Windows. It measures CPU ↔ RAM, CPU ↔ GPU,
GPU ↔ VRAM, SSD ↔ RAM and SSD → RAM → GPU bandwidth on every CPU group, GPU and disk in
the machine. GPUs are tested through D3D12, CUDA and Vulkan. Each result is printed next
to the manufacturer's theoretical maximum.

## Download

**[Download hwbench-kit.zip](https://github.com/achitan/hwbench/releases/latest/download/hwbench-kit.zip)**
from the [latest release](https://github.com/achitan/hwbench/releases/latest).

1. Unzip it anywhere, for example to a USB drive.
2. On the PC to test, double-click `run-hwbench.cmd` (or `hwbench.exe`).
3. Read the results on screen. Each run is also saved to `results\` in the kit folder.

The kit runs on any 64-bit Windows 10/11 PC that has its normal graphics driver. It
needs no installation, no administrator rights, no CUDA Toolkit and no Visual C++
Redistributable. Windows SmartScreen may warn the first time because the exe is not
signed: choose *More info → Run anyway*.

The report ends with the top 5 apps that were using RAM, CPU and GPU during the run, so
you can judge how busy the PC was. `README.txt` in the zip covers the options and the
temporary files the storage test writes.

## Linux version (older PCs)

The `for_linux_wip` branch has a separate Linux version in [linux/](linux/README.md), aimed at
older hardware (Ubuntu 22.04, Sandy Bridge-era CPUs, Fermi GPUs with the NVIDIA 390 driver).
It adds cache bandwidth, memory latency, random 4 KiB disk reads and a Hyper-Threading
comparison, and tests GPUs through CUDA and OpenGL.

## Building from source

Open this folder in Visual Studio 2022 or later (*File → Open → Folder*), select
**x64 Release** and the **hwbench.exe** startup item, then press **Ctrl+F5**.
To package your own build as a kit, run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\make-kit.ps1
```

This creates `dist\hwbench-kit\` and `dist\hwbench-kit.zip`.

See **[docs/TUTORIAL.md](docs/TUTORIAL.md)** for the prerequisites, build steps,
command-line options, how to read the results, how to extend the spec database, and how
to add modules or GPU backends.
