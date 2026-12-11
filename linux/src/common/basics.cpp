#include "basics.h"

#include <algorithm>
#include <iostream>
#include <numeric>
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>

namespace hwbl {

Stats summarize(std::vector<double> values, bool higherIsBetter) {
    Stats s;
    if (values.empty()) return s;
    std::sort(values.begin(), values.end());
    const std::size_t n = values.size();
    s.median = n % 2 ? values[n / 2] : (values[n / 2 - 1] + values[n / 2]) / 2.0;
    s.mean = std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(n);
    s.best = higherIsBetter ? values.back() : values.front();
    s.worst = higherIsBetter ? values.front() : values.back();
    return s;
}

void logInfo(const std::string& message) { std::cout << "  [info]  " << message << std::endl; }
void logWarn(const std::string& message) { std::cout << "  [warn]  " << message << std::endl; }

void Barrier::arriveAndWait() {
    std::unique_lock<std::mutex> lock(mutex_);
    const std::uint64_t gen = generation_;
    if (++waiting_ == count_) {
        waiting_ = 0;
        ++generation_;
        cv_.notify_all();
        return;
    }
    cv_.wait(lock, [&] { return gen != generation_; });
}

bool pinCurrentThread(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return pthread_setaffinity_np(pthread_self(), sizeof(set), &set) == 0;
}

PageBuffer::PageBuffer(std::size_t bytes, bool hugePages) {
    if (bytes == 0) return;
    // 2 MiB alignment of the length lets THP back the whole range.
    const std::size_t length = hugePages ? alignUp(bytes, 2 * MiB) : alignUp(bytes, 4 * KiB);
    void* p = ::mmap(nullptr, length, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return;
#ifdef MADV_HUGEPAGE
    if (hugePages) ::madvise(p, length, MADV_HUGEPAGE);
#endif
    data_ = p;
    size_ = length;
}

PageBuffer::~PageBuffer() {
    if (data_) ::munmap(data_, size_);
}

PageBuffer::PageBuffer(PageBuffer&& o) noexcept : data_(o.data_), size_(o.size_) {
    o.data_ = nullptr;
    o.size_ = 0;
}

PageBuffer& PageBuffer::operator=(PageBuffer&& o) noexcept {
    if (this != &o) {
        if (data_) ::munmap(data_, size_);
        data_ = o.data_;
        size_ = o.size_;
        o.data_ = nullptr;
        o.size_ = 0;
    }
    return *this;
}

}  // namespace hwbl
