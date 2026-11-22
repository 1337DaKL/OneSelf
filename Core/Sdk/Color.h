#pragma once
// Màu lưu trong DB/JSON dạng số 0xRRGGBB (giống "#RRGGBB"); COLORREF của Windows là 0x00BBGGRR.

#include <cstdint>
#include <cwchar>
#include <optional>
#include <string>
#include <string_view>
#include <windows.h>

namespace one {

inline COLORREF RgbIntToColorRef(int64_t v)
{
    return RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}

inline int64_t ColorRefToRgbInt(COLORREF c)
{
    return (static_cast<int64_t>(GetRValue(c)) << 16) | (static_cast<int64_t>(GetGValue(c)) << 8) | GetBValue(c);
}

inline std::wstring HexColor(int64_t rgb)
{
    wchar_t buf[16];
    swprintf_s(buf, L"#%06llX", static_cast<unsigned long long>(rgb & 0xFFFFFF));
    return buf;
}

// "#RRGGBB" hoặc "RRGGBB" -> 0xRRGGBB.
inline std::optional<int64_t> ParseHexColor(std::wstring_view s)
{
    if (!s.empty() && s.front() == L'#')
        s.remove_prefix(1);
    if (s.size() != 6)
        return std::nullopt;
    int64_t v = 0;
    for (wchar_t ch : s) {
        int d;
        if (ch >= L'0' && ch <= L'9') d = ch - L'0';
        else if (ch >= L'a' && ch <= L'f') d = ch - L'a' + 10;
        else if (ch >= L'A' && ch <= L'F') d = ch - L'A' + 10;
        else return std::nullopt;
        v = v * 16 + d;
    }
    return v;
}

} // namespace one
