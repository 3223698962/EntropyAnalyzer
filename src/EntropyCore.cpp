#include "EntropyCore.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <wrl/client.h>
#include <dxgi1_6.h>
#pragma comment(lib, "dxgi.lib")
#endif

namespace fs = std::filesystem;

namespace entropy {

std::string path_to_utf8(const fs::path& path) {
#ifdef _WIN32
    const auto wide = path.wstring();
    if (wide.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return path.string();
    }
    std::string result(static_cast<std::size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, result.data(), size, nullptr, nullptr);
    return result;
#else
    return path.string();
#endif
}

ScanLevel level_from_number(int level_number) {
    if (level_number == 1) {
        return {1, "Level 1 - Fast", "Top-level only; samples up to 1 MiB per file.", false,
            1ull * 1024 * 1024, 1ull * 1024 * 1024, 7.80, 2};
    }
    if (level_number == 2) {
        return {2, "Level 2 - Balanced", "Recursive; samples up to 8 MiB per file.", true,
            8ull * 1024 * 1024, 8ull * 1024 * 1024, 7.70, 4};
    }
    return {3, "Level 3 - Deep", "Recursive; full read to 256 MiB, sampled above that.", true,
        256ull * 1024 * 1024, 32ull * 1024 * 1024, 7.60, 0};
}

static std::string lower_ascii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

static bool is_hidden_or_system(const fs::path& path) {
    const std::string name = path.filename().string();
    return name.empty() || name[0] == '.' || name == "__pycache__" || name == "node_modules" ||
        name == ".venv" || name == "venv" || name == "build" || name == "dist" || name == ".vs";
}

static bool contains(const std::vector<std::string>& values, const std::string& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

static std::string file_type_for(const fs::path& path) {
    static const std::vector<std::string> archives = {
        ".7z", ".arc", ".bz2", ".gz", ".lz", ".lz4", ".rar", ".tar", ".tgz", ".xz", ".zip", ".zst"};
    static const std::vector<std::string> encrypted = {".aes", ".age", ".crypt", ".enc", ".gpg", ".pgp"};
    static const std::vector<std::string> media = {
        ".avi", ".flac", ".jpg", ".jpeg", ".m4a", ".mkv", ".mov", ".mp3", ".mp4", ".png", ".webm", ".webp"};
    static const std::vector<std::string> documents = {
        ".csv", ".doc", ".docx", ".json", ".log", ".md", ".pdf", ".ppt", ".pptx", ".txt", ".xls", ".xlsx", ".xml"};
    static const std::vector<std::string> executables = {".dll", ".exe", ".msi", ".pyd", ".so", ".sys"};

    const std::string ext = lower_ascii(path.extension().string());
    if (contains(encrypted, ext)) return "Encrypted";
    if (contains(archives, ext)) return "Archive";
    if (contains(media, ext)) return "Media";
    if (contains(documents, ext)) return "Document";
    if (contains(executables, ext)) return "Executable";
    if (ext.empty()) return "No extension";
    return "Other";
}

static bool normally_high_entropy(const std::string& type) {
    return type == "Archive" || type == "Encrypted" || type == "Media";
}

static std::vector<fs::path> collect_files(const fs::path& root, bool recursive) {
    std::vector<fs::path> files;
    std::error_code ec;
    if (!recursive) {
        for (const auto& entry : fs::directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
            if (!ec && entry.is_regular_file(ec) && !is_hidden_or_system(entry.path())) {
                files.push_back(entry.path());
            }
        }
        return files;
    }

    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    for (const fs::recursive_directory_iterator end; it != end; it.increment(ec)) {
        if (ec) {
            ec.clear();
            continue;
        }
        const fs::path path = it->path();
        if (it->is_directory(ec) && is_hidden_or_system(path)) {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(ec) && !is_hidden_or_system(path)) {
            files.push_back(path);
        }
    }
    return files;
}

static std::vector<char> read_range(const fs::path& path, std::uintmax_t offset, std::uintmax_t length) {
    std::vector<char> buffer(static_cast<std::size_t>(length));
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    buffer.resize(static_cast<std::size_t>(std::max<std::streamsize>(0, file.gcount())));
    return buffer;
}

struct Metrics {
    double entropy = 0.0;
    double chi_square = 0.0;
    double printable_ratio = 0.0;
    double zero_ratio = 0.0;
    double compression_score = 0.0;
};

static Metrics metrics_from_sample(const std::array<std::uint64_t, 256>& counts, std::uint64_t total, std::uint64_t rle_runs) {
    Metrics metrics;
    if (total == 0) return metrics;
    const double expected = static_cast<double>(total) / 256.0;
    for (const auto count : counts) {
        if (count > 0) {
            const double p = static_cast<double>(count) / static_cast<double>(total);
            metrics.entropy -= p * std::log2(p);
        }
        const double delta = static_cast<double>(count) - expected;
        metrics.chi_square += (delta * delta) / expected;
    }
    std::uint64_t printable = 0;
    for (int i = 32; i <= 126; ++i) {
        printable += counts[static_cast<std::size_t>(i)];
    }
    printable += counts[9] + counts[10] + counts[13];
    metrics.printable_ratio = static_cast<double>(printable) / static_cast<double>(total);
    metrics.zero_ratio = static_cast<double>(counts[0]) / static_cast<double>(total);
    metrics.compression_score = 1.0 - (static_cast<double>(rle_runs) / static_cast<double>(total));
    return metrics;
}

static FileResult scan_one(const fs::path& path, const ScanLevel& level) {
    FileResult result;
    result.path = path;
    result.file_type = file_type_for(path);

    std::error_code ec;
    result.size = fs::file_size(path, ec);
    if (ec) {
        result.classification = "Error";
        result.confidence = "None";
        result.error = ec.message();
        return result;
    }

    std::vector<std::pair<std::uintmax_t, std::uintmax_t>> ranges;
    if (result.size <= level.max_full_read_bytes) {
        ranges.push_back({0, result.size});
    } else {
        const std::uintmax_t chunk = std::max<std::uintmax_t>(1, level.sample_bytes / 3);
        ranges.push_back({0, std::min(chunk, result.size)});
        if (result.size > chunk * 2) {
            const auto middle = result.size / 2 > chunk / 2 ? result.size / 2 - chunk / 2 : 0;
            ranges.push_back({middle, std::min(chunk, result.size - middle)});
        }
        const auto tail = result.size > chunk ? result.size - chunk : 0;
        ranges.push_back({tail, result.size - tail});
    }

    std::array<std::uint64_t, 256> counts{};
    std::uint64_t rle_runs = 0;
    bool have_last = false;
    unsigned char last = 0;
    for (const auto& range : ranges) {
        auto data = read_range(path, range.first, range.second);
        result.analyzed += data.size();
        for (unsigned char byte : data) {
            counts[byte]++;
            if (!have_last || byte != last) {
                ++rle_runs;
                last = byte;
                have_last = true;
            }
        }
    }

    const auto metrics = metrics_from_sample(counts, result.analyzed, rle_runs);
    result.entropy = metrics.entropy;
    result.chi_square = metrics.chi_square;
    result.printable_ratio = metrics.printable_ratio;
    result.zero_ratio = metrics.zero_ratio;
    result.compression_score = metrics.compression_score;
    const bool sampled = result.analyzed < result.size;
    const bool expected = normally_high_entropy(result.file_type);
    const bool random_like = result.entropy >= level.entropy_threshold &&
        result.chi_square < 900.0 &&
        result.printable_ratio < 0.75 &&
        result.zero_ratio < 0.05 &&
        result.compression_score < 0.12;
    const bool high_entropy_text = result.entropy >= level.entropy_threshold - 0.20 &&
        result.printable_ratio >= 0.75;

    if (random_like) {
        result.classification = expected ? "Expected High" : "Suspicious";
        result.confidence = sampled ? "Medium" : "High";
    } else if (high_entropy_text) {
        result.classification = "Review";
        result.confidence = "Low";
    } else if (result.entropy >= level.entropy_threshold - 0.35) {
        result.classification = expected ? "Expected High" : "Review";
        result.confidence = "Low";
    } else {
        result.classification = "Normal";
        result.confidence = "High";
    }
    return result;
}

GpuInfo detect_gpu() {
    GpuInfo info;
#ifdef _WIN32
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        return info;
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter1> best_adapter;
    SIZE_T best_memory = 0;
    for (UINT index = 0;; ++index) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(index, &adapter) == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc))) {
            continue;
        }
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
            continue;
        }
        if (desc.DedicatedVideoMemory >= best_memory) {
            best_memory = desc.DedicatedVideoMemory;
            best_adapter = adapter;
            char name[256]{};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr);
            info.name = name;
            info.available = true;
            info.backend = "DXGI detected; CPU scanner active";
            info.dedicated_memory = static_cast<std::uint64_t>(desc.DedicatedVideoMemory);
        }
    }
