#pragma once
// Tiền tệ: lưu INTEGER đơn vị đồng. Định dạng/đọc kiểu Việt Nam.
//   FormatMoney(6500000)      -> "6.500.000 đ"
//   FormatMoneyShort(6500000) -> "6,5tr"
//   ParseMoney(L"6,5tr") / L"6.500.000" / L"6500000đ" / L"500k" -> 6500000 / 6500000 / 6500000 / 500000

#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <optional>
#include <string>
#include <string_view>

namespace one {

inline std::wstring FormatMoney(int64_t v, bool withUnit = true)
{
    const bool neg = v < 0;
    unsigned long long a = neg ? static_cast<unsigned long long>(-(v + 1)) + 1 : static_cast<unsigned long long>(v);
    std::wstring digits = std::to_wstring(a);
    std::wstring out;
    int count = 0;
    for (auto it = digits.rbegin(); it != digits.rend(); ++it) {
        if (count && count % 3 == 0)
            out.insert(out.begin(), L'.');
        out.insert(out.begin(), *it);
        ++count;
    }
    if (neg)
        out.insert(out.begin(), L'-');
    if (withUnit)
        out += L" đ";
    return out;
}

inline std::wstring FormatMoneyShort(int64_t v)
{
    const double a = static_cast<double>(v < 0 ? -v : v);
    auto fmt = [&](double x, const wchar_t* unit) {
        wchar_t b[48];
        swprintf_s(b, L"%.1f", x);
        std::wstring t = b;
        if (t.size() > 2 && t.compare(t.size() - 2, 2, L".0") == 0)
            t.resize(t.size() - 2);
        for (auto& ch : t)
            if (ch == L'.')
                ch = L',';   // dấu thập phân kiểu Việt
        return (v < 0 ? std::wstring(L"-") : std::wstring()) + t + unit;
    };
    if (a >= 1e9)
        return fmt(a / 1e9, L"tỷ");
    if (a >= 1e6)
        return fmt(a / 1e6, L"tr");
    if (a >= 1e3)
        return fmt(a / 1e3, L"k");
    return std::to_wstring(v);
}

// Chấp nhận: "6500000", "6.500.000", "6,500,000", "6,5tr", "6.5tr", "19 triệu", "500k", "500 nghìn", "1,2 tỷ", có/không "đ".
inline std::optional<int64_t> ParseMoney(std::wstring_view input)
{
    std::wstring s;
    for (wchar_t ch : input)
        if (!std::iswspace(ch))
            s += static_cast<wchar_t>(std::towlower(ch));
    auto strip = [&](std::wstring_view suffix) {
        if (s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0) {
            s.erase(s.size() - suffix.size());
            return true;
        }
        return false;
    };
    strip(L"vnđ") || strip(L"vnd") || strip(L"đ") || strip(L"d");
    bool negative = false;
    if (!s.empty() && s.front() == L'-') {
        negative = true;
        s.erase(0, 1);
    }
    double mult = 1;
    if (strip(L"tỷ") || strip(L"ty"))
        mult = 1e9;
    else if (strip(L"triệu") || strip(L"trieu") || strip(L"tr") || strip(L"m"))
        mult = 1e6;
    else if (strip(L"nghìn") || strip(L"nghin") || strip(L"ngàn") || strip(L"k"))
        mult = 1e3;
    if (s.empty())
        return std::nullopt;

    int64_t result = 0;
    if (mult > 1) {
        // Có đơn vị: một dấu ',' hoặc '.' là phần thập phân ("6,5tr").
        std::wstring norm = s;
        size_t seps = 0;
        for (auto& ch : norm)
            if (ch == L',' || ch == L'.') {
                ch = L'.';
                ++seps;
            }
        if (seps > 1)
            return std::nullopt;
        wchar_t* end = nullptr;
        const double v = std::wcstod(norm.c_str(), &end);
        if (!end || *end != L'\0' || v < 0)
            return std::nullopt;
        result = static_cast<int64_t>(v * mult + 0.5);
    } else {
        // Không đơn vị: '.' và ',' là phân cách hàng nghìn.
        for (wchar_t ch : s) {
            if (ch == L'.' || ch == L',')
                continue;
            if (ch < L'0' || ch > L'9')
                return std::nullopt;
            if (result > (INT64_MAX - 9) / 10)
                return std::nullopt;
            result = result * 10 + (ch - L'0');
        }
    }
    return negative ? -result : result;
}

} // namespace one
