#include "EntropyCore.h"
#include "Resource.h"

#include <wui/framework/framework.hpp>
#include <wui/theme/theme.hpp>
#include <wui/theme/theme_selector.hpp>
#include <wui/locale/locale.hpp>
#include <wui/locale/locale_selector.hpp>
#include <wui/window/window.hpp>
#include <wui/control/button.hpp>
#include <wui/control/input.hpp>
#include <wui/control/list.hpp>
#include <wui/control/select.hpp>
#include <wui/control/text.hpp>
#include <wui/control/message.hpp>
#include <wui/common/flag_helpers.hpp>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <array>
#include <chrono>
#include <iomanip>
#include <thread>

#ifdef _WIN32
#include <tchar.h>
#include <shobjidl.h>
#include <windows.h>
#endif

class EntropyWindow {
public:
    EntropyWindow()
        : window(std::make_shared<wui::window>()),
          folderInput(std::make_shared<wui::input>()),
          minEntropyInput(std::make_shared<wui::input>("", wui::input_view::singleline, wui::input_content::numeric)),
          maxEntropyInput(std::make_shared<wui::input>("", wui::input_view::singleline, wui::input_content::numeric)),
          levelSelect(std::make_shared<wui::select>()),
          statusSelect(std::make_shared<wui::select>()),
          typeSelect(std::make_shared<wui::select>()),
          browseButton(std::make_shared<wui::button>("Browse...", [this]() { ChooseFolder(); })),
          scanButton(std::make_shared<wui::button>("Scan", [this]() { StartScan(); })),
          exportButton(std::make_shared<wui::button>("Export CSV", [this]() { ExportCsv(); })),
          clearButton(std::make_shared<wui::button>("Clear Filters", [this]() { ClearFilters(); })),
          summaryText(std::make_shared<wui::text>("Ready")),
          levelText(std::make_shared<wui::text>("")),
          gpuText(std::make_shared<wui::text>("")),
          resultList(std::make_shared<wui::list>()),
          messageBox(std::make_shared<wui::message>(window, true)) {
        ConfigureControls();
    }

    void Run() {
        UpdateLayout();
        window->init("Entropy Analyzer", {-1, -1, 1220, 760},
            static_cast<wui::window_style>(static_cast<uint32_t>(wui::window_style::frame) |
            static_cast<uint32_t>(wui::window_style::border_all)), []() {
                wui::framework::stop();
            });
    }

private:
    static constexpr int32_t EVENT_SCAN_DONE = 9101;
    static constexpr std::size_t MAX_VISIBLE_ROWS = 5000;
    static constexpr std::array<int32_t, 10> COLUMN_WIDTHS = {115, 95, 70, 80, 75, 75, 75, 95, 105, 520};

    struct DisplayRow {
        std::array<std::string, 10> cells;
        std::string classification;
    };

    std::shared_ptr<wui::window> window;
    std::shared_ptr<wui::input> folderInput;
    std::shared_ptr<wui::input> minEntropyInput;
    std::shared_ptr<wui::input> maxEntropyInput;
    std::shared_ptr<wui::select> levelSelect;
    std::shared_ptr<wui::select> statusSelect;
    std::shared_ptr<wui::select> typeSelect;
    std::shared_ptr<wui::button> browseButton;
    std::shared_ptr<wui::button> scanButton;
    std::shared_ptr<wui::button> exportButton;
    std::shared_ptr<wui::button> clearButton;
    std::shared_ptr<wui::text> summaryText;
    std::shared_ptr<wui::text> levelText;
    std::shared_ptr<wui::text> gpuText;
    std::shared_ptr<wui::list> resultList;
    std::shared_ptr<wui::message> messageBox;

    std::vector<entropy::FileResult> results;
    std::vector<entropy::FileResult> pendingResults;
    std::vector<std::size_t> filteredIndexes;
    std::vector<DisplayRow> visibleRows;
    std::mutex resultsMutex;
    bool scanning = false;

