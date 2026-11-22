#include "pch.h"
#include "Modules/Calendar/LunarCalendar.h"
#include <cmath>

// Thuật toán: Hồ Ngọc Đức, "Âm lịch Việt Nam" (https://www.informatik.uni-leipzig.de/~duc/amlich/).

namespace calendar {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kTz = 7.0;

long JdFromDate(int dd, int mm, int yy)
{
    const long a = (14 - mm) / 12;
    const long y = yy + 4800 - a;
    const long m = mm + 12 * a - 3;
    long jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
    if (jd < 2299161)
        jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - 32083;
    return jd;
}

one::Date JdToDate(long jd)
{
    long a, b, c;
    if (jd > 2299160) {
        a = jd + 32044;
        b = (4 * a + 3) / 146097;
        c = a - (b * 146097) / 4;
    } else {
        b = 0;
        c = jd + 32082;
    }
    const long d = (4 * c + 3) / 1461;
    const long e = c - (1461 * d) / 4;
    const long m = (5 * e + 2) / 153;
    const int day = static_cast<int>(e - (153 * m + 2) / 5 + 1);
    const int month = static_cast<int>(m + 3 - 12 * (m / 10));
    const int year = static_cast<int>(b * 100 + d - 4800 + m / 10);
    return one::Date(year, month, day);
}

double NewMoon(long k)
{
    const double T = k / 1236.85;
    const double T2 = T * T, T3 = T2 * T, dr = kPi / 180;
    double Jd1 = 2415020.75933 + 29.53058868 * k + 0.0001178 * T2 - 0.000000155 * T3;
    Jd1 += 0.00033 * std::sin((166.56 + 132.87 * T - 0.009173 * T2) * dr);
    const double M = 359.2242 + 29.10535608 * k - 0.0000333 * T2 - 0.00000347 * T3;
    const double Mpr = 306.0253 + 385.81691806 * k + 0.0107306 * T2 + 0.00001236 * T3;
    const double F = 21.2964 + 390.67050646 * k - 0.0016528 * T2 - 0.00000239 * T3;
    double C1 = (0.1734 - 0.000393 * T) * std::sin(M * dr) + 0.0021 * std::sin(2 * dr * M);
    C1 = C1 - 0.4068 * std::sin(Mpr * dr) + 0.0161 * std::sin(dr * 2 * Mpr);
    C1 = C1 - 0.0004 * std::sin(dr * 3 * Mpr);
    C1 = C1 + 0.0104 * std::sin(dr * 2 * F) - 0.0051 * std::sin(dr * (M + Mpr));
    C1 = C1 - 0.0074 * std::sin(dr * (M - Mpr)) + 0.0004 * std::sin(dr * (2 * F + M));
    C1 = C1 - 0.0004 * std::sin(dr * (2 * F - M)) - 0.0006 * std::sin(dr * (2 * F + Mpr));
    C1 = C1 + 0.0010 * std::sin(dr * (2 * F - Mpr)) + 0.0005 * std::sin(dr * (2 * Mpr + M));
    double deltat;
    if (T < -11)
        deltat = 0.001 + 0.000839 * T + 0.0002261 * T2 - 0.00000845 * T3 - 0.000000081 * T * T3;
    else
        deltat = -0.000278 + 0.000265 * T + 0.000262 * T2;
    return Jd1 + C1 - deltat;
}

double SunLongitude(double jdn)
{
    const double T = (jdn - 2451545.0) / 36525;
    const double T2 = T * T, dr = kPi / 180;
    const double M = 357.52910 + 35999.05030 * T - 0.0001559 * T2 - 0.00000048 * T * T2;
    const double L0 = 280.46645 + 36000.76983 * T + 0.0003032 * T2;
    double DL = (1.914600 - 0.004817 * T - 0.000014 * T2) * std::sin(dr * M);
    DL = DL + (0.019993 - 0.000101 * T) * std::sin(dr * 2 * M) + 0.000290 * std::sin(dr * 3 * M);
    double L = (L0 + DL) * dr;
    L = L - kPi * 2 * std::floor(L / (kPi * 2));
    return L;
}

long NewMoonDay(long k) { return static_cast<long>(std::floor(NewMoon(k) + 0.5 + kTz / 24)); }
int SunLong(long dayNumber) { return static_cast<int>(std::floor(SunLongitude(dayNumber - 0.5 - kTz / 24) / kPi * 6)); }

long LunarMonth11(int yy)
{
    const long off = JdFromDate(31, 12, yy) - 2415021;
    const long k = static_cast<long>(std::floor(off / 29.530588853));
    long nm = NewMoonDay(k);
    if (SunLong(nm) >= 9)
        nm = NewMoonDay(k - 1);
    return nm;
}

int LeapMonthOffset(long a11)
{
    const long k = static_cast<long>(std::floor((a11 - 2415021.076998695) / 29.530588853 + 0.5));
    int last = 0, i = 1;
    int arc = SunLong(NewMoonDay(k + i));
    do {
        last = arc;
        ++i;
        arc = SunLong(NewMoonDay(k + i));
    } while (arc != last && i < 14);
    return i - 1;
}
} // namespace

