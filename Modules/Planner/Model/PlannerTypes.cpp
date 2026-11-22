#include "pch.h"
#include "Modules/Planner/Model/PlannerTypes.h"

namespace planner {

const char* PrecisionCode(DatePrecision p)
{
    switch (p) {
    case DatePrecision::Month:   return "month";
    case DatePrecision::Quarter: return "quarter";
    case DatePrecision::Year:    return "year";
    default:                     return "day";
    }
}

DatePrecision ParsePrecision(std::string_view code)
{
    if (code == "month") return DatePrecision::Month;
    if (code == "quarter") return DatePrecision::Quarter;
    if (code == "year") return DatePrecision::Year;
    return DatePrecision::Day;
}

std::wstring PrecisionLabel(DatePrecision p)
{
    switch (p) {
    case DatePrecision::Month:   return L"Tháng";
    case DatePrecision::Quarter: return L"Quý";
    case DatePrecision::Year:    return L"Năm";
    default:                     return L"Ngày";
    }
}

DateValue NormalizeStart(DateValue v)
{
    if (!v.date)
        return v;
    Date& d = *v.date;
    switch (v.precision) {
    case DatePrecision::Month:   d = Date(d.y, d.m, 1); break;
    case DatePrecision::Quarter: d = Date(d.y, ((d.m - 1) / 3) * 3 + 1, 1); break;
    case DatePrecision::Year:    d = Date(d.y, 1, 1); break;
    default: break;
    }
    return v;
}

DateValue NormalizeDue(DateValue v)
{
    if (!v.date)
        return v;
    Date& d = *v.date;
    switch (v.precision) {
    case DatePrecision::Month:   d = Date(d.y, d.m, Date::DaysInMonth(d.y, d.m)); break;
    case DatePrecision::Quarter: {
        const int m = ((d.m - 1) / 3) * 3 + 3;
        d = Date(d.y, m, Date::DaysInMonth(d.y, m));
        break;
    }
    case DatePrecision::Year:    d = Date(d.y, 12, 31); break;
    default: break;
    }
    return v;
}

std::wstring FormatDate(const DateValue& v)
{
    if (!v.date)
        return L"";
    const Date& d = *v.date;
    wchar_t buf[32];
    switch (v.precision) {
    case DatePrecision::Month:   swprintf_s(buf, L"%02d/%04d", d.m, d.y); break;
    case DatePrecision::Quarter: swprintf_s(buf, L"Q%d/%04d", (d.m - 1) / 3 + 1, d.y); break;
    case DatePrecision::Year:    swprintf_s(buf, L"%04d", d.y); break;
    default:                     return d.ToDisplay();
    }
    return buf;
}

std::wstring FormatRange(const DateValue& start, const DateValue& due)
{
    if (start.date && due.date)
        return FormatDate(start) + L" – " + FormatDate(due);
    if (due.date)
        return L"hạn " + FormatDate(due);
    if (start.date)
        return L"từ " + FormatDate(start);
    return L"";
}

DateValue ShiftMonths(const DateValue& v, int months, bool isDue)
{
    if (!v.date || months == 0)
        return v;
    DateValue r = v;
    r.date = v.date->AddMonths(months);
    if (v.precision != DatePrecision::Day)
        return isDue ? NormalizeDue(r) : NormalizeStart(r);
    // Hạn đang là ngày cuối tháng thì giữ cuối tháng (30/9 + 1 tháng = 31/10).
    if (isDue && *v.date == v.date->LastOfMonth())
        r.date = r.date->LastOfMonth();
    return r;
}

std::optional<DateValue> ParseJsonDate(std::string_view s, bool isDue)
{
    auto digits = [&](size_t pos, size_t len, int& out) {
        if (pos + len > s.size())
            return false;
        out = 0;
        for (size_t i = pos; i < pos + len; ++i) {
            if (s[i] < '0' || s[i] > '9')
                return false;
            out = out * 10 + (s[i] - '0');
        }
        return true;
    };
    DateValue v;
    int y = 0, m = 0, q = 0;
    if (s.size() == 10) {
        auto d = Date::Parse(s);
        if (!d)
            return std::nullopt;
        v.date = *d;
        v.precision = DatePrecision::Day;
        return v;
    }
    if (s.size() == 7 && s[4] == '-' && (s[5] == 'Q' || s[5] == 'q')) {
        if (!digits(0, 4, y) || !digits(6, 1, q) || q < 1 || q > 4 || y < 1)
            return std::nullopt;
        v.date = Date(y, (q - 1) * 3 + 1, 1);
        v.precision = DatePrecision::Quarter;
    } else if (s.size() == 7 && s[4] == '-') {
        if (!digits(0, 4, y) || !digits(5, 2, m) || m < 1 || m > 12 || y < 1)
            return std::nullopt;
        v.date = Date(y, m, 1);
        v.precision = DatePrecision::Month;
    } else if (s.size() == 4) {
        if (!digits(0, 4, y) || y < 1)
            return std::nullopt;
        v.date = Date(y, 1, 1);
        v.precision = DatePrecision::Year;
    } else {
        return std::nullopt;
    }
    return isDue ? NormalizeDue(v) : NormalizeStart(v);
}

std::string FormatJsonDate(const DateValue& v)
{
    if (!v.date)
        return {};
    const Date& d = *v.date;
    char buf[16];
    switch (v.precision) {
    case DatePrecision::Month:   sprintf_s(buf, "%04d-%02d", d.y, d.m); break;
    case DatePrecision::Quarter: sprintf_s(buf, "%04d-Q%d", d.y, (d.m - 1) / 3 + 1); break;
    case DatePrecision::Year:    sprintf_s(buf, "%04d", d.y); break;
    default:                     return d.ToIso();
    }
    return buf;
}

const char* CategoryCode(StatusCategory c)
{
    switch (c) {
    case StatusCategory::Doing:     return "doing";
    case StatusCategory::Done:      return "done";
    case StatusCategory::Deferred:  return "deferred";
    case StatusCategory::Cancelled: return "cancelled";
    default:                        return "todo";
    }
}

StatusCategory ParseCategory(std::string_view code)
{
    if (code == "doing") return StatusCategory::Doing;
    if (code == "done") return StatusCategory::Done;
    if (code == "deferred") return StatusCategory::Deferred;
    if (code == "cancelled") return StatusCategory::Cancelled;
    return StatusCategory::Todo;
}

} // namespace planner
