#pragma once

#include <cstdio>
#include <mutex>
#include <string>
#include "Core/Sdk/ILogger.h"

namespace one {

// Logger chung: ghi file %APPDATA%\OneSelf\logs\oneself-YYYYMMDD.log (UTF-8) + OutputDebugString.
class Logger final : public ILogger {
public:
    ~Logger() override { Close(); }
    void Open(const std::wstring& logDir);
    void Close();
    const std::wstring& Directory() const { return dir_; }

    void Write(LogLevel level, std::wstring_view message) override { WriteFor(L"core", level, message); }
    void WriteFor(std::wstring_view moduleId, LogLevel level, std::wstring_view message);

private:
    std::mutex   mu_;
    std::wstring dir_;
    FILE*        file_ = nullptr;
    int          fileDay_ = 0;
};

// Logger đã gắn moduleId, đưa cho module qua ICoreServices::Log().
class ScopedLogger final : public ILogger {
public:
    ScopedLogger(Logger& base, std::wstring moduleId) : base_(base), module_(std::move(moduleId)) {}
    void Write(LogLevel level, std::wstring_view message) override { base_.WriteFor(module_, level, message); }
private:
    Logger&      base_;
    std::wstring module_;
};

} // namespace one