    void ConfigureControls() {
        folderInput->set_text(".");
        levelSelect->set_items({{1, "Level 1"}, {2, "Level 2"}, {3, "Level 3"}});
        levelSelect->select_item_id(2);
        levelSelect->set_change_callback([this](int32_t, int64_t) { UpdateLevelText(); });

        statusSelect->set_items({{0, "All"}, {1, "Suspicious"}, {2, "Review"}, {3, "Expected High"}, {4, "Normal"}, {5, "Error"}});
        statusSelect->select_item_id(0);
        statusSelect->set_change_callback([this](int32_t, int64_t) { ApplyFilters(); });

        typeSelect->set_items({{0, "All"}, {1, "Archive"}, {2, "Encrypted"}, {3, "Media"}, {4, "Document"}, {5, "Executable"}, {6, "Other"}, {7, "No extension"}});
        typeSelect->select_item_id(0);
        typeSelect->set_change_callback([this](int32_t, int64_t) { ApplyFilters(); });

        minEntropyInput->set_change_callback([this]() { ApplyFilters(); });
        maxEntropyInput->set_change_callback([this]() { ApplyFilters(); });

        resultList->update_columns({
            {115, "Status"}, {95, "Type"}, {70, "Entropy"}, {80, "Chi2"}, {75, "Text%"},
            {75, "Zero%"}, {75, "RLE%"}, {95, "Size"}, {105, "Analyzed"}, {520, "Path"}
        });
        resultList->set_draw_callback([this](wui::graphic& gr, int32_t item, wui::rect rect, wui::list::item_state state) {
            DrawResult(gr, item, rect, state);
        });
        resultList->set_item_height_callback([](int32_t, int32_t& height) { height = 30; });

        window->add_control(folderInput, {0});
        window->add_control(levelSelect, {0});
        window->add_control(statusSelect, {0});
        window->add_control(typeSelect, {0});
        window->add_control(minEntropyInput, {0});
        window->add_control(maxEntropyInput, {0});
        window->add_control(browseButton, {0});
        window->add_control(scanButton, {0});
        window->add_control(exportButton, {0});
        window->add_control(clearButton, {0});
        window->add_control(summaryText, {0});
        window->add_control(levelText, {0});
        window->add_control(gpuText, {0});
        window->add_control(resultList, {0});

        window->subscribe([this](const wui::event& event) {
            if (event.type == wui::event_type::internal &&
                event.internal_event_.type == wui::internal_event_type::size_changed) {
                UpdateLayout();
            } else if (event.type == wui::event_type::internal &&
                event.internal_event_.type == wui::internal_event_type::user_emitted &&
                event.internal_event_.x == EVENT_SCAN_DONE) {
                FinishScanOnUiThread();
            }
        }, wui::event_type::internal);

        UpdateLevelText();
        UpdateGpuText();
    }

    void UpdateLayout() {
        const auto pos = window->position();
        const int32_t width = std::max<int32_t>(pos.width(), 900);
        const int32_t height = std::max<int32_t>(pos.height(), 620);
        folderInput->set_position({20, 24, width - 370, 54});
        browseButton->set_position({width - 360, 24, width - 260, 54});
        scanButton->set_position({width - 240, 24, width - 150, 54});
        exportButton->set_position({width - 140, 24, width - 20, 54});
        levelSelect->set_position({20, 70, 150, 100});
        statusSelect->set_position({180, 70, 330, 100});
        typeSelect->set_position({340, 70, 490, 100});
        minEntropyInput->set_position({500, 70, 610, 100});
        maxEntropyInput->set_position({620, 70, 730, 100});
        clearButton->set_position({740, 70, 860, 100});
        levelText->set_position({20, 110, width - 20, 138});
        gpuText->set_position({20, 140, width - 20, 168});
        summaryText->set_position({20, 170, width - 20, 198});
        resultList->set_position({20, 205, width - 20, height - 20});
    }

    void UpdateLevelText() {
        auto level = entropy::level_from_number(static_cast<int>(levelSelect->selected_item().id));
        const std::string workers = level.workers == 0 ? "CPU cores" : std::to_string(level.workers);
        levelText->set_text(level.description + " | workers: " + workers + " | threshold: " + std::to_string(level.entropy_threshold).substr(0, 4));
    }

    void UpdateGpuText() {
        const auto gpu = entropy::detect_gpu();
        if (gpu.available) {
            gpuText->set_text("GPU: " + gpu.name + " | VRAM: " + entropy::format_bytes(gpu.dedicated_memory) +
                " | Strategy: " + gpu.backend);
        } else {
            gpuText->set_text("GPU: not detected | Strategy: CPU multi-thread scanner");
        }
    }