LunarDate SolarToLunar(const one::Date& d)
{
    const long dayNumber = JdFromDate(d.d, d.m, d.y);
    const long k = static_cast<long>(std::floor((dayNumber - 2415021.076998695) / 29.530588853));
    long monthStart = NewMoonDay(k + 1);
    if (monthStart > dayNumber)
        monthStart = NewMoonDay(k);
    long a11 = LunarMonth11(d.y), b11 = a11;
    int lunarYear;
    if (a11 >= monthStart) {
        lunarYear = d.y;
        a11 = LunarMonth11(d.y - 1);
    } else {
        lunarYear = d.y + 1;
        b11 = LunarMonth11(d.y + 1);
    }
    LunarDate l;
    l.day = static_cast<int>(dayNumber - monthStart + 1);
    const long diff = static_cast<long>(std::floor((monthStart - a11) / 29.0));
    l.month = static_cast<int>(diff + 11);
    if (b11 - a11 > 365) {
        const int leapDiff = LeapMonthOffset(a11);
        if (diff >= leapDiff) {
            l.month = static_cast<int>(diff + 10);
            if (diff == leapDiff)
                l.leap = true;
        }
    }
    if (l.month > 12)
        l.month -= 12;
    if (l.month >= 11 && diff < 4)
        lunarYear -= 1;
    l.year = lunarYear;
    return l;
}

one::Date LunarToSolar(int lunarDay, int lunarMonth, int lunarYear, bool leap)
{
    long a11, b11;
    if (lunarMonth < 11) {
        a11 = LunarMonth11(lunarYear - 1);
        b11 = LunarMonth11(lunarYear);
    } else {
        a11 = LunarMonth11(lunarYear);
        b11 = LunarMonth11(lunarYear + 1);
    }
    const long k = static_cast<long>(std::floor(0.5 + (a11 - 2415021.076998695) / 29.530588853));
    long off = lunarMonth - 11;
    if (off < 0)
        off += 12;
    if (b11 - a11 > 365) {
        const int leapOff = LeapMonthOffset(a11);
        int leapMonth = leapOff - 2;
        if (leapMonth < 0)
            leapMonth += 12;
        if (leap && lunarMonth != leapMonth)
            return one::Date();
        if (leap || off >= leapOff)
            off += 1;
    } else if (leap) {
        return one::Date();
    }
    const long monthStart = NewMoonDay(k + off);
    return JdToDate(monthStart + lunarDay - 1);
}

std::wstring CanChiYear(int y)
{
    static const wchar_t* can[] = { L"Giáp", L"Ất", L"Bính", L"Đinh", L"Mậu", L"Kỷ", L"Canh", L"Tân", L"Nhâm", L"Quý" };
    static const wchar_t* chi[] = { L"Tý", L"Sửu", L"Dần", L"Mão", L"Thìn", L"Tỵ", L"Ngọ", L"Mùi", L"Thân", L"Dậu", L"Tuất", L"Hợi" };
    return std::wstring(can[(y + 6) % 10]) + L" " + chi[(y + 8) % 12];
}

std::wstring LunarText(const LunarDate& l)
{
    return std::to_wstring(l.day) + L"/" + std::to_wstring(l.month) + (l.leap ? L" (nhuận)" : L"") + L" năm " +
           CanChiYear(l.year);
}

} // namespace calendar
