#include "pch.h"
#include "Core/Services/Logger.h"
#include "Core/Sdk/Text.h"
#include <share.h>

namespace one {

namespace {
const wchar_t* LevelName(LogLevel l)
{
    switch (l) {
    case LogLevel::Debug: return L"DEBUG";
    case LogLevel::Info:  return L"INFO ";
    case LogLevel::Warn:  return L"WARN ";
    case LogLevel::Error: return L"ERROR";
    }
    return L"?    ";
}
} // namespace

void Logger::Open(const std::wstring& logDir)
{
    std::lock_guard<std::mutex> lk(mu_);
    dir_ = logDir;
}

void Logger::Close()
{
    std::lock_guard<std::mutex> lk(mu_);
    if (file_) {
        fclose(file_);
        file_ = nullptr;
    }
}

void Logger::WriteFor(std::wstring_view moduleId, LogLevel level, std::wstring_view message)
{
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    wchar_t head[48];
    swprintf_s(head, L"%04u-%02u-%02u %02u:%02u:%02u.%03u [", st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);

    std::wstring line = head;
    line += LevelName(level);
    line += L"] [";
    line += moduleId;
    line += L"] ";
    line += message;
    line += L"\r\n";
    ::OutputDebugStringW(line.c_str());

    std::lock_guard<std::mutex> lk(mu_);
    if (dir_.empty())
        return;
    const int day = st.wYear * 10000 + st.wMonth * 100 + st.wDay;
    if (!file_ || day != fileDay_) {
        if (file_)
            fclose(file_);
        wchar_t name[40];
        swprintf_s(name, L"oneself-%08d.log", day);
        file_ = _wfsopen((dir_ + L"\\" + name).c_str(), L"ab", _SH_DENYNO);
        fileDay_ = day;
    }
    if (file_) {
        const std::string utf8 = ToUtf8(line);
        fwrite(utf8.data(), 1, utf8.size(), file_);
        fflush(file_);
    }
}

} // namespace one
