#pragma once
// Units, timing, statistics and logging shared by every module.

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace hwbl {

constexpr std::size_t KiB = 1024;
constexpr std::size_t MiB = 1024 * KiB;
constexpr std::size_t GiB = 1024 * MiB;

// Decimal GB/s (10^9 bytes per second), the unit vendors publish.
inline double toGBps(double bytes, double seconds) { return seconds > 0 ? bytes / seconds / 1e9 : 0.0; }

constexpr std::size_t alignDown(std::size_t v, std::size_t a) { return v / a * a; }
constexpr std::size_t alignUp(std::size_t v, std::size_t a) { return (v + a - 1) / a * a; }

inline double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

struct Stats {
    double best = 0;    // highest value, or lowest when lower is better
    double median = 0;
    double mean = 0;
    double worst = 0;
};

Stats summarize(std::vector<double> values, bool higherIsBetter = true);

void logInfo(const std::string& message);
void logWarn(const std::string& message);

// Reusable thread barrier (std::barrier is C++20).
class Barrier {
public:
    explicit Barrier(int count) : count_(count) {}
    void arriveAndWait();

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    int count_;
    int waiting_ = 0;
    std::uint64_t generation_ = 0;
};

// Pins the calling thread to one logical CPU. Returns false if not allowed.
bool pinCurrentThread(int cpu);

// Page-aligned anonymous memory, optionally backed by transparent huge pages.
// Pages are not touched: the first thread that writes them owns them (NUMA first-touch).
class PageBuffer {
public:
    PageBuffer() = default;
    PageBuffer(std::size_t bytes, bool hugePages);
    ~PageBuffer();
    PageBuffer(PageBuffer&& o) noexcept;
    PageBuffer& operator=(PageBuffer&& o) noexcept;
    PageBuffer(const PageBuffer&) = delete;
    PageBuffer& operator=(const PageBuffer&) = delete;

    void* data() const { return data_; }
    std::size_t size() const { return size_; }
    explicit operator bool() const { return data_ != nullptr; }

private:
    void* data_ = nullptr;
    std::size_t size_ = 0;
};

}  // namespace hwbl
