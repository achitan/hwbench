#include "report_file.h"

#include <windows.h>

#include <format>
#include <memory>
#include <stdexcept>

#include "hwb/core/strings.h"

namespace hwb {

int ReportFile::TeeBuf::overflow(int c) {
    if (c == traits_type::eof()) return traits_type::not_eof(c);
    const auto ch = traits_type::to_char_type(c);
    const bool okA = a_->sputc(ch) != traits_type::eof();
    const bool okB = b_->sputc(ch) != traits_type::eof();
    return (okA && okB) ? c : traits_type::eof();
}

std::streamsize ReportFile::TeeBuf::xsputn(const char* s, std::streamsize n) {
    const std::streamsize written = a_->sputn(s, n);
    b_->sputn(s, n);
    return written;
}

int ReportFile::TeeBuf::sync() {
    const int ra = a_->pubsync();
    const int rb = b_->pubsync();
    return (ra == 0 && rb == 0) ? 0 : -1;
}

ReportFile::ReportFile(const std::filesystem::path& dir) {
    std::filesystem::create_directories(dir);

    wchar_t computer[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
    std::string host = GetComputerNameW(computer, &size) ? toUtf8(computer) : "unknown";
    SYSTEMTIME t{};
    GetLocalTime(&t);
    path_ = dir / std::format("{}_{:04}-{:02}-{:02}_{:02}{:02}{:02}.txt", host, t.wYear, t.wMonth, t.wDay, t.wHour,
                              t.wMinute, t.wSecond);

    file_.open(path_, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!file_) throw std::runtime_error("cannot create report file " + path_.string());
    file_ << "\xEF\xBB\xBF";  // UTF-8 BOM so Notepad shows device names correctly

    original_ = std::cout.rdbuf();
    tee_ = std::make_unique<TeeBuf>(original_, file_.rdbuf());
    std::cout.rdbuf(tee_.get());
}

ReportFile::~ReportFile() {
    std::cout.flush();
    std::cout.rdbuf(original_);
}

}  // namespace hwb
