hwbench portable kit
====================

Measures data throughput between the parts of a PC and compares every result with
the manufacturer's theoretical maximum:

  CPU <-> RAM, CPU -> GPU, GPU -> CPU, GPU <-> VRAM,
  RAM -> SSD, SSD -> RAM, SSD -> RAM -> GPU

Every CPU group, GPU and fixed disk is tested; GPUs through D3D12, CUDA and Vulkan.


REQUIREMENTS ON THE TESTED PC
-----------------------------
- Windows 10 or 11, 64-bit.
- The normal graphics driver(s). Nothing else needs to be installed:
    D3D12   is part of Windows 10/11
    CUDA    comes with the NVIDIA graphics driver (nvcuda.dll)
    Vulkan  comes with the NVIDIA / AMD / Intel graphics driver (vulkan-1.dll)
  An API the GPU or driver does not support is skipped with a warning
  (for example CUDA on AMD/Intel GPUs, or Vulkan on very old NVIDIA GPUs).
- No administrator rights, no installation, no Visual C++ Redistributable.
- About 2.5 GB of free space on every disk that is tested.


HOW TO RUN
----------
1. Plug the USB drive into the PC. On a laptop, connect the charger and choose
   the "Best performance" power mode.
2. Close heavy programs (games, browsers, sync clients).
3. Double-click  run-hwbench.cmd  (or hwbench.exe).  A full run takes about 1-3 minutes.
4. The report is shown on screen and saved to
       results\<COMPUTERNAME>_<date>_<time>.txt
   on the USB drive. The window stays open until you press a key / Enter.
   The end of the report lists the top 5 apps using RAM, CPU and GPU while the
   test ran, since the results depend on what else the PC was doing.

Windows SmartScreen may warn about an unrecognised app the first time
("Windows protected your PC"): choose "More info" -> "Run anyway".

Options (open a terminal in this folder):
    run-hwbench.cmd --list                  show the detected hardware only
    run-hwbench.cmd --modules memory,gpu    run only some test groups
    run-hwbench.cmd --gpu-api cuda          use only one GPU API
    run-hwbench.cmd --storage-dir D:\       test only one volume
    hwbench.exe --help                      all options


WHAT THE STORAGE TEST WRITES
----------------------------
For every fixed disk, a temporary 2 GiB file named hwbench_<number>.tmp is written
to %TEMP% (system disk) or to the root of the disk's largest volume, read back,
and deleted. If a run is interrupted, that file may remain; it is safe to delete.
The USB drive itself is not tested unless Windows reports it as a fixed disk.


SPEC DATABASE
-------------
specs.json holds manufacturer figures that cannot be read from the hardware
(VRAM bandwidth, SSD datasheet speeds, CPU memory limits). If a result shows
"n/a" as theoretical value, add the device to specs.json - the file explains the
format - and run again. Names are matched against what the "System" section of
the report shows.
