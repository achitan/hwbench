#include "direct_io.h"

#include "common/basics.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <linux/aio_abi.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace hwbl {

AioQueue::AioQueue(unsigned depth) {
    aio_context_t ctx = 0;
    if (::syscall(SYS_io_setup, depth, &ctx) == 0) ctx_ = ctx;
}

AioQueue::~AioQueue() {
    if (ctx_) ::syscall(SYS_io_destroy, static_cast<aio_context_t>(ctx_));
}

bool AioQueue::submit(int fd, bool write, void* buffer, std::size_t bytes, off_t offset, std::uint64_t tag) {
    if (!ctx_) {
        const ssize_t n = write ? ::pwrite(fd, buffer, bytes, offset) : ::pread(fd, buffer, bytes, offset);
        ready_.push_back({tag, n < 0 ? -static_cast<long>(errno) : static_cast<long>(n)});
        return true;
    }
    iocb cb;
    std::memset(&cb, 0, sizeof(cb));
    cb.aio_data = tag;
    cb.aio_lio_opcode = write ? IOCB_CMD_PWRITE : IOCB_CMD_PREAD;
    cb.aio_fildes = static_cast<std::uint32_t>(fd);
    cb.aio_buf = reinterpret_cast<std::uint64_t>(buffer);
    cb.aio_nbytes = bytes;
    cb.aio_offset = offset;
    iocb* list[1] = {&cb};
    // The kernel copies the iocb during io_submit, so a stack copy is fine.
    for (;;) {
        const long r = ::syscall(SYS_io_submit, static_cast<aio_context_t>(ctx_), 1L, list);
        if (r == 1) return true;
        if (r < 0 && errno == EAGAIN) {
            ::usleep(50);
            continue;
        }
        return false;
    }
}

std::vector<AioQueue::Completion> AioQueue::reap() {
    std::vector<Completion> out;
    if (!ctx_) {
        out.swap(ready_);
        return out;
    }
    io_event events[64];
    long n;
    do {
        n = ::syscall(SYS_io_getevents, static_cast<aio_context_t>(ctx_), 1L, 64L, events, nullptr);
    } while (n < 0 && errno == EINTR);
    for (long i = 0; i < n; ++i) out.push_back({events[i].data, static_cast<long>(events[i].res)});
    return out;
}

SequentialResult sequentialPass(int fd, bool write, std::size_t bytes, std::size_t block, unsigned depth, void* buffers) {
    SequentialResult result;
    AioQueue queue(depth);
    std::vector<unsigned> freeSlots;
    for (unsigned i = 0; i < depth; ++i) freeSlots.push_back(depth - 1 - i);
    std::size_t next = 0, done = 0;
    unsigned inFlight = 0;
    const double t0 = nowSeconds();
    while (done < bytes) {
        while (inFlight < depth && next < bytes) {
            const unsigned slot = freeSlots.back();
            freeSlots.pop_back();
            const std::size_t len = std::min(block, bytes - next);
            if (!queue.submit(fd, write, static_cast<char*>(buffers) + slot * block, len, static_cast<off_t>(next),
                              (static_cast<std::uint64_t>(slot) << 32) | len)) {
                result.error = std::string("io_submit: ") + std::strerror(errno);
                return result;
            }
            next += len;
            ++inFlight;
        }
        for (const auto& c : queue.reap()) {
            const long expected = static_cast<long>(c.tag & 0xFFFFFFFFu);
            if (c.result != expected) {
                result.error = c.result < 0 ? std::strerror(static_cast<int>(-c.result)) : "short transfer";
                return result;
            }
            freeSlots.push_back(static_cast<unsigned>(c.tag >> 32));
            done += static_cast<std::size_t>(expected);
            --inFlight;
        }
    }
    if (write) ::fdatasync(fd);
    result.seconds = nowSeconds() - t0;
    return result;
}

RandomResult randomReads(int fd, std::size_t bytes, unsigned depth, double seconds, void* buffers) {
    RandomResult result;
    constexpr std::size_t kBlock = 4096;
    const std::uint64_t blocks = bytes / kBlock;
    if (blocks == 0) {
        result.error = "file too small";
        return result;
    }
    AioQueue queue(depth);
    std::uint64_t rng = 0x2545F4914F6CDD1Dull;
    auto nextOffset = [&] {
        rng ^= rng << 13;
        rng ^= rng >> 7;
        rng ^= rng << 17;
        return static_cast<off_t>((rng % blocks) * kBlock);
    };
    std::vector<double> issued(depth);
    double latencySum = 0;
    std::uint64_t completed = 0;
    const double start = nowSeconds(), stop = start + seconds;
    unsigned inFlight = 0;
    auto issue = [&](unsigned slot) {
        issued[slot] = nowSeconds();
        if (!queue.submit(fd, false, static_cast<char*>(buffers) + slot * kBlock, kBlock, nextOffset(), slot)) return false;
        ++inFlight;
        return true;
    };
    for (unsigned s = 0; s < depth; ++s)
        if (!issue(s)) {
            result.error = std::string("io_submit: ") + std::strerror(errno);
            return result;
        }
    double end = start;
    while (inFlight > 0) {
        for (const auto& c : queue.reap()) {
            --inFlight;
            const double now = nowSeconds();
            if (c.result != static_cast<long>(kBlock)) {
                result.error = c.result < 0 ? std::strerror(static_cast<int>(-c.result)) : "short read";
                continue;
            }
            const auto slot = static_cast<unsigned>(c.tag);
            latencySum += now - issued[slot];
            ++completed;
            end = now;
            if (now < stop && result.error.empty()) issue(slot);
        }
    }
    if (completed && result.error.empty()) {
        result.iops = static_cast<double>(completed) / (end - start);
        result.meanLatencyUs = latencySum / static_cast<double>(completed) * 1e6;
    }
    return result;
}

}  // namespace hwbl
