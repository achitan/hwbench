#pragma once

#include <cstdint>

namespace hwb {

inline constexpr std::uint64_t KiB = 1024ull;
inline constexpr std::uint64_t MiB = 1024ull * KiB;
inline constexpr std::uint64_t GiB = 1024ull * MiB;

// Throughput in decimal gigabytes per second (1 GB/s = 1e9 bytes/s), which is
// what hardware vendors use for published bandwidth figures.
inline double toGBps(double bytes, double seconds) {
    return seconds > 0.0 ? bytes / seconds / 1e9 : 0.0;
}

inline constexpr std::uint64_t alignDown(std::uint64_t value, std::uint64_t alignment) {
    return value - (value % alignment);
}

inline constexpr std::uint64_t alignUp(std::uint64_t value, std::uint64_t alignment) {
    return alignDown(value + alignment - 1, alignment);
}

}  // namespace hwb