#endif
    return info;
}

std::vector<FileResult> scan_folder(const fs::path& root, const ScanLevel& level) {
    std::error_code ec;
    if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) {
        FileResult error;
        error.path = root;
        error.classification = "Error";
        error.confidence = "None";
        error.file_type = "Other";
        error.error = "Selected path is not an existing directory.";
        return {error};
    }

    auto files = collect_files(root, level.recursive);
    std::vector<FileResult> results;
    if (files.empty()) return results;

    const unsigned int worker_count = std::max(1u, std::min<unsigned int>(
        level.workers == 0 ? std::max(2u, std::thread::hardware_concurrency()) : level.workers,
        static_cast<unsigned int>(files.size())));
    std::atomic<std::size_t> next{0};
    std::mutex mutex;
    std::vector<std::thread> workers;

    for (unsigned int i = 0; i < worker_count; ++i) {
        workers.emplace_back([&]() {
            while (true) {
                const auto index = next.fetch_add(1);
                if (index >= files.size()) break;
                auto result = scan_one(files[index], level);
                std::lock_guard<std::mutex> lock(mutex);
                results.push_back(std::move(result));
            }
        });
    }
    for (auto& worker : workers) worker.join();

    std::sort(results.begin(), results.end(), [](const FileResult& a, const FileResult& b) {
        auto rank = [](const std::string& status) {
            if (status == "Suspicious") return 0;
            if (status == "Review") return 1;
            if (status == "Expected High") return 2;
            if (status == "Error") return 3;
            return 4;
        };
        if (rank(a.classification) != rank(b.classification)) return rank(a.classification) < rank(b.classification);
        if (a.entropy != b.entropy) return a.entropy > b.entropy;
        return a.path.string() < b.path.string();
    });
    return results;
}

std::string format_bytes(std::uintmax_t value) {
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double amount = static_cast<double>(value);
    int unit = 0;
    while (amount >= 1024.0 && unit < 4) {
        amount /= 1024.0;
        ++unit;
    }
    char buffer[64];
    if (unit == 0) {
        std::snprintf(buffer, sizeof(buffer), "%llu B", static_cast<unsigned long long>(value));
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.2f %s", amount, units[unit]);
    }
    return buffer;
}

} // namespace entropy
