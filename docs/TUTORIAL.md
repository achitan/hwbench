# hwbench tutorial (Windows / Visual Studio)

hwbench measures how fast data moves between the parts of a PC and compares every
result with the manufacturer's theoretical maximum:

| Path | What is measured |
|---|---|
| CPU ↔ RAM | read, non-temporal write and copy bandwidth |
| CPU → GPU, GPU → CPU | host ↔ VRAM transfers over PCIe (or shared RAM for integrated GPUs) |
| GPU ↔ VRAM | VRAM-to-VRAM copy bandwidth |
| RAM → SSD, SSD → RAM | sequential unbuffered write / read |
| SSD → RAM → GPU | a file streamed from the SSD into GPU memory |

Every CPU group, GPU and disk in the machine is tested. GPUs are tested through each API
that supports them: **D3D12** (all vendors), **CUDA** (NVIDIA) and **Vulkan** (all vendors).

> hwbench currently runs on **Windows 10/11 x64 only**.

---

## 1. Install the prerequisites

| Component | Required? | Notes |
|---|---|---|
| **Visual Studio 2022 or 2026** | yes | Community edition is fine. Workload **Desktop development with C++**; it includes *C++ CMake tools for Windows* and the Windows SDK. |
| **CUDA Toolkit** 12.x / 13.x | optional | Enables the CUDA backend. Only the runtime library is used: no `.cu` files, no nvcc build step. |
| **Vulkan SDK** (LunarG) | optional | Enables the Vulkan backend. Only the headers are used at build time. |

The optional SDKs can be installed from a PowerShell prompt:

```powershell
winget install --id KhronosGroup.VulkanSDK --exact
```

```powershell
winget install --id Nvidia.CUDA --exact
```

**Restart Visual Studio after installing an SDK.** The installers set environment
variables (`VULKAN_SDK`, `CUDA_PATH`) that a Visual Studio instance which was already
open does not see. Without the restart CMake silently builds without that backend.

A backend whose SDK is missing is simply left out. The build never fails because of it.

---

## 2. Open and build the project in Visual Studio

1. Start Visual Studio and choose **File → Open → Folder…**, then select the
   `benchmark_tool` folder (the one containing `CMakeLists.txt`). Do *not* open a
   `.sln`: the project is CMake-based and Visual Studio reads it directly.
2. Visual Studio runs CMake automatically. In the toolbar's configuration drop-down pick
   **x64 Release** for real measurements (**x64 Debug** is only for stepping through code;
   its numbers are meaningless).
3. Check the **Output** window (*Show output from: CMake*) for these lines:
   ```
   hwbench: CUDA backend enabled (CUDA 13.3.73)
   hwbench: Vulkan backend enabled (headers: C:/VulkanSDK/1.4.363.0/include)
   ```
   A line ending in `... not found - ... backend disabled` means that SDK was not found.
4. In the **Select Startup Item** drop-down choose **hwbench.exe**.
5. **Build → Build All** (`Ctrl+Shift+B`).

The build output goes to `out\build\x64-release\app\`. It contains `hwbench.exe` and the
spec database `specs.json`. The build copies `specs.json` again whenever you edit
`config\specs.json`.

### Building from the command line instead

Open **Developer PowerShell for VS** (Start menu). It has the compiler, CMake and Ninja
on `PATH`. Then, from the project folder:

```powershell
cmake --preset x64-release
```

```powershell
cmake --build --preset x64-release
```

---

## 3. Run it

From Visual Studio press **Ctrl+F5** (*Start Without Debugging*). Or run it from a terminal:

```powershell
.\out\build\x64-release\app\hwbench.exe
```

A full run takes about one to two minutes. No administrator rights are needed.

### For reliable numbers
- Use a **Release** build.
- On a laptop: **plug in the charger** and select the *Best performance* power mode.
- Close heavy applications (browsers, games, sync clients).
- Run it twice: the first run after boot can be affected by background tasks and by the
  GPU waking up from a low-power state.

### Command-line options

| Option | Default | Meaning |
|---|---|---|
| `--list` | | Print the detected hardware only, run no test |
| `--modules memory,gpu,storage` | all | Choose which test groups run |
| `--specs <file>` | `specs.json` next to the exe | Use another spec database |
| `--mem-size <MiB>` | 1024 | CPU↔RAM buffer size (raised automatically to ≥ 8× L3 cache) |
| `--mem-iters <n>` | 5 | Measured iterations per memory test |
| `--gpu-api d3d12,cuda,vulkan` | all built | Which GPU APIs to use |
| `--gpu-size <MiB>` | 256 | GPU transfer size (capped at ¼ of VRAM) |
| `--gpu-iters <n>` | 10 | Measured iterations per GPU test |
| `--storage-dir <path>` | every disk | Test only the volume containing this folder |
| `--storage-size <MiB>` | 2048 | Size of the temporary test file |
| `--storage-block <KiB>` | 1024 | Block size of each read/write |
| `--storage-qd <n>` | 8 | Number of I/Os kept in flight (queue depth) |
| `--storage-iters <n>` | 3 | Read / SSD→GPU passes |
| `--chunk <MiB>` | 8 | Chunk size of the SSD→GPU pipeline |

Examples:

```powershell
.\out\build\x64-release\app\hwbench.exe --modules gpu --gpu-api cuda
```

```powershell
.\out\build\x64-release\app\hwbench.exe --modules storage --storage-dir D:\ --storage-size 8192
```

### Passing arguments when debugging in Visual Studio
Right-click `CMakeLists.txt` in *Solution Explorer* → **Add Debug Configuration** →
*Default*. Visual Studio creates `.vs\launch.vs.json`; add an `args` array to the
`hwbench.exe` entry:

```json
{
  "type": "default",
  "project": "CMakeLists.txt",
  "projectTarget": "hwbench.exe (app\\hwbench.exe)",
  "name": "hwbench.exe (gpu only)",
  "args": [ "--modules", "gpu" ]
}
```

---

## 4. Reading the output

The run has three parts.

**1. System summary**: what was detected, and the theoretical values derived from it:

```
CPU       13th Gen Intel(R) Core(TM) i7-1355U (GenuineIntel)
          1 package(s), 10 cores, 12 threads, 1 NUMA node(s), hybrid: yes, AVX2: yes, ...
          published max memory bandwidth: 83.2 GB/s (Intel ARK)
