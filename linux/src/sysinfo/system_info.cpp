#include "system_info.h"

#include "common/strings.h"

#include <cctype>
#include <sstream>
#include <sys/utsname.h>
#include <unistd.h>

namespace hwbl {

SystemInfo detectSystem() {
    SystemInfo s;
    char host[256] = {};
    if (::gethostname(host, sizeof(host) - 1) == 0) s.hostName = host;
    utsname u{};
    if (::uname(&u) == 0) s.kernel = u.release;
    std::istringstream os(readFile("/etc/os-release"));
    std::string line;
    while (std::getline(os, line)) {
        if (startsWith(line, "PRETTY_NAME=")) {
            s.osName = line.substr(12);
            if (s.osName.size() >= 2 && s.osName.front() == '"') s.osName = s.osName.substr(1, s.osName.size() - 2);
        }
    }
    // "NVRM version: NVIDIA UNIX x86_64 Kernel Module  390.157  Wed Oct 12 09:19:07 UTC 2022"
    const auto words = splitWhitespace(readLine("/proc/driver/nvidia/version"));
    bool afterModule = false;
    for (const auto& w : words) {
        if (w == "Module") afterModule = true;
        else if (afterModule && !w.empty() && std::isdigit(static_cast<unsigned char>(w[0]))) {
            s.nvidiaDriver = w;
            break;
        }
    }
    s.root = ::geteuid() == 0;
    s.cpu = detectCpu();
    s.memory = detectMemory();
    s.gpus = listDisplayDevices();
    s.disks = listDisks();
    return s;
}

}  // namespace hwbl
