#include "hwb/sysinfo/system_info.h"

#include <windows.h>

namespace hwb {

SystemInfo collectSystemInfo() {
    SystemInfo info;
    info.cpu = collectCpuInfo();
    info.memory = collectMemoryInfo();
    info.displayDevices = enumerateDisplayDevices();
    info.disks = enumerateDisks();

    wchar_t temp[MAX_PATH + 1] = {};
    const DWORD n = GetTempPathW(MAX_PATH + 1, temp);
    if (n > 0) info.tempDirectory.assign(temp, n);
    return info;
}

}  // namespace hwb