Memory    15.7 GiB total, 2 module(s)
          DIMM A     Samsung M471A1G44AB0-CWE 8.0 GiB DDR4 @ 3200 MT/s (rated 3200), 64-bit
          theoretical: 51.20 GB/s  [DDR4-3200 x 128-bit bus (SMBIOS)]
GPUs      NVIDIA GeForce MX550 [10DE:1F9F] PCIe 4.0 x4 (device max PCIe 4.0 x16)
Disks     #0 BC901 NVMe SK hynix 512GB (NVMe SSD, 476.9 GiB), volumes C:\
GPU APIs  D3D12, CUDA, Vulkan
```

**2. Progress lines**: one `[info]` line per measurement while the tests run.

**3. Result tables**: one table per data path:

```
=== CPU -> GPU ===========================================================
Test            Device                          Best GB/s  Median  Theory GB/s  Eff.  Ref
Host to device  NVIDIA GeForce MX550 [CUDA]          6.18    6.17         7.88   78%  [1][2]
  [1] theoretical: PCIe 4.0 x4 negotiated link
  [2] note: link running below device max (PCIe 4.0 x16)
```

| Column | Meaning |
|---|---|
| Best / Median | fastest and median iteration, in GB/s (10⁹ bytes/s, the unit vendors use) |
| Theory GB/s | theoretical maximum for this path; `n/a` if it could not be determined |
| Eff. | best ÷ theoretical |
| Ref | footnotes below the table: where the theoretical value comes from, plus notes |

### Where the theoretical maximums come from

| Path | Source |
|---|---|
| CPU ↔ RAM | memory speed × total bus width, read from the firmware's SMBIOS tables (e.g. DDR4-3200 × 128 bit = 51.2 GB/s). It is capped by the CPU's limit if `specs.json` lists one. |
| CPU ↔ GPU (discrete) | the PCIe link the GPU has *negotiated right now* (generation × lanes, after encoding overhead). It is read again after a warm-up, because laptop GPUs lower their link speed when idle. |
| CPU ↔ GPU, VRAM (integrated) | system RAM bandwidth (the iGPU has no VRAM of its own) |
| GPU ↔ VRAM | `specs.json`; otherwise the memory clock × bus width that CUDA reports |
| SSD | `specs.json` datasheet speeds; otherwise the interface limit (NVMe PCIe link or SATA III 600 MB/s) |
| SSD → RAM → GPU | the slower of the SSD and the CPU → GPU link |

### What to expect
Real hardware never reaches 100%. Typical efficiencies:

- **CPU ↔ RAM: 65–85%.** A single thread is often well below that: one core cannot keep
  enough memory requests in flight to use every channel.
- **CPU ↔ GPU over PCIe: 75–90%.** The rest goes to PCIe packet overhead.
- **GPU ↔ VRAM copy: 80–90%.**
- **SSD read: 90–100% of the datasheet figure.** Write can briefly *exceed* 100%: the
  drive's fast SLC cache absorbs short bursts. Use a larger `--storage-size` to get past it.
- **Integrated GPU transfers: well below the RAM figure.** The GPU's copy engine, not the
  memory, is the bottleneck.
- **APIs on the same GPU** (D3D12 / CUDA / Vulkan) normally agree within a few percent.
  Bigger gaps point at driver differences.

---

## 5. Adding hardware to the spec database

Values a device cannot report itself (VRAM bandwidth, SSD datasheet speeds, CPU memory
limits) live in `config\specs.json`. Entries are matched by a **case-insensitive
substring of the name shown in the System summary**. When several entries match, the
longest `match` wins, so a capacity-specific entry can override a generic one:

```json
"storage": [
  { "match": "BC901",                     "seq_read_mbs": 5000, "seq_write_mbs": 4500, "source": "SK hynix catalog (512 GB / 1 TB)" },
  { "match": "BC901 NVMe SK hynix 256GB", "seq_read_mbs": 4700, "seq_write_mbs": 2500, "source": "SK hynix catalog (256 GB)" }
]
```

| Section | Fields |
|---|---|
| `cpus` | `max_memory_bandwidth_gbs`, `memory_channels` |
| `gpus` | `vram_bandwidth_gbs`, `pcie_gen`, `pcie_lanes` (PCIe is only used if the live link cannot be read) |
| `storage` | `seq_read_mbs`, `seq_write_mbs` (MB/s, as printed on SSD datasheets) |

Every entry should have a `source`; it is printed in the footnotes. `//` comments are
allowed. Rebuild (or copy the file next to `hwbench.exe`) after editing it.