    void ChooseFolder() {
#ifdef _WIN32
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        IFileOpenDialog* dialog = nullptr;
        HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
        if (FAILED(hr) || dialog == nullptr) {
            summaryText->set_text("Folder picker is unavailable.");
            return;
        }

        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        dialog->SetTitle(L"Choose folder to scan");

        hr = dialog->Show(nullptr);
        if (SUCCEEDED(hr)) {
            IShellItem* item = nullptr;
            hr = dialog->GetResult(&item);
            if (SUCCEEDED(hr) && item != nullptr) {
                PWSTR path = nullptr;
                hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
                if (SUCCEEDED(hr) && path != nullptr) {
                    char utf8Path[MAX_PATH * 4]{};
                    WideCharToMultiByte(CP_UTF8, 0, path, -1, utf8Path, sizeof(utf8Path), nullptr, nullptr);
                    folderInput->set_text(utf8Path);
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dialog->Release();
#else
        summaryText->set_text("Folder picker is only implemented on Windows.");
#endif
    }

    void StartScan() {
        if (scanning) return;
        scanning = true;
        scanButton->disable();
        summaryText->set_text("Scanning...");
        resultList->set_item_count(0);

        const std::string folder = folderInput->text();
        const auto level = entropy::level_from_number(static_cast<int>(levelSelect->selected_item().id));

        std::thread([this, folder, level]() {
            std::vector<entropy::FileResult> nextResults;
            try {
#ifdef _WIN32
                nextResults = entropy::scan_folder(std::filesystem::u8path(folder), level);
#else
                nextResults = entropy::scan_folder(folder, level);
#endif
            } catch (const std::exception& ex) {
                entropy::FileResult error;
#ifdef _WIN32
                error.path = std::filesystem::u8path(folder);
#else
                error.path = folder;
#endif
                error.classification = "Error";
                error.confidence = "None";
                error.file_type = "Other";
                error.error = ex.what();
                nextResults.push_back(std::move(error));
            }

            {
                std::lock_guard<std::mutex> lock(resultsMutex);
                pendingResults = std::move(nextResults);
            }
            window->emit_event(EVENT_SCAN_DONE, 0);
        }).detach();
    }

    void FinishScanOnUiThread() {
        {
            std::lock_guard<std::mutex> lock(resultsMutex);
            results = std::move(pendingResults);
            pendingResults.clear();
        }
        scanning = false;
        scanButton->enable();
        ApplyFilters();
        if (results.empty()) {
            summaryText->set_text("Scan complete. No files found. Level 1 only scans top-level files; use Level 2 or 3 for subdirectories.");
        }
    }

    void ApplyFilters() {
        filteredIndexes.clear();
        visibleRows.clear();
        const std::string status = statusSelect->selected_item().text;
        const std::string type = typeSelect->selected_item().text;
        const double minEntropy = ParseDouble(minEntropyInput->text(), -1.0);
        const double maxEntropy = ParseDouble(maxEntropyInput->text(), 99.0);

        for (std::size_t i = 0; i < results.size(); ++i) {
            const auto& result = results[i];
            if (status != "All" && result.classification != status) continue;
            if (type != "All" && result.file_type != type) continue;
            if (result.entropy < minEntropy || result.entropy > maxEntropy) continue;
            filteredIndexes.push_back(i);
            if (visibleRows.size() < MAX_VISIBLE_ROWS) {
                visibleRows.push_back(MakeDisplayRow(result));
            }
        }
        resultList->set_item_count(static_cast<int32_t>(visibleRows.size()));
        UpdateSummary();
    }

    void ClearFilters() {
        statusSelect->select_item_id(0);
        typeSelect->select_item_id(0);
        minEntropyInput->set_text("");
        maxEntropyInput->set_text("");
        ApplyFilters();
    }

    void UpdateSummary() {
        std::size_t suspicious = 0, review = 0, expected = 0, errors = 0;
        for (const auto& result : results) {
            if (result.classification == "Suspicious") ++suspicious;
            else if (result.classification == "Review") ++review;
            else if (result.classification == "Expected High") ++expected;
            else if (result.classification == "Error") ++errors;
        }
        summaryText->set_text("Files: " + std::to_string(results.size()) +
            " | Showing: " + std::to_string(filteredIndexes.size()) +
            (filteredIndexes.size() > visibleRows.size() ? " (visible rows capped at " + std::to_string(visibleRows.size()) + ")" : "") +
            " | Suspicious: " + std::to_string(suspicious) +
            " | Review: " + std::to_string(review) +
            " | Expected high: " + std::to_string(expected) +
            " | Errors: " + std::to_string(errors));
    }

    void DrawResult(wui::graphic& gr, int32_t item, wui::rect rect, wui::list::item_state state) {
        if (item < 0 || static_cast<std::size_t>(item) >= visibleRows.size()) return;
        const auto& row = visibleRows[static_cast<std::size_t>(item)];

        if (state == wui::list::item_state::active) {
            gr.draw_rect(rect, wui::theme_color(wui::list::tc, wui::list::tv_active_item));
        } else if (state == wui::list::item_state::selected) {
            gr.draw_rect(rect, wui::theme_color(wui::list::tc, wui::list::tv_selected_item));
        }

        const auto color = wui::theme_color(wui::input::tc, wui::input::tv_text);
        const auto font = wui::theme_font(wui::list::tc, wui::list::tv_font);
        int32_t left = rect.left + 8;
        const int32_t topOffset = std::max<int32_t>(2, (rect.height() - font.size) / 2);
        for (std::size_t i = 0; i < row.cells.size(); ++i) {
            gr.draw_text({left, rect.top + topOffset, left + COLUMN_WIDTHS[i] - 8, rect.bottom}, row.cells[i], color, font);
            left += COLUMN_WIDTHS[i];
        }
    }

    void ExportCsv() {
        std::lock_guard<std::mutex> lock(resultsMutex);
        const std::string fileName = MakeTimestampedCsvName();
        std::ofstream file(fileName, std::ios::binary);
        file << "\xEF\xBB\xBF";
        file << "path,size_bytes,bytes_analyzed,entropy,chi_square,printable_ratio,zero_ratio,compression_score,classification,confidence,file_type,error\n";
        for (auto index : filteredIndexes) {
            const auto& r = results[index];
            file << Quote(entropy::path_to_utf8(r.path)) << "," << r.size << "," << r.analyzed << ","
                 << FormatEntropy(r.entropy) << "," << FormatMetric(r.chi_square) << ","
                 << FormatEntropy(r.printable_ratio) << "," << FormatEntropy(r.zero_ratio) << ","
                 << FormatEntropy(r.compression_score) << "," << Quote(r.classification) << ","
                 << Quote(r.confidence) << "," << Quote(r.file_type) << "," << Quote(r.error) << "\n";
        }
        summaryText->set_text("Exported filtered rows to " + fileName);
    }

    static std::string MakeTimestampedCsvName() {
        const auto now = std::chrono::system_clock::now();
        const auto time = std::chrono::system_clock::to_time_t(now);
        std::tm localTime{};
#ifdef _WIN32
        localtime_s(&localTime, &time);
#else
        localtime_r(&time, &localTime);
#endif
        std::ostringstream stream;
        stream << "entropy-results-" << std::put_time(&localTime, "%Y%m%d-%H%M%S") << ".csv";
        return stream.str();
    }

    static DisplayRow MakeDisplayRow(const entropy::FileResult& result) {
        return {{
            result.classification,
            result.file_type,
            FormatEntropy(result.entropy),
            FormatMetric(result.chi_square),
            FormatPercent(result.printable_ratio),
            FormatPercent(result.zero_ratio),
            FormatPercent(result.compression_score),
            entropy::format_bytes(result.size),
            entropy::format_bytes(result.analyzed),
            entropy::path_to_utf8(result.path)
        }, result.classification};
    }

    static double ParseDouble(const std::string& value, double fallback) {
        try {
            if (value.empty()) return fallback;
            return std::stod(value);
        } catch (...) {
            return fallback;
        }
    }

    static std::string FormatEntropy(double value) {
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.4f", value);
        return buffer;
    }

    static std::string FormatMetric(double value) {
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.1f", value);
        return buffer;
    }

    static std::string FormatPercent(double value) {
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.1f", value * 100.0);
        return buffer;
    }

    static std::string Quote(const std::string& value) {
        std::string out = "\"";
        for (char c : value) {
            if (c == '"') out += "\"\"";
            else out += c;
        }
        out += "\"";
        return out;
    }
};

#ifdef _WIN32
int APIENTRY _tWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPTSTR, _In_ int)
#else
int main(int, char**)
#endif
{
    wui::framework::init();
    wui::error err;
    wui::set_app_locales({{wui::locale_type::eng, "English", "res/en_locale.json", TXT_LOCALE_EN}});
    wui::set_current_app_locale(wui::locale_type::eng);
    wui::set_locale_from_type(wui::locale_type::eng, err);
    if (!err.is_ok()) {
        std::cerr << err.str() << std::endl;
    }

    wui::set_app_themes({
        {"dark", "res/dark.json", TXT_DARK_THEME},
        {"light", "res/light.json", TXT_LIGHT_THEME}
    });
    wui::set_current_app_theme("dark");
    wui::set_default_theme_from_name("dark", err);
    if (!err.is_ok()) {
        std::cerr << err.str() << std::endl;
        return -1;
    }

    EntropyWindow app;
    app.Run();
    wui::framework::run();
    return 0;
}
