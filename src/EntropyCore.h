#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace entropy {

struct ScanLevel {
    int number;
    std::string name;
    std::string description;
    bool recursive;
    std::uintmax_t max_full_read_bytes;
    std::uintmax_t sample_bytes;
    double entropy_threshold;
    unsigned int workers;
};

struct FileResult {
    std::filesystem::path path;
    std::uintmax_t size = 0;
    std::uintmax_t analyzed = 0;
    double entropy = 0.0;
    double chi_square = 0.0;
    double printable_ratio = 0.0;
    double zero_ratio = 0.0;
    double compression_score = 0.0;
    std::string classification;
    std::string confidence;
    std::string file_type;
    std::string error;
};

struct GpuInfo {
    bool available = false;
    std::string name = "No GPU detected";
    std::string backend = "CPU";
    std::uint64_t dedicated_memory = 0;
};

ScanLevel level_from_number(int level_number);
std::vector<FileResult> scan_folder(const std::filesystem::path& root, const ScanLevel& level);
GpuInfo detect_gpu();
std::string format_bytes(std::uintmax_t value);
std::string path_to_utf8(const std::filesystem::path& path);

} // namespace entropy
