#pragma once

#include <string>

namespace one {

// Các đường dẫn lúc chạy. Mặc định dữ liệu ở %APPDATA%\OneSelf;
// nếu cạnh exe có file "portable.flag" thì dùng <thư mục exe>\data.
struct AppPaths {
    std::wstring exeDir;
    std::wstring dataDir;
    std::wstring dbPath;
    std::wstring backupDir;
    std::wstring logDir;
    std::wstring seedDir;
    std::wstring pluginDir;
    bool         portable = false;

    static AppPaths Resolve();
    void EnsureDirectories() const;
};

} // namespace one
