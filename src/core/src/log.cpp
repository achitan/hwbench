#include "hwb/core/log.h"

#include <iostream>
#include <mutex>

namespace hwb {

void log(LogLevel level, std::string_view message) {
    static std::mutex mutex;
    std::lock_guard lock(mutex);
    switch (level) {
        case LogLevel::Info: std::cout << "  [info]  "; break;
        case LogLevel::Warn: std::cout << "  [warn]  "; break;
        case LogLevel::Error: std::cout << "  [error] "; break;
    }
    std::cout << message << std::endl;
}

}  // namespace hwb
