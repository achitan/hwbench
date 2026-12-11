<#
.SYNOPSIS
    Builds hwbench (x64 Release) and packages the portable USB kit.

.DESCRIPTION
    Produces dist\hwbench-kit\ (copy that folder to a USB drive) and dist\hwbench-kit.zip.
    The kit needs nothing installed on the target PC besides Windows 10/11 x64 and its
    graphics drivers. The script verifies that hwbench.exe imports only DLLs that ship
    with Windows; it fails if anything else (e.g. a Visual C++ runtime DLL) sneaks in.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tools\make-kit.ps1
#>
param(
    [string]$OutDir = (Join-Path $PSScriptRoot "..\dist"),
    [switch]$NoZip
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$preset = "x64-release"

# ---- Toolchain -------------------------------------------------------------------
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    if (-not (Test-Path $vswhere)) { throw "Visual Studio not found (vswhere.exe missing)." }
    $vs = & $vswhere -latest -prerelease -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw "Visual Studio with the 'Desktop development with C++' workload not found." }
    $env:PATH = "$(Split-Path $vswhere);$env:PATH"   # the dev shell itself calls vswhere
    & "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
    # Prefer the CMake/Ninja bundled with this Visual Studio (they know its toolset).
    $vsCMake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
    if (Test-Path "$vsCMake\CMake\bin") { $env:PATH = "$vsCMake\CMake\bin;$vsCMake\Ninja;$env:PATH" }
}
# An SDK installed while this shell was open is only in the machine environment.
if (-not $env:VULKAN_SDK) { $env:VULKAN_SDK = [Environment]::GetEnvironmentVariable("VULKAN_SDK", "Machine") }

# ---- Build -------------------------------------------------------------------------
Push-Location $root
try {
    cmake --preset $preset
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed." }
    cmake --build --preset $preset
    if ($LASTEXITCODE -ne 0) { throw "Build failed." }
} finally {
    Pop-Location
}
$bin = Join-Path $root "out\build\$preset\app"
$exe = Join-Path $bin "hwbench.exe"

# ---- Verify the exe is self-contained ------------------------------------------------
# Only DLLs that are part of every Windows 10/11 x64 installation are allowed.
$allowed = @("KERNEL32.dll", "USER32.dll", "ADVAPI32.dll", "SETUPAPI.dll", "CFGMGR32.dll",
             "d3d12.dll", "dxgi.dll", "ole32.dll", "SHELL32.dll", "pdh.dll")
$imports = dumpbin /nologo /dependents $exe | Where-Object { $_ -match '^\s+\S+\.dll\s*$' } | ForEach-Object { $_.Trim() }
# api-ms-win-core-* are API sets resolved by the Windows loader (Windows 8+), not files to ship.
$unexpected = $imports | Where-Object { ($allowed -notcontains $_) -and ($_ -notmatch '^api-ms-win-core-') }
Write-Host "hwbench.exe imports: $($imports -join ', ')"
if ($unexpected) { throw "hwbench.exe depends on non-system DLLs: $($unexpected -join ', ')" }

# Which GPU APIs were compiled in (Vulkan needs the Vulkan SDK on the build machine).
$apis = (& $exe --list | Select-String -Pattern '^GPU APIs\s+(.*)$').Matches.Groups[1].Value
Write-Host "GPU APIs in this build: $apis"
if ($apis -notmatch 'Vulkan') { Write-Warning "Vulkan backend not included: install the Vulkan SDK and rebuild." }

# ---- Assemble the kit ----------------------------------------------------------------
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$kit = Join-Path $OutDir "hwbench-kit"
if (Test-Path $kit) { Remove-Item -Recurse -Force $kit }
New-Item -ItemType Directory -Force "$kit\results" | Out-Null

Copy-Item $exe, (Join-Path $bin "specs.json") $kit
Copy-Item (Join-Path $root "kit\run-hwbench.cmd"), (Join-Path $root "kit\README.txt") $kit

$commit = (git -C $root rev-parse --short HEAD 2>$null)
$dirty = if (git -C $root status --porcelain 2>$null) { " (with uncommitted changes)" } else { "" }
@(
    "hwbench portable kit"
    "built:      $(Get-Date -Format 'yyyy-MM-dd HH:mm')"
    "commit:     $(if ($commit) { $commit } else { 'unknown' })$dirty"
    "GPU APIs:   $apis"
) | Set-Content -Encoding UTF8 (Join-Path $kit "VERSION.txt")

if (-not $NoZip) {
    $zip = Join-Path $OutDir "hwbench-kit.zip"
    if (Test-Path $zip) { Remove-Item -Force $zip }
    Compress-Archive -Path "$kit\*" -DestinationPath $zip
    Write-Host "Zip: $zip"
}
Write-Host "Kit: $kit  (copy this folder to the USB drive)"
