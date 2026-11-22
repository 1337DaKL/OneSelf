#pragma once
// Tiện ích chuỗi: chuyển UTF-16 (UI, CString, std::wstring) <-> UTF-8 (SQLite, JSON, file log),
// sinh uid và thời điểm hiện tại dạng ISO.

#include <string>
#include <string_view>
#include <cwchar>
#include <windows.h>
#include <objbase.h>

namespace one {

inline std::string ToUtf8(std::wstring_view w)
{
    if (w.empty())
        return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                        nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

inline std::wstring FromUtf8(std::string_view s)
{
    if (s.empty())
        return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// UUID dạng chữ thường "8-4-4-4-12", dùng làm uid cho bản ghi tạo trong app.
inline std::wstring NewUid()
{
    GUID g{};
    ::CoCreateGuid(&g);
    wchar_t buf[40];
    swprintf_s(buf, L"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
               g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3],
               g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return buf;
}

// Thời điểm hiện tại (giờ máy) dạng "YYYY-MM-DDTHH:MM:SS".
inline std::wstring NowIso()
{
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    wchar_t buf[32];
    swprintf_s(buf, L"%04u-%02u-%02uT%02u:%02u:%02u", st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute, st.wSecond);
    return buf;
}

// "YYYYMMDD-HHMMSS" để đặt tên file (sao lưu...).
inline std::wstring NowStamp()
{
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    wchar_t buf[32];
    swprintf_s(buf, L"%04u%02u%02u-%02u%02u%02u", st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute, st.wSecond);
    return buf;
}

} // namespace one
