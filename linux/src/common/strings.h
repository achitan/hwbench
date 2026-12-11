#pragma once
// Small string and file helpers (C++17: no std::format).

#include <cstdint>
#include <string>
#include <vector>

namespace hwbl {

// printf-style formatting into a std::string.
std::string strf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

std::string trim(const std::string& s);
std::string toLower(std::string s);
bool startsWith(const std::string& s, const std::string& prefix);
bool containsNoCase(const std::string& haystack, const std::string& needle);
std::vector<std::string> split(const std::string& s, char sep);
std::vector<std::string> splitWhitespace(const std::string& s);

std::string padRight(const std::string& s, std::size_t width);
std::string padLeft(const std::string& s, std::size_t width);

// "1.5 GiB", "512 MiB", "4 KiB"
std::string formatBytes(double bytes);

// Parses Linux cpu-list syntax: "0-3,8,10-11".
std::vector<int> parseCpuList(const std::string& list);

// Whole file, or "" when it cannot be read.
std::string readFile(const std::string& path);
// First line of a file, trimmed ("" when unreadable). Typical for /sys attributes.
std::string readLine(const std::string& path);
bool readInt(const std::string& path, long long& value);
bool fileExists(const std::string& path);
// Target of a symlink resolved to an absolute path ("" on failure).
std::string realPath(const std::string& path);
// Last path component.
std::string baseName(const std::string& path);
// Entries of a directory (no "." / ".."), sorted.
std::vector<std::string> listDir(const std::string& path);

}  // namespace hwbl
