#include "hwb/sysinfo/memory_info.h"

#include <windows.h>

#include <cstring>
#include <vector>

#include "hwb/core/strings.h"
#include "hwb/core/units.h"

namespace hwb {
namespace {

std::string memoryTypeName(unsigned code) {
    switch (code) {
        case 0x12: return "DDR";
        case 0x13: return "DDR2";
        case 0x18: return "DDR3";
        case 0x1A: return "DDR4";
        case 0x1B: return "LPDDR";
        case 0x1C: return "LPDDR2";
        case 0x1D: return "LPDDR3";
        case 0x1E: return "LPDDR4";
        case 0x20: return "HBM";
        case 0x21: return "HBM2";
        case 0x22: return "DDR5";
        case 0x23: return "LPDDR5";
        case 0x24: return "HBM3";
        default: return "RAM";
    }
}

// SMBIOS / JEP106 manufacturer ids commonly seen in type 17 records.
std::string memoryManufacturerName(const std::string& raw) {
    const std::string id = toLower(raw.substr(0, 4));
    if (id == "80ce" || id == "00ce") return "Samsung";
    if (id == "80ad" || id == "00ad") return "SK hynix";
    if (id == "802c" || id == "002c") return "Micron";
    if (id == "859b" || id == "009b") return "Crucial";
    if (id == "04cb") return "ADATA";
    if (id == "0198" || id == "8198") return "Kingston";
    if (id == "04cd") return "G.Skill";
    if (id == "029e") return "Corsair";
    return raw;
}

void parseType17(const BYTE* p, unsigned len, const std::vector<std::string>& strings, MemoryInfo& out) {
    auto u8 = [&](unsigned o) -> unsigned { return o < len ? p[o] : 0u; };
    auto u16 = [&](unsigned o) -> unsigned { return o + 1 < len ? static_cast<unsigned>(p[o] | (p[o + 1] << 8)) : 0u; };
    auto u32 = [&](unsigned o) -> std::uint32_t {
        if (o + 3 >= len) return 0;
        std::uint32_t v;
        std::memcpy(&v, p + o, 4);
        return v;
    };
    auto str = [&](unsigned o) -> std::string {
        const unsigned idx = u8(o);
        return (idx && idx <= strings.size()) ? trim(strings[idx - 1]) : std::string{};
    };

    const unsigned sizeField = u16(0x0C);
    if (sizeField == 0 || sizeField == 0xFFFF) return;  // empty slot / unknown

    MemoryModule m;
    if (sizeField == 0x7FFF)
        m.sizeBytes = static_cast<std::uint64_t>(u32(0x1C) & 0x7FFFFFFF) * MiB;
    else if (sizeField & 0x8000)
        m.sizeBytes = static_cast<std::uint64_t>(sizeField & 0x7FFF) * KiB;
    else
        m.sizeBytes = static_cast<std::uint64_t>(sizeField) * MiB;

    const unsigned width = u16(0x0A);
    m.dataWidthBits = (width == 0xFFFF) ? 0 : width;
    m.locator = str(0x10);
    m.typeName = memoryTypeName(u8(0x12));
    m.ratedMTs = u16(0x15);
    if (m.ratedMTs == 0xFFFF) m.ratedMTs = u32(0x54);
    m.configuredMTs = u16(0x20);
    if (m.configuredMTs == 0xFFFF) m.configuredMTs = u32(0x58);
    m.manufacturer = memoryManufacturerName(str(0x17));
    m.partNumber = str(0x1A);
    out.modules.push_back(std::move(m));
}

}  // namespace

MemoryInfo collectMemoryInfo() {
    MemoryInfo info;
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) info.totalPhysicalBytes = status.ullTotalPhys;

    constexpr DWORD kRsmb = 'RSMB';
    const UINT size = GetSystemFirmwareTable(kRsmb, 0, nullptr, 0);
    if (size < 8) return info;
    std::vector<BYTE> buffer(size);
    if (GetSystemFirmwareTable(kRsmb, 0, buffer.data(), size) != size) return info;

    // RawSMBIOSData header: 4 bytes of version info, DWORD length, then the table.
    DWORD tableLength = 0;
    std::memcpy(&tableLength, buffer.data() + 4, 4);
    const BYTE* p = buffer.data() + 8;
    const BYTE* end = p + (std::min<std::size_t>)(tableLength, size - 8);

    while (p + 4 <= end) {
        const unsigned type = p[0];
        const unsigned len = p[1];
        if (len < 4 || p + len > end) break;

        // Unformed section: NUL-terminated strings ending with a double NUL.
        std::vector<std::string> strings;
        const BYTE* q = p + len;
        if (q + 1 < end && q[0] == 0 && q[1] == 0) {
            q += 2;
        } else {
            while (q < end) {
                const char* s = reinterpret_cast<const char*>(q);
                const std::size_t n = strnlen(s, static_cast<std::size_t>(end - q));
                strings.emplace_back(s, n);
                q += n + 1;
                if (q < end && *q == 0) {
                    ++q;
                    break;
                }
            }
        }

        if (type == 17) parseType17(p, len, strings, info);
        if (type == 127) break;  // end-of-table
        p = q;
    }
    return info;
}

}  // namespace hwb
