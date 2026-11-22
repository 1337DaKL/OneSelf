#pragma once
// Ghi log (file theo ngày trong %APPDATA%\OneSelf\logs + OutputDebugString).
// Logger của module tự gắn moduleId vào mỗi dòng.

#include <string_view>

namespace one {

enum class LogLevel { Debug, Info, Warn, Error };

class ILogger {
public:
    virtual ~ILogger() = default;
    virtual void Write(LogLevel level, std::wstring_view message) = 0;

    void Debug(std::wstring_view m) { Write(LogLevel::Debug, m); }
    void Info(std::wstring_view m) { Write(LogLevel::Info, m); }
    void Warn(std::wstring_view m) { Write(LogLevel::Warn, m); }
    void Error(std::wstring_view m) { Write(LogLevel::Error, m); }
};

} // namespace one
