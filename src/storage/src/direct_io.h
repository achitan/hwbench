#pragma once

// Unbuffered (FILE_FLAG_NO_BUFFERING), overlapped sequential file I/O helpers.
// Buffers must be sector aligned (VirtualAlloc'd memory is page aligned).

#include <windows.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "hwb/gpu/gpu_device.h"

namespace hwb::io {

struct IoError : std::runtime_error {
    IoError(const std::string& what, DWORD code) : std::runtime_error(what), code(code) {}
    DWORD code;
};

class FileHandle {
public:
    explicit FileHandle(HANDLE h = INVALID_HANDLE_VALUE) : h_(h) {}
    ~FileHandle();
    FileHandle(FileHandle&& other) noexcept : h_(other.h_) { other.h_ = INVALID_HANDLE_VALUE; }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;
    HANDLE get() const { return h_; }

private:
    HANDLE h_;
};

class AlignedBuffer {
public:
    explicit AlignedBuffer(std::size_t bytes);
    ~AlignedBuffer();
    AlignedBuffer(AlignedBuffer&& other) noexcept : p_(other.p_), n_(other.n_) { other.p_ = nullptr; }
    AlignedBuffer(const AlignedBuffer&) = delete;
    AlignedBuffer& operator=(const AlignedBuffer&) = delete;
    std::byte* data() const { return static_cast<std::byte*>(p_); }
    std::size_t size() const { return n_; }

private:
    void* p_ = nullptr;
    std::size_t n_ = 0;
};

FileHandle openUnbuffered(const std::wstring& path, bool forWrite, bool create);

// Fills the buffers with incompressible pseudo-random data.
void fillRandom(std::vector<AlignedBuffer>& buffers, std::uint64_t seed);

// One sequential pass over [0, fileBytes) with `buffers.size()` I/Os in flight. Returns seconds.
// For writes the time includes FlushFileBuffers.
double sequentialPass(HANDLE file, std::uint64_t fileBytes, std::uint64_t blockBytes,
                      const std::vector<AlignedBuffer>& buffers, bool write);

// Streams the file SSD -> RAM (staging) -> GPU. Reads go straight into the device's staging
// memory unless `bounce` is set, in which case they land in ordinary RAM and are memcpy'd.
// The device must already have staging created with (chunkBytes, slots). Returns seconds.
double streamToGpu(const std::wstring& path, std::uint64_t fileBytes, std::uint64_t chunkBytes, int slots,
                   IGpuDevice& device, bool bounce);

}  // namespace hwb::io
