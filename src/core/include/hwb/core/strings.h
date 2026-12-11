#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hwb {

std::string toUtf8(std::wstring_view text);
std::wstring toWide(std::string_view text);

std::string trim(std::string_view text);
std::string toLower(std::string_view text);
bool equalsIgnoreCase(std::string_view a, std::string_view b);
bool containsIgnoreCase(std::string_view haystack, std::string_view needle);
std::vector<std::string> split(std::string_view text, char separator);

// "1.50 GiB", "512 MiB", ...
std::string formatBytes(std::uint64_t bytes);

}  // namespace hwb
