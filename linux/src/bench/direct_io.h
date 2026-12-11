#pragma once
// Unbuffered (O_DIRECT) file I/O with several requests in flight, through the
// kernel's native AIO syscalls (no libaio needed). Falls back to synchronous
// pread/pwrite where native AIO is unavailable.

#include <cstddef>
#include <cstdint>
#include <string>
#include <sys/types.h>
#include <vector>

namespace hwbl {

class AioQueue {
public:
    explicit AioQueue(unsigned depth);
    ~AioQueue();
    AioQueue(const AioQueue&) = delete;
    AioQueue& operator=(const AioQueue&) = delete;

    bool native() const { return ctx_ != 0; }

    struct Completion {
        std::uint64_t tag;
        long result;  // bytes transferred, or -errno
    };

    bool submit(int fd, bool write, void* buffer, std::size_t bytes, off_t offset, std::uint64_t tag);
    // Blocks until at least one request has finished.
    std::vector<Completion> reap();

private:
    unsigned long ctx_ = 0;  // aio_context_t
    std::vector<Completion> ready_;  // synchronous fallback
};

struct SequentialResult {
    double seconds = 0;
    std::string error;
};

// Reads or writes the first `bytes` of the file in `block`-sized requests,
// keeping `depth` in flight. Buffers: `depth` blocks starting at `buffers`.
SequentialResult sequentialPass(int fd, bool write, std::size_t bytes, std::size_t block, unsigned depth, void* buffers);

struct RandomResult {
    double iops = 0;
    double meanLatencyUs = 0;
    std::string error;
};

// Random 4 KiB reads over the first `bytes` of the file for `seconds`.
RandomResult randomReads(int fd, std::size_t bytes, unsigned depth, double seconds, void* buffers);

}  // namespace hwbl
