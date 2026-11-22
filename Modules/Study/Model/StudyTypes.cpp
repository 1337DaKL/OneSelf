#include "pch.h"
#include "Modules/Study/Model/StudyTypes.h"
#include <cmath>
#include <cwctype>

namespace study {

const char* ModeCode(TotalMode m)
{
    switch (m) {
    case TotalMode::Average:   return "average";
    case TotalMode::IeltsBand: return "ielts_band";
    case TotalMode::Manual:    return "manual";
    default:                   return "sum";
    }
}

TotalMode ParseMode(std::string_view s, bool* ok)
{
    if (ok) *ok = true;
    if (s == "sum") return TotalMode::Sum;
    if (s == "average") return TotalMode::Average;
    if (s == "ielts_band") return TotalMode::IeltsBand;
    if (s == "manual") return TotalMode::Manual;
    if (ok) *ok = false;
    return TotalMode::Sum;
}

std::wstring ModeLabel(TotalMode m)
{
    switch (m) {
    case TotalMode::Average:   return L"Trung bình các kỹ năng";
    case TotalMode::IeltsBand: return L"Band IELTS (trung bình, làm tròn .5)";
    case TotalMode::Manual:    return L"Chỉ nhập điểm tổng";
    default:                   return L"Cộng các kỹ năng";
    }
}

const char* KindCode(AttemptKind k)
{
    return k == AttemptKind::Official ? "official" : "mock";
}

AttemptKind ParseKind(std::string_view s, bool* ok)
{
    if (ok) *ok = true;
    if (s == "official") return AttemptKind::Official;
    if (s == "mock") return AttemptKind::Mock;
    if (ok) *ok = false;
    return AttemptKind::Mock;
}

std::wstring KindLabel(AttemptKind k)
{
    return k == AttemptKind::Official ? L"Thi thật" : L"Thi thử";
}

std::wstring FormatScore(double v)
{
    wchar_t buf[32];
    swprintf_s(buf, L"%g", std::round(v * 100) / 100);
    return buf;
}

std::wstring FormatClock(int minuteOfDay)
{
    wchar_t buf[16];
    swprintf_s(buf, L"%02d:%02d", (minuteOfDay / 60) % 24, minuteOfDay % 60);
    return buf;
}

std::optional<int> ParseClock(std::wstring_view s)
{
    int part[2] = { 0, 0 }, n = 0;
    bool inNum = false;
    for (wchar_t c : s) {
        if (c >= L'0' && c <= L'9') {
            if (n > 1)
                return std::nullopt;
            part[n] = part[n] * 10 + (c - L'0');
            if (part[n] > 99)
                return std::nullopt;
            inNum = true;
        } else if (c == L':' || c == L'h' || c == L'H' || c == L'g' || c == L'G') {
            if (!inNum || n > 0)
                return std::nullopt;
            ++n;
            inNum = false;
        } else if (c != L' ') {
            return std::nullopt;
        }
    }
    if (!inNum && n == 0)
        return std::nullopt;
    if (part[0] > 23 || part[1] > 59)
        return std::nullopt;
    return part[0] * 60 + part[1];
}

std::wstring FormatDuration(int seconds)
{
    if (seconds < 0)
        seconds = 0;
    const int h = seconds / 3600, m = (seconds / 60) % 60, s = seconds % 60;
    wchar_t buf[48];
    if (h > 0) {
        if (m == 0 && s == 0)
            swprintf_s(buf, L"%dh", h);
        else if (s == 0)
            swprintf_s(buf, L"%dh%02dp", h, m);
        else
            swprintf_s(buf, L"%dh%02dp%02ds", h, m, s);
    } else if (m > 0) {
        if (s == 0)
            swprintf_s(buf, L"%dp", m);
        else
            swprintf_s(buf, L"%dp%02ds", m, s);
    } else {
        swprintf_s(buf, L"%ds", s);
    }
    return buf;
}

std::optional<int> ParseDuration(std::wstring_view input)
{
    std::wstring s;
    for (wchar_t ch : input)
        if (!std::iswspace(ch))
            s += static_cast<wchar_t>(std::towlower(ch));
    if (s.empty())
        return std::nullopt;
    auto replaceAll = [&](const wchar_t* from, const wchar_t* to) {
        const std::wstring f(from), t(to);
        for (size_t p = 0; (p = s.find(f, p)) != std::wstring::npos; p += t.size())
            s.replace(p, f.size(), t);
    };
    // chuẩn hóa từ đầy đủ -> chữ cái đơn vị: h (giờ), p (phút), s (giây)
    replaceAll(L"giờ", L"h");
    replaceAll(L"gio", L"h");
    replaceAll(L"phút", L"p");
    replaceAll(L"phut", L"p");
    replaceAll(L"giây", L"s");
    replaceAll(L"giay", L"s");
    replaceAll(L"ph", L"p");
    replaceAll(L"m", L"p");
    replaceAll(L"g", L"h");

    constexpr int kMax = 24 * 3600;
    auto number = [](const std::wstring& t, long long& out) {
        if (t.empty() || t.size() > 6)
            return false;
        out = 0;
        for (wchar_t c : t) {
            if (c < L'0' || c > L'9')
                return false;
            out = out * 10 + (c - L'0');
        }
        return true;
    };
    auto finish = [&](long long total) -> std::optional<int> {
        return total > 0 && total <= kMax ? std::optional<int>(static_cast<int>(total)) : std::nullopt;
    };

    // Dạng đồng hồ: "1:30" = giờ:phút, "1:30:15" = giờ:phút:giây
    if (s.find(L':') != std::wstring::npos) {
        std::vector<long long> parts;
        size_t pos = 0;
        while (pos <= s.size()) {
            size_t e = s.find(L':', pos);
            if (e == std::wstring::npos)
                e = s.size();
            long long v = 0;
            if (!number(s.substr(pos, e - pos), v))
                return std::nullopt;
            parts.push_back(v);
            pos = e + 1;
        }
        if (parts.size() < 2 || parts.size() > 3 || parts[1] >= 60 || (parts.size() == 3 && parts[2] >= 60))
            return std::nullopt;
        return finish(parts[0] * 3600 + parts[1] * 60 + (parts.size() == 3 ? parts[2] : 0));
    }

    // Dạng đơn vị: dãy (số, đơn vị?) với đơn vị giảm dần h > p > s; số trần đầu tiên = phút,
    // số trần theo sau một đơn vị = đơn vị nhỏ hơn kế tiếp ("1h30" = 1h30p, "1p30" = 1p30s).
    long long total = 0;
    int lastRank = 3;            // 2 = giờ, 1 = phút, 0 = giây
    bool first = true;
    size_t i = 0;
    while (i < s.size()) {
        size_t j = i;
        while (j < s.size() && s[j] >= L'0' && s[j] <= L'9')
            ++j;
        long long v = 0;
        if (!number(s.substr(i, j - i), v))
            return std::nullopt;
        int rank;
        if (j < s.size()) {
            const wchar_t u = s[j];
            rank = u == L'h' ? 2 : u == L'p' ? 1 : u == L's' ? 0 : -1;
            if (rank < 0)
                return std::nullopt;
            ++j;
        } else {
            rank = first ? 1 : lastRank - 1;
        }
        if (rank < 0 || rank >= lastRank)
            return std::nullopt;
        if (!first && rank < 2 && v >= 60)
            return std::nullopt;   // phút/giây đi sau đơn vị lớn hơn phải < 60
        total += v * (rank == 2 ? 3600 : rank == 1 ? 60 : 1);
        lastRank = rank;
        first = false;
        i = j;
    }
    return finish(total);
}

std::optional<double> ParseScore(std::wstring_view input)
{
    std::wstring s(input);
    for (auto& ch : s)
        if (ch == L',')
            ch = L'.';
    const size_t a = s.find_first_not_of(L" \t"), b = s.find_last_not_of(L" \t");
    if (a == std::wstring::npos)
        return std::nullopt;
    s = s.substr(a, b - a + 1);
    wchar_t* end = nullptr;
    const double v = std::wcstod(s.c_str(), &end);
    if (!end || *end != L'\0')
        return std::nullopt;
    return v;
}

double IeltsRound(double average)
{
    const double whole = std::floor(average);
    const double frac = average - whole;
    if (frac < 0.25 - 1e-9) return whole;
    if (frac < 0.75 - 1e-9) return whole + 0.5;
    return whole + 1.0;
}

bool ValidScore(double v, double min, double max, double step)
{
    if (v < min - 1e-9 || v > max + 1e-9)
        return false;
    if (step <= 0)
        return true;
    const double k = (v - min) / step;
    return std::fabs(k - std::round(k)) < 1e-6;
}

std::optional<double> ComputeTotal(const Exam& exam, const Attempt& attempt)
{
    if (attempt.totalOverride)
        return attempt.totalOverride;
    if (exam.mode == TotalMode::Manual || exam.skills.empty())
        return std::nullopt;
    double sum = 0;
    for (const auto& s : exam.skills) {
        auto f = attempt.scores.find(s.id);
        if (f == attempt.scores.end())
            return std::nullopt;
        sum += f->second;
    }
    switch (exam.mode) {
    case TotalMode::Sum:       return sum;
    case TotalMode::Average:   return sum / exam.skills.size();
    case TotalMode::IeltsBand: return IeltsRound(sum / exam.skills.size());
    default:                   return std::nullopt;
    }
}

StreakInfo ComputeStreak(const std::map<int64_t, int>& seconds, const Date& today, int maxMissed, int minSeconds)
{
    StreakInfo info;
    const int64_t t = today.ToSerial();
    auto active = [&](int64_t day) {
        auto f = seconds.find(day);
        return f != seconds.end() && f->second >= (std::max)(1, minSeconds);
    };
    if (auto f = seconds.find(t); f != seconds.end())
        info.todaySeconds = f->second;
    info.studiedToday = active(t);

    // Số ngày bỏ liên tiếp tính đến hôm qua (để nhắc "bỏ thêm 1 ngày nữa là mất chuỗi").
    for (int64_t d = t - 1; d >= t - 3660 && !active(d); --d)
        ++info.missedNow;

    // Chuỗi hiện tại: đi lùi từ hôm nay (hoặc hôm qua nếu hôm nay chưa học — ngày chưa kết thúc).
    int gap = 0;
    for (int64_t d = info.studiedToday ? t : t - 1; d >= t - 3660; --d) {
        if (active(d)) {
            ++info.current;
            gap = 0;
        } else if (++gap > maxMissed) {
            break;
        }
    }

    // Chuỗi dài nhất trong toàn bộ dữ liệu.
    if (!seconds.empty()) {
        const int64_t first = seconds.begin()->first;
        int run = 0;
        gap = 0;
        for (int64_t d = first; d <= t; ++d) {
            if (active(d)) {
                ++run;
                gap = 0;
            } else if (d != t) {
                if (++gap > maxMissed)
                    run = 0;
            }
            info.best = (std::max)(info.best, run);
        }
    }
    info.best = (std::max)(info.best, info.current);
    return info;
}

} // namespace study
