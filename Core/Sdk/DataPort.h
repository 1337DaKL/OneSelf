#pragma once
// Tham số nhập/xuất JSON giữa lõi và module (định dạng: docs/ARCHITECTURE.md mục 7).

#include <string>
#include <vector>

namespace one {

enum class ImportMode { Merge, Replace };

struct ImportOptions {
    ImportMode mode = ImportMode::Merge;
    bool       dryRun = false;     // lõi sẽ rollback sau khi module nhập xong
    int        dataVersion = 1;    // "dataVersion" của module trong file
};

struct ImportReport {
    int added = 0, updated = 0, removed = 0;
    std::vector<std::wstring> warnings;
    std::vector<std::wstring> errors;   // có lỗi -> lõi rollback toàn bộ

    void Warn(std::wstring msg) { warnings.push_back(std::move(msg)); }
    void Fail(std::wstring msg) { errors.push_back(std::move(msg)); }
    bool HasErrors() const { return !errors.empty(); }
};

struct ExportOptions {
    bool includeArchived = true;   // kế hoạch đã lưu trữ...
    bool includeHistory = true;    // giao dịch, nhật ký học... (dữ liệu phát sinh)
};

} // namespace one
