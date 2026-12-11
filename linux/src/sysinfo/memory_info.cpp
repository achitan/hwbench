#include "memory_info.h"

#include "common/strings.h"

#include <cstdlib>
#include <cstring>
#include <sstream>

namespace hwbl {

namespace {

std::uint16_t u16(const unsigned char* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t u32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::string memoryTypeName(unsigned code) {
    switch (code) {
        case 0x0F: return "SDRAM";
        case 0x12: return "DDR";
        case 0x13: return "DDR2";
        case 0x14: return "DDR2 FB-DIMM";
        case 0x18: return "DDR3";
        case 0x1A: return "DDR4";
        case 0x1B: return "LPDDR";
        case 0x1C: return "LPDDR2";
        case 0x1D: return "LPDDR3";
        case 0x1E: return "LPDDR4";
        case 0x22: return "DDR5";
        case 0x23: return "LPDDR5";
        default: return "RAM";
    }
}

// Many BIOSes store the JEDEC ID instead of a name.
std::string manufacturerName(const std::string& raw) {
    static const struct {
        const char* id;
        const char* name;
    } known[] = {
        {"80CE", "Samsung"}, {"CE00", "Samsung"}, {"80AD", "SK hynix"}, {"AD00", "Hynix"},
        {"802C", "Micron"},  {"2C00", "Micron"},  {"0198", "Kingston"}, {"9801", "Kingston"},
        {"859B", "Crucial"}, {"9B85", "Crucial"}, {"04CB", "A-DATA"},   {"CB04", "A-DATA"},
        {"04CD", "G.Skill"}, {"CD04", "G.Skill"}, {"029E", "Corsair"},  {"9E02", "Corsair"},
        {"0443", "Ramaxel"}, {"4304", "Ramaxel"}, {"02FE", "Elpida"},   {"FE02", "Elpida"},
        {"8551", "Qimonda"}, {"5185", "Qimonda"}, {"0194", "Smart Modular"}, {"0783", "Transcend"},
    };
    const std::string up = trim(raw);
    for (const auto& k : known)
        if (startsWith(up, k.id)) return k.name;
    return up;
}

std::vector<std::string> smbiosStrings(const unsigned char* p, std::size_t length, const unsigned char* end) {
    std::vector<std::string> out;
    const unsigned char* s = p + length;
    while (s < end && *s) {
        const char* str = reinterpret_cast<const char*>(s);
        const std::size_t n = strnlen(str, static_cast<std::size_t>(end - s));
        out.emplace_back(str, n);
        s += n + 1;
    }
    return out;
}

void parseSmbios(const std::string& table, MemoryInfo& info) {
    const auto* p = reinterpret_cast<const unsigned char*>(table.data());
    const unsigned char* end = p + table.size();
    while (p + 4 <= end) {
        const unsigned type = p[0];
        const std::size_t length = p[1];
        if (length < 4 || p + length > end) break;
        // Structure ends after the string set's double NUL.
        const unsigned char* next = p + length;
        while (next + 1 < end && !(next[0] == 0 && next[1] == 0)) ++next;
        next += 2;

        if (type == 127) break;
        if (type == 17 && length >= 0x15) {
            const auto strings = smbiosStrings(p, length, end);
            auto str = [&](std::size_t offset) -> std::string {
                if (offset >= length) return {};
                const unsigned idx = p[offset];
                return idx && idx <= strings.size() ? trim(strings[idx - 1]) : std::string();
            };
            const std::uint16_t size = u16(p + 0x0C);
            if (size != 0 && size != 0xFFFF) {
                MemoryModule m;
                if (size == 0x7FFF && length >= 0x20)
                    m.sizeBytes = static_cast<std::uint64_t>(u32(p + 0x1C) & 0x7FFFFFFF) << 20;
                else if (size & 0x8000)
                    m.sizeBytes = static_cast<std::uint64_t>(size & 0x7FFF) << 10;
                else
                    m.sizeBytes = static_cast<std::uint64_t>(size) << 20;
                const std::uint16_t width = u16(p + 0x0A);
                m.dataWidthBits = width == 0xFFFF ? 0 : width;
                m.locator = str(0x10);
                m.typeName = memoryTypeName(p[0x12]);
                if (length >= 0x17) {
                    m.ratedMTs = u16(p + 0x15);
                    if (m.ratedMTs == 0xFFFF && length >= 0x58) m.ratedMTs = u32(p + 0x54);
                }
                m.manufacturer = manufacturerName(str(0x17));
                m.partNumber = str(0x1A);
                if (length >= 0x22) {
                    m.configuredMTs = u16(p + 0x20);
                    if (m.configuredMTs == 0xFFFF && length >= 0x5C) m.configuredMTs = u32(p + 0x58);
                }
                if (m.ratedMTs == 0xFFFF) m.ratedMTs = 0;
                if (m.configuredMTs == 0xFFFF) m.configuredMTs = 0;
                info.modules.push_back(m);
            }
        }
        p = next;
    }
}

}  // namespace

MemoryInfo detectMemory() {
    MemoryInfo info;
    std::istringstream in(readFile("/proc/meminfo"));
    std::string line;
    while (std::getline(in, line)) {
        if (startsWith(line, "MemTotal:")) {
            const auto words = splitWhitespace(line);
            if (words.size() >= 2) info.totalBytes = std::stoull(words[1]) * 1024;
        }
    }

    // HWBENCH_DMI_TABLE=<file> parses a saved SMBIOS table instead (debugging).
    const char* dump = std::getenv("HWBENCH_DMI_TABLE");
    const std::string table = readFile(dump ? dump : "/sys/firmware/dmi/tables/DMI");
    if (!table.empty()) {
        info.smbiosReadable = true;
        parseSmbios(table, info);
    }

    const std::string thp = readLine("/sys/kernel/mm/transparent_hugepage/enabled");
    const auto open = thp.find('['), close = thp.find(']');
    if (open != std::string::npos && close != std::string::npos && close > open)
        info.transparentHugePages = thp.substr(open + 1, close - open - 1);
    return info;
}

}  // namespace hwbl
