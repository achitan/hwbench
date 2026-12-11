#pragma once

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <streambuf>

namespace hwb {

// While alive, everything written to std::cout also goes to a report file.
class ReportFile {
public:
    // `dir` is created if needed; the file is named <COMPUTERNAME>_<YYYY-MM-DD>_<HHMMSS>.txt.
    // Throws std::runtime_error if the file cannot be created.
    explicit ReportFile(const std::filesystem::path& dir);
    ~ReportFile();
    ReportFile(const ReportFile&) = delete;
    ReportFile& operator=(const ReportFile&) = delete;

    const std::filesystem::path& path() const { return path_; }

private:
    class TeeBuf : public std::streambuf {
    public:
        TeeBuf(std::streambuf* a, std::streambuf* b) : a_(a), b_(b) {}

    protected:
        int overflow(int c) override;
        std::streamsize xsputn(const char* s, std::streamsize n) override;
        int sync() override;

    private:
        std::streambuf* a_;
        std::streambuf* b_;
    };

    std::filesystem::path path_;
    std::ofstream file_;
    std::streambuf* original_ = nullptr;
    std::unique_ptr<TeeBuf> tee_;
};

}  // namespace hwb
