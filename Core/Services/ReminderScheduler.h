#pragma once
// Bộ bắn nhắc nhở: đọc core_reminders, tính lần nhắc kế tiếp (next_fire_at), bắn thông báo khi tới giờ.
// Lõi gọi Tick() mỗi 30 giây (timer của cửa sổ chính) và ngay sau khi khởi động.
//
// Nhắc bị lỡ (app tắt / máy ngủ) được bắn bù một lần nếu chưa quá kCatchUpMinutes.

#include <optional>
#include <string>
#include "Core/Sdk/Date.h"
#include "Core/Sdk/IReminderService.h"

namespace one {

class CoreHost;

// Thời điểm theo giờ máy, độ chính xác phút.
struct LocalTime {
    Date date;
    int  minute = 0;   // 0..1439

    static LocalTime Now();
    static std::optional<LocalTime> Parse(const std::wstring& s);   // "YYYY-MM-DD HH:MM"
    std::wstring Format() const;
    int64_t      Serial() const { return date.ToSerial() * 1440 + minute; }
    LocalTime    AddMinutes(int64_t m) const;
};

struct ReminderRule {
    ReminderKind kind = ReminderKind::Once;
    Date         date;
    int          minuteOfDay = 9 * 60;
    uint8_t      weekdays = 0;   // bit0 = Thứ Hai ... bit6 = Chủ nhật
    int          leadDays = 0;
};

// Lần nhắc đầu tiên SAU thời điểm `after` (không tính đúng bằng). nullopt = không còn lần nào.
std::optional<LocalTime> NextOccurrence(const ReminderRule& rule, const LocalTime& after);

class ReminderScheduler {
public:
    static constexpr int kCatchUpMinutes = 18 * 60;

    explicit ReminderScheduler(CoreHost& core) : core_(core) {}
    // Trả số nhắc nhở đã bắn.
    int Tick(const LocalTime& now);

private:
    CoreHost& core_;
};

} // namespace one
