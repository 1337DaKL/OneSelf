#pragma once
// Kiểu dữ liệu module Học tập (không phụ thuộc MFC).

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/Date.h"

namespace study {

using one::Date;

inline constexpr wchar_t kModuleId[] = L"study";

struct Subject {
    int64_t            id = 0;
    std::wstring       uid, name;
    int64_t            color = 0x1A73E8;
    std::optional<int> dailyGoal;   // phút/ngày
    bool               archived = false;
};

struct Session {
    int64_t      id = 0;
    std::wstring uid;
    Date         date;
    int64_t      subjectId = 0;
    int          seconds = 0;   // thời gian học, tính bằng giây (học 1 giây cũng là học)
    std::wstring note;
    std::optional<int> startMinute;   // giờ bắt đầu học, tính bằng phút từ 0h (0..1439); trống = không rõ
};

// Thời gian học theo từng giờ trong ngày (0..23).
struct HourStats {
    int seconds[24] = {};
    int unknownSeconds = 0;   // buổi học chưa ghi giờ bắt đầu
    int sessions = 0;         // số buổi có giờ bắt đầu
};

enum class TotalMode { Sum, Average, IeltsBand, Manual };

struct Skill {
    int64_t               id = 0;
    std::wstring          key;        // id ngắn trong một kỳ thi ("listening"); uid DB = "<exam>.<key>"
    std::wstring          name;
    double                min = 0, max = 100, step = 1;
    std::optional<double> target;
};

struct Exam {
    int64_t                id = 0;
    std::wstring           uid, name;
    std::optional<int64_t> subjectId;
    TotalMode              mode = TotalMode::Sum;
    double                 totalMin = 0, totalMax = 100, totalStep = 1;
    std::optional<double>  target;
    std::optional<Date>    targetDate;
    std::wstring           description;
    bool                   archived = false;
    std::vector<Skill>     skills;
};

enum class AttemptKind { Mock, Official };

struct Attempt {
    int64_t                   id = 0;
    std::wstring              uid;
    int64_t                   examId = 0;
    Date                      date;
    AttemptKind               kind = AttemptKind::Mock;
    std::optional<double>     totalOverride;   // khi chỉ biết điểm tổng
    std::wstring              source, note;
    std::map<int64_t, double> scores;          // skillId -> điểm
};

struct StreakInfo {
    int  current = 0;        // số ngày có học trong chuỗi hiện tại
    int  best = 0;
    int  todaySeconds = 0;
    bool studiedToday = false;
    int  missedNow = 0;      // số ngày đã bỏ liên tiếp tính đến hôm qua
};

// ---- tiện ích
const char*   ModeCode(TotalMode m);
TotalMode     ParseMode(std::string_view s, bool* ok = nullptr);
std::wstring  ModeLabel(TotalMode m);
const char*   KindCode(AttemptKind k);
AttemptKind   ParseKind(std::string_view s, bool* ok = nullptr);
std::wstring  KindLabel(AttemptKind k);
std::wstring  FormatScore(double v);
std::wstring  FormatClock(int minuteOfDay);            // "20:30"
std::optional<int> ParseClock(std::wstring_view s);   // "20:30", "20h30", "8h", "20" -> phút từ 0h
std::wstring  FormatDuration(int seconds);           // "1h30p05s", "12p", "45s"
// Trả số giây. Nhận: "90" (= 90 phút), "45p", "30s", "1p30s", "1h30" (= 1h30 phút), "1h30p10s", "1:30" (h:mm), "1:30:15" (h:mm:ss), "2h".
std::optional<int>    ParseDuration(std::wstring_view s);
std::optional<double> ParseScore(std::wstring_view s);     // "6,5" / "6.5"

// Làm tròn band IELTS: phần lẻ < .25 -> xuống .0; < .75 -> .5; còn lại -> lên 1.
double IeltsRound(double average);
// Tổng điểm theo cách tính của kỳ thi; nullopt nếu thiếu điểm kỹ năng (trừ khi có totalOverride).
std::optional<double> ComputeTotal(const Exam& exam, const Attempt& attempt);
// Điểm phải nằm trong [min, max] và là bội của step (tính từ min).
bool ValidScore(double v, double min, double max, double step);

// Chuỗi ngày học: một ngày "có học" khi tổng giây >= minSeconds; bỏ quá maxMissed ngày liên tiếp thì đứt.
// Hôm nay chưa học không làm đứt chuỗi (ngày chưa kết thúc).
StreakInfo ComputeStreak(const std::map<int64_t, int>& secondsBySerial, const Date& today, int maxMissed,
                         int minSeconds);

} // namespace study
