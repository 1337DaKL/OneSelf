#pragma once
// Nhập / xuất dữ liệu JSON cho mọi module (định dạng: docs/ARCHITECTURE.md mục 7).
//
//  - Đọc file UTF-8 (chấp nhận BOM), kiểm tra vỏ "oneself-data".
//  - Nhập: sao lưu CSDL trước, MỘT transaction cho mọi module được chọn; module nào báo lỗi
//    thì rollback toàn bộ. Chế độ xem trước (dryRun) luôn rollback.
//  - "settings" của module do lõi nhập/xuất; khóa bắt đầu bằng "state." là trạng thái nội bộ, không xuất.

#include <string>
#include <vector>
#include "Core/Sdk/Json.h"
#include "Core/Sdk/DataPort.h"

namespace one {

class CoreHost;

inline constexpr int kDataFormatVersion = 1;

struct ImportFile {
    std::wstring             path;
    Json                     doc;
    std::vector<std::wstring> moduleIds;   // theo thứ tự trong file
    std::wstring             exportedAt, app;
};

struct ModuleImportResult {
    std::wstring moduleId, name;
    bool         available = false;   // module có trong bản app này và đang bật
    int          settings = 0;
    ImportReport report;
};

struct ImportResult {
    bool                            dryRun = false;
    bool                            committed = false;
    bool                            hasErrors = false;
    std::wstring                    backupPath;
    std::vector<ModuleImportResult> modules;
    std::vector<std::wstring>       generalErrors;

    std::wstring Text() const;   // báo cáo nhiều dòng cho người dùng
};

struct SeedFile {
    std::wstring              path, fileName;
    std::vector<std::wstring> moduleIds;
    std::wstring              error;   // file hỏng
};

class JsonPortService {
public:
    explicit JsonPortService(CoreHost& core) : core_(core) {}

    ImportFile   Load(const std::wstring& path) const;   // ném ImportError
    ImportResult Import(const ImportFile& file, const std::vector<std::wstring>& moduleIds, ImportMode mode,
                        bool dryRun);
    Json         Export(const std::vector<std::wstring>& moduleIds, const ExportOptions& options);
    std::vector<SeedFile> ListSeeds() const;

    static void WriteJsonFile(const std::wstring& path, const Json& doc);   // ghi nguyên tử (file tạm + đổi tên)
    std::wstring ModuleName(const std::wstring& moduleId) const;
    bool         IsAvailable(const std::wstring& moduleId) const;

private:
    CoreHost& core_;
};

} // namespace one
