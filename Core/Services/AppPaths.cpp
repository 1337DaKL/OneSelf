#include "pch.h"
#include "Core/Services/AppPaths.h"
#include "Core/Sdk/Errors.h"
#include <ShlObj.h>
#include <KnownFolders.h>

namespace one {

AppPaths AppPaths::Resolve()
{
    AppPaths p;

    std::wstring exe(32768, L'\0');
    const DWORD n = ::GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (n == 0)
        throw Error(L"Không xác định được đường dẫn chương trình");
    exe.resize(n);
    p.exeDir = exe.substr(0, exe.find_last_of(L"\\/"));

    if (::GetFileAttributesW((p.exeDir + L"\\portable.flag").c_str()) != INVALID_FILE_ATTRIBUTES) {
        p.portable = true;
        p.dataDir = p.exeDir + L"\\data";
    } else {
        PWSTR roaming = nullptr;
        if (FAILED(::SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &roaming)))
            throw Error(L"Không xác định được thư mục %APPDATA%");
        p.dataDir = std::wstring(roaming) + L"\\OneSelf";
        ::CoTaskMemFree(roaming);
    }

    p.dbPath = p.dataDir + L"\\oneself.db";
    p.backupDir = p.dataDir + L"\\backups";
    p.logDir = p.dataDir + L"\\logs";
    p.seedDir = p.exeDir + L"\\seed";
    p.pluginDir = p.exeDir + L"\\plugins";
    return p;
}

void AppPaths::EnsureDirectories() const
{
    for (const auto* dir : { &dataDir, &backupDir, &logDir }) {
        const int rc = ::SHCreateDirectoryExW(nullptr, dir->c_str(), nullptr);
        if (rc != ERROR_SUCCESS && rc != ERROR_ALREADY_EXISTS && rc != ERROR_FILE_EXISTS)
            throw Error(L"Không tạo được thư mục: " + *dir);
    }
}

} // namespace one
