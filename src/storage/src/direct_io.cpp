#include "direct_io.h"

#include <cstring>
#include <format>

#include "hwb/core/timer.h"

namespace hwb::io {
namespace {

[[noreturn]] void throwLastError(const std::string& what) {
    const DWORD code = GetLastError();
    throw IoError(std::format("{} failed (Win32 error {})", what, code), code);
}

struct Events {
    std::vector<HANDLE> handles;
    explicit Events(std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) {
            HANDLE e = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!e) throwLastError("CreateEvent");
            handles.push_back(e);
        }
    }
    ~Events() {
        for (HANDLE e : handles) CloseHandle(e);
    }
};

void issue(HANDLE file, OVERLAPPED& ov, HANDLE event, std::uint64_t offset, void* buffer, DWORD bytes, bool write) {
    ov = {};
    ov.hEvent = event;
    ov.Offset = static_cast<DWORD>(offset);
    ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
    const BOOL ok = write ? WriteFile(file, buffer, bytes, nullptr, &ov) : ReadFile(file, buffer, bytes, nullptr, &ov);
    if (!ok && GetLastError() != ERROR_IO_PENDING) throwLastError(write ? "WriteFile" : "ReadFile");
}

DWORD complete(HANDLE file, OVERLAPPED& ov) {
    DWORD transferred = 0;
    if (!GetOverlappedResult(file, &ov, &transferred, TRUE)) throwLastError("GetOverlappedResult");
    return transferred;
}

// Cancels and drains outstanding I/O so OVERLAPPED structures are not released while in use.
void drain(HANDLE file, std::vector<OVERLAPPED>& ovs, const std::vector<bool>& inFlight) {
    CancelIoEx(file, nullptr);
    DWORD ignored = 0;
    for (std::size_t i = 0; i < ovs.size(); ++i)
        if (inFlight[i]) GetOverlappedResult(file, &ovs[i], &ignored, TRUE);
}

}  // namespace

FileHandle::~FileHandle() {
    if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
}

AlignedBuffer::AlignedBuffer(std::size_t bytes) : n_(bytes) {
    p_ = VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!p_) throwLastError("VirtualAlloc");
}

AlignedBuffer::~AlignedBuffer() {
    if (p_) VirtualFree(p_, 0, MEM_RELEASE);
}

FileHandle openUnbuffered(const std::wstring& path, bool forWrite, bool create) {
    const DWORD access = forWrite ? (GENERIC_READ | GENERIC_WRITE) : GENERIC_READ;
    const DWORD flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED |
                        (forWrite ? FILE_FLAG_WRITE_THROUGH : FILE_FLAG_SEQUENTIAL_SCAN);
    HANDLE h = CreateFileW(path.c_str(), access, FILE_SHARE_READ, nullptr, create ? CREATE_ALWAYS : OPEN_EXISTING,
                           flags, nullptr);
    if (h == INVALID_HANDLE_VALUE) throwLastError("CreateFile");
    return FileHandle(h);
}

void fillRandom(std::vector<AlignedBuffer>& buffers, std::uint64_t seed) {
    std::uint64_t x = seed | 1;
    for (auto& b : buffers) {
        auto* p = reinterpret_cast<std::uint64_t*>(b.data());
        for (std::size_t i = 0; i < b.size() / sizeof(std::uint64_t); ++i) {
            x ^= x << 13;
            x ^= x >> 7;
            x ^= x << 17;
            p[i] = x;
        }
    }
}

double sequentialPass(HANDLE file, std::uint64_t fileBytes, std::uint64_t blockBytes,
                      const std::vector<AlignedBuffer>& buffers, bool write) {
    const std::size_t depth = buffers.size();
    Events events(depth);
    std::vector<OVERLAPPED> ovs(depth);
    std::vector<bool> inFlight(depth, false);
    std::uint64_t nextOffset = 0;
    std::size_t pending = 0;

    try {
        Stopwatch sw;
        for (std::size_t s = 0; s < depth && nextOffset < fileBytes; ++s, nextOffset += blockBytes, ++pending) {
            issue(file, ovs[s], events.handles[s], nextOffset, buffers[s].data(), static_cast<DWORD>(blockBytes), write);
            inFlight[s] = true;
        }
        // Completions are consumed in issue order (ring), which matches sequential I/O.
        for (std::size_t s = 0; pending > 0; s = (s + 1) % depth) {
            complete(file, ovs[s]);
            inFlight[s] = false;
            --pending;
            if (nextOffset < fileBytes) {
                issue(file, ovs[s], events.handles[s], nextOffset, buffers[s].data(), static_cast<DWORD>(blockBytes),
                      write);
                inFlight[s] = true;
                nextOffset += blockBytes;
                ++pending;
            }
        }
        if (write && !FlushFileBuffers(file)) throwLastError("FlushFileBuffers");
        return sw.seconds();
    } catch (...) {
        drain(file, ovs, inFlight);
        throw;
    }
}

double streamToGpu(const std::wstring& path, std::uint64_t fileBytes, std::uint64_t chunkBytes, int slots,
                   IGpuDevice& device, bool bounce) {
    FileHandle file = openUnbuffered(path, false, false);
    const std::size_t n = static_cast<std::size_t>(slots);
    Events events(n);
    std::vector<OVERLAPPED> ovs(n);
    std::vector<bool> inFlight(n, false);
    std::vector<AlignedBuffer> bounceBuffers;
    if (bounce)
        for (std::size_t i = 0; i < n; ++i) bounceBuffers.emplace_back(chunkBytes);

    auto target = [&](std::size_t slot) -> void* {
        return bounce ? static_cast<void*>(bounceBuffers[slot].data())
                      : static_cast<void*>(device.stagingPointer(static_cast<int>(slot)));
    };
    const std::uint64_t chunks = fileBytes / chunkBytes;
    auto readChunk = [&](std::uint64_t c) {
        const std::size_t slot = static_cast<std::size_t>(c % n);
        issue(file.get(), ovs[slot], events.handles[slot], c * chunkBytes, target(slot),
              static_cast<DWORD>(chunkBytes), false);
        inFlight[slot] = true;
    };

    try {
        Stopwatch sw;
        std::uint64_t nextRead = 0;
        for (; nextRead < chunks && nextRead < n; ++nextRead) readChunk(nextRead);

        for (std::uint64_t c = 0; c < chunks; ++c) {
            const std::size_t slot = static_cast<std::size_t>(c % n);
            const DWORD got = complete(file.get(), ovs[slot]);
            inFlight[slot] = false;
            if (bounce) std::memcpy(device.stagingPointer(static_cast<int>(slot)), bounceBuffers[slot].data(), got);
            device.submitUpload(static_cast<int>(slot), got);

            // Refill the slot that held chunk (nextRead - slots) once its upload has finished.
            if (nextRead < chunks) {
                device.waitUpload(static_cast<int>(nextRead % n));
                readChunk(nextRead++);
            }
        }
        for (int s = 0; s < slots; ++s) device.waitUpload(s);
        return sw.seconds();
    } catch (...) {
        drain(file.get(), ovs, inFlight);
        throw;
    }
}

}  // namespace hwb::io
