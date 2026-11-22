#pragma once
// Chia thời gian thành các kỳ (ngày / tuần / tháng / năm) cho màn hình thống kê của module.
// Tuần bắt đầu từ Thứ Hai.

#include <string>
#include <vector>
#include "Date.h"

namespace one {

enum class PeriodKind { Day, Week, Month, Year };

struct PeriodRange {
    Date         from, to;      // bao gồm cả hai đầu
    std::wstring label;         // nhãn ngắn cho trục biểu đồ: "20/11", "T2 16/11", "11/2026", "2026"
    std::wstring title;         // nhãn đầy đủ cho bảng: "Thứ Sáu 20/11/2026", "Tuần 16/11 – 22/11/2026"...
};

inline const wchar_t* PeriodKindName(PeriodKind k)
{
    switch (k) {
    case PeriodKind::Day:   return L"Theo ngày";
    case PeriodKind::Week:  return L"Theo tuần";
    case PeriodKind::Month: return L"Theo tháng";
    case PeriodKind::Year:  return L"Theo năm";
    }
    return L"";
}

// Số kỳ mặc định hiển thị cho mỗi loại.
inline int DefaultPeriodCount(PeriodKind k)
{
    switch (k) {
    case PeriodKind::Day:   return 30;
    case PeriodKind::Week:  return 12;
    case PeriodKind::Month: return 12;
    case PeriodKind::Year:  return 5;
    }
    return 12;
}

inline PeriodRange PeriodContaining(PeriodKind k, const Date& d)
{
    wchar_t buf[64];
    PeriodRange r;
    switch (k) {
    case PeriodKind::Day: {
        static const wchar_t* const days[] = { L"Chủ nhật", L"Thứ Hai", L"Thứ Ba", L"Thứ Tư",
                                               L"Thứ Năm", L"Thứ Sáu", L"Thứ Bảy" };
        r.from = r.to = d;
        swprintf_s(buf, L"%02d/%02d", d.d, d.m);
        r.label = buf;
        r.title = std::wstring(days[d.DayOfWeek()]) + L" " + d.ToDisplay();
        break;
    }
    case PeriodKind::Week: {
        r.from = d.AddDays(-((d.DayOfWeek() + 6) % 7));
        r.to = r.from.AddDays(6);
        swprintf_s(buf, L"%02d/%02d", r.from.d, r.from.m);
        r.label = buf;
        swprintf_s(buf, L"Tuần %02d/%02d – %02d/%02d/%04d", r.from.d, r.from.m, r.to.d, r.to.m, r.to.y);
        r.title = buf;
        break;
    }
    case PeriodKind::Month:
        r.from = d.FirstOfMonth();
        r.to = d.LastOfMonth();
        swprintf_s(buf, L"%02d/%04d", d.m, d.y);
        r.label = buf;
        r.title = L"Tháng " + r.label;
        break;
    case PeriodKind::Year:
        r.from = Date(d.y, 1, 1);
        r.to = Date(d.y, 12, 31);
        r.label = std::to_wstring(d.y);
        r.title = L"Năm " + r.label;
        break;
    }
    return r;
}

// `count` kỳ gần nhất, kỳ cũ nhất trước, kỳ cuối chứa `today`.
inline std::vector<PeriodRange> RecentPeriods(PeriodKind k, const Date& today, int count)
{
    std::vector<PeriodRange> v;
    PeriodRange cur = PeriodContaining(k, today);
    for (int i = 0; i < count; ++i) {
        v.push_back(cur);
        cur = PeriodContaining(k, cur.from.AddDays(-1));
    }
    std::reverse(v.begin(), v.end());
    return v;
}

} // namespace one