---

## 6. How the code is organised

Each folder under `src\` is an independent static library with its public headers in
`include\hwb\<module>\`:

```
app\                 hwbench.exe: command line, module registry (main.cpp)
config\specs.json    spec database
src\core             units, statistics, results, logging, JSON parser, configuration
src\sysinfo          CPU topology, SMBIOS memory, PCIe links, disks and volumes
src\specs            spec database loader, theoretical-maximum calculations
src\framework        IBenchmarkModule interface + Context
src\report           console output
src\memory           CPU <-> RAM module
src\gpu\api          IGpuBackend / IGpuDevice interface
src\gpu\d3d12        Direct3D 12 backend
src\gpu\cuda         CUDA backend      (built only if the CUDA Toolkit is found)
src\gpu\vulkan       Vulkan backend    (built only if the Vulkan SDK is found)
src\gpu              backend registry + GPU module
src\storage          SSD and SSD -> RAM -> GPU module
```

Modules only see each other through these interfaces. For example, the storage module
streams into GPUs through `IGpuDevice` and does not know which API is behind it.

### Adding a benchmark module
1. Create `src\<name>\` with a `CMakeLists.txt` that builds `hwb_<name>` and links `hwb_framework`.
2. Implement `hwb::IBenchmarkModule`: `name()`, `description()`, and
   `run(const Context&, ResultSet&)`. Inside `run`, report each measurement with
   `publish(results, Measurement{...})`.
3. Expose a factory, e.g. `std::unique_ptr<IBenchmarkModule> makeMyModule();`.
4. Add `add_subdirectory(src/<name>)` to the root `CMakeLists.txt`. Link the library in
   `app\CMakeLists.txt` and register it in `createModules()` in `app\main.cpp`.

### Adding a GPU backend
1. Create `src\gpu\<api>\` and implement `IGpuBackend::enumerate()` and `IGpuDevice`:
   `timeCopies()` plus the five staging methods used by the SSD → GPU pipeline.
2. In `src\gpu\CMakeLists.txt`, add it behind an option / `find_package` check, append
   it to `HWB_GPU_BACKEND_TARGETS` and define `HWB_HAS_<API>=1`.
3. Add it to `createGpuBackends()` and `compiledGpuBackends()` in
   `src\gpu\src\backend_registry.cpp`. The GPU and storage modules then pick it up automatically.

---

## 7. Troubleshooting

| Symptom | Cause / fix |
|---|---|
| `Vulkan SDK not found` / `CUDA Toolkit not found` in the CMake output | SDK not installed, or Visual Studio was open during the install: restart VS. Then **Project → Delete Cache and Reconfigure**. |
| A GPU is missing from the results | Its driver doesn't support that API (e.g. no CUDA on AMD/Intel), or the device is disabled. `--list` shows what Windows sees. |
| SSD theoretical is `n/a` | The drive isn't in `specs.json` and its PCIe link is hidden. Intel RST / VMD controllers hide the NVMe drive behind them. Add the drive to `specs.json`. |
| `link running below device max` | The GPU supports a wider/faster link than the slot provides. This is normal on laptops (e.g. a x16 chip wired as x4). If it shows Gen1 on a desktop, the GPU was idle; run again. |
| `not enough free space ... for a test file` | Free up space, lower `--storage-size`, or point `--storage-dir` at another volume. |
| Very different results between runs | Power saving, thermal throttling or background activity. See *For reliable numbers* above. |
| A file `hwbench_<pid>.tmp` remains in `%TEMP%` | The run was killed mid-test. The file is safe to delete. |
