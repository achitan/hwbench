# hwbench

A modular C++20 hardware throughput benchmark for Windows. It measures CPU ↔ RAM,
CPU ↔ GPU, GPU ↔ VRAM, SSD ↔ RAM and SSD → RAM → GPU bandwidth on every CPU group, GPU
and disk in the machine. GPUs are tested through D3D12, CUDA and Vulkan. Each result is
printed next to the manufacturer's theoretical maximum.

**Quick start:** open this folder in Visual Studio (*File → Open → Folder*), select
**x64 Release** and the **hwbench.exe** startup item, then press **Ctrl+F5**.

See **[docs/TUTORIAL.md](docs/TUTORIAL.md)** for prerequisites, build steps, command-line
options, how to read the results, how to extend the spec database, and how to add
modules or GPU backends.
