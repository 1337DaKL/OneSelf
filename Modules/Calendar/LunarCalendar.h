#pragma once
// Âm lịch Việt Nam (múi giờ +7) — thuật toán thiên văn của Hồ Ngọc Đức (đổi dương <-> âm, tháng nhuận).

#include <string>
#include "Core/Sdk/Date.h"

namespace calendar {

struct LunarDate {
    int  day = 0, month = 0, year = 0;
    bool leap = false;
};

LunarDate SolarToLunar(const one::Date& d);
// Trả Date không hợp lệ nếu ngày âm không tồn tại (ví dụ tháng nhuận không có trong năm đó).
one::Date LunarToSolar(int lunarDay, int lunarMonth, int lunarYear, bool leap = false);

std::wstring CanChiYear(int lunarYear);     // "Bính Ngọ"
std::wstring LunarText(const LunarDate& l); // "15/8 (nhuận) năm Bính Ngọ"

} // namespace calendar
