#pragma once
// Chạy migration có phiên bản cho từng module, ghi vào _schema_versions / _migration_log.

#include <string>
#include <vector>
#include "Core/Sdk/Migration.h"
#include "Core/Sdk/ILogger.h"

namespace one {

class MigrationRunner {
public:
    MigrationRunner(IDatabase& db, ILogger& log) : db_(db), log_(log) {}

    void EnsureSystemTables();
    int  CurrentVersion(const std::wstring& moduleId);

    // Kiểm tra danh sách hợp lệ (version liên tục 1..N); ném ModuleError nếu sai.
    static void Validate(const std::wstring& moduleId, const std::vector<Migration>& migrations);
    static int  MaxVersion(const std::vector<Migration>& migrations);

    // Số migration còn chờ; ném ModuleError nếu DB mới hơn code.
    int Pending(const std::wstring& moduleId, const std::vector<Migration>& migrations);

    // Chạy các migration còn thiếu, mỗi cái một transaction. Trả về số migration đã chạy.
    int Run(const std::wstring& moduleId, std::vector<Migration> migrations);

private:
    IDatabase& db_;
    ILogger&   log_;
};

} // namespace one
