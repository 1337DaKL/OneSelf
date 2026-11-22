#pragma once
// Migration có phiên bản của một module.
// Quy tắc: version liên tục 1, 2, 3...; KHÔNG sửa migration đã phát hành, chỉ thêm mới.
// Lõi chạy mỗi migration trong một transaction và ghi phiên bản vào _schema_versions.

#include <functional>
#include <string>
#include "IDatabase.h"

namespace one {

struct Migration {
    int          version = 0;
    std::wstring description;
    std::string  sql;                          // UTF-8, có thể nhiều câu lệnh
    std::function<void(IDatabase&)> code;      // tùy chọn: biến đổi dữ liệu phức tạp, chạy sau sql
};

} // namespace one
