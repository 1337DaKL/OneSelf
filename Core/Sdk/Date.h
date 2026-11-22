#pragma once
// one::Date — ngày lịch thuần (không giờ, không múi giờ), lưu DB dạng "YYYY-MM-DD".

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <cstdio>
#include <windows.h>
#include "Text.h"

namespace one {

enum class DatePrecision { Day, Month, Quarter, Year };

struct Date {
    int y = 0, m = 0, d = 0;

    constexpr Date() = default;
    constexpr Date(int year, int month, int day) : y(year), m(month), d(day) {}

    static constexpr bool IsLeap(int year)
    {
        return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    }
    static constexpr int DaysInMonth(int year, int month)
    {
        constexpr int days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        return (month == 2 && IsLeap(year)) ? 29 : days[(month - 1) % 12];
    }

    constexpr bool IsValid() const
    {
        return y >= 1 && y <= 9999 && m >= 1 && m <= 12 && d >= 1 && d <= DaysInMonth(y, m);
    }

    static Date Today()
    {
        SYSTEMTIME st;
        ::GetLocalTime(&st);
        return Date(st.wYear, st.wMonth, st.wDay);
    }

    // Chỉ nhận đúng dạng "YYYY-MM-DD".
    static std::optional<Date> Parse(std::string_view s)
    {
        if (s.size() != 10 || s[4] != '-' || s[7] != '-')
            return std::nullopt;
        auto num = [&](size_t pos, size_t len, int& out) {
            out = 0;
            for (size_t i = pos; i < pos + len; ++i) {
                if (s[i] < '0' || s[i] > '9')
                    return false;
                out = out * 10 + (s[i] - '0');
            }
            return true;
        };
        Date r;
        if (!num(0, 4, r.y) || !num(5, 2, r.m) || !num(8, 2, r.d) || !r.IsValid())
            return std::nullopt;
        return r;
    }
    static std::optional<Date> Parse(std::wstring_view s) { return Parse(ToUtf8(s)); }

    std::string ToIso() const
    {
        char buf[16];
        sprintf_s(buf, "%04d-%02d-%02d", y, m, d);
        return buf;
    }
    std::wstring ToIsoW() const { return FromUtf8(ToIso()); }

    // Hiển thị kiểu Việt Nam: "27/11/2026".
    std::wstring ToDisplay() const
    {
        wchar_t buf[16];
        swprintf_s(buf, L"%02d/%02d/%04d", d, m, y);
        return buf;
    }

    // Số ngày kể từ 1970-01-01 (thuật toán days_from_civil của H. Hinnant).
    int64_t ToSerial() const
    {
        int yy = y - (m <= 2 ? 1 : 0);
        const int64_t era = (yy >= 0 ? yy : yy - 399) / 400;
        const unsigned yoe = static_cast<unsigned>(yy - era * 400);
        const unsigned mm = static_cast<unsigned>(m);
        const unsigned doy = (153 * (mm > 2 ? mm - 3 : mm + 9) + 2) / 5 + static_cast<unsigned>(d) - 1;
        const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + static_cast<int64_t>(doe) - 719468;
    }

    static Date FromSerial(int64_t z)
    {
        z += 719468;
        const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
        const unsigned doe = static_cast<unsigned>(z - era * 146097);
        const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        const int64_t yy = static_cast<int64_t>(yoe) + era * 400;
        const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        const unsigned mp = (5 * doy + 2) / 153;
        const unsigned dd = doy - (153 * mp + 2) / 5 + 1;
        const unsigned mm = mp < 10 ? mp + 3 : mp - 9;
        return Date(static_cast<int>(yy + (mm <= 2 ? 1 : 0)), static_cast<int>(mm), static_cast<int>(dd));
    }

    // 0 = Chủ nhật, 1 = Thứ Hai ... 6 = Thứ Bảy.
    int DayOfWeek() const
    {
        const int64_t s = ToSerial();             // 1970-01-01 là Thứ Năm (4)
        return static_cast<int>(((s % 7) + 7 + 4) % 7);
    }

    Date AddDays(int64_t n) const { return FromSerial(ToSerial() + n); }

    // Cộng tháng, kẹp về cuối tháng nếu cần (31/01 + 1 tháng = 28 hoặc 29/02).
    Date AddMonths(int n) const
    {
        int64_t total = static_cast<int64_t>(y) * 12 + (m - 1) + n;
        int64_t ny = total >= 0 ? total / 12 : (total - 11) / 12;
        int nm = static_cast<int>(total - ny * 12) + 1;
        int nd = d;
        const int dim = DaysInMonth(static_cast<int>(ny), nm);
        if (nd > dim)
            nd = dim;
        return Date(static_cast<int>(ny), nm, nd);
    }

    Date FirstOfMonth() const { return Date(y, m, 1); }
    Date LastOfMonth() const { return Date(y, m, DaysInMonth(y, m)); }

    friend bool operator==(const Date& a, const Date& b) { return std::tie(a.y, a.m, a.d) == std::tie(b.y, b.m, b.d); }
    friend bool operator!=(const Date& a, const Date& b) { return !(a == b); }
    friend bool operator<(const Date& a, const Date& b) { return std::tie(a.y, a.m, a.d) < std::tie(b.y, b.m, b.d); }
    friend bool operator<=(const Date& a, const Date& b) { return !(b < a); }
    friend bool operator>(const Date& a, const Date& b) { return b < a; }
    friend bool operator>=(const Date& a, const Date& b) { return !(a < b); }
};

} // namespace one
