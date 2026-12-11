#pragma once

#include <cstddef>
#include <cstdint>

namespace hwb::mem {

// All pointers must be 64-byte aligned and sizes multiples of 256 bytes.
// Write/copy use non-temporal (streaming) stores so the measured traffic really reaches DRAM.

std::uint64_t readAvx2(const void* src, std::size_t bytes);
void writeAvx2(void* dst, std::size_t bytes);
void copyAvx2(void* dst, const void* src, std::size_t bytes);

std::uint64_t readSse2(const void* src, std::size_t bytes);
void writeSse2(void* dst, std::size_t bytes);
void copySse2(void* dst, const void* src, std::size_t bytes);

}  // namespace hwb::mem
