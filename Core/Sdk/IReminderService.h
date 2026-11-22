#pragma once
// Nhắc nhở dùng chung (bảng core_reminders). Module đăng ký/xóa theo refKey của riêng nó;
// Upsert là idempotent nên module có thể đồng bộ lại toàn bộ bất cứ lúc nào.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include "Date.h"
#include "ViewTypes.h"

namespace one {

enum class ReminderKind { Once, Daily, Weekly, Monthly, BeforeDue };

struct ReminderSpec {
    std::wstring refKey;                 // duy nhất trong module, ví dụ L"item:ms-ram:due"
    std::wstring title, message;
    ReminderKind kind = ReminderKind::Once;
    Date         date;                   // Once/BeforeDue: ngày đích; Monthly: lấy ngày trong tháng
    int          minuteOfDay = 9 * 60;   // 21:00 -> 1260
    uint8_t      weekdays = 0;           // Weekly: bit0 = Thứ Hai ... bit6 = Chủ nhật
    int          leadDays = 0;           // BeforeDue: nhắc trước N ngày
    std::optional<OpenTarget> onClick;
    bool         enabled = true;
};

// Thông tin lõi đưa cho module ngay trước khi bắn nhắc nhở (IModule::OnReminderDue).
struct ReminderInfo {
    std::wstring refKey, title, message;
    Date         fireDate;
};

class IReminderService {
public:
    virtual ~IReminderService() = default;
    virtual void Upsert(const ReminderSpec& spec) = 0;
    virtual void Remove(std::wstring_view refKey) = 0;
    virtual void RemoveByPrefix(std::wstring_view prefix) = 0;
};

} // namespace one
