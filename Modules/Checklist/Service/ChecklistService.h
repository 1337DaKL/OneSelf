#pragma once
// Checklist theo ngày: các việc lặp lại (hằng ngày / theo thứ / một lần), đánh dấu xong theo từng ngày,
// nhắc buổi sáng + cảnh báo buổi tối + nhắc từng việc khi tới hạn trong ngày.

#include <map>
#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"

namespace checklist {

using one::Date;

inline constexpr wchar_t kModuleId[] = L"checklist";

enum class Repeat { Daily, Weekly, Once };

struct Item {
    int64_t            id = 0;
    std::wstring       uid, title, note;
    Repeat             repeat = Repeat::Daily;
    uint8_t            weekdays = 0x7F;     // bit0 = Thứ Hai ... bit6 = Chủ nhật (Weekly)
    Date               onceDate;            // Once
    std::optional<int> dueMinute;           // hạn trong ngày (phút từ 0h), không có = cả ngày
    bool               active = true;
    Date               startDate;           // ngày bắt đầu tính thống kê
    int64_t            sortOrder = 0;
};

struct DayEntry {
    Item         item;
    bool         scheduled = false;   // việc có áp dụng cho ngày này không
    bool         checked = false;
    std::wstring checkedAt;
};

struct DayStat {
    int total = 0, done = 0;
};

struct ItemPeriodStat {
    Item item;
    int  scheduled = 0, done = 0;   // số ngày phải làm / số ngày đã xong trong khoảng
};

// ---- tiện ích
bool         IsScheduled(const Item& it, const Date& d);   // không xét active/startDate
std::wstring RepeatText(const Item& it);
std::wstring FormatHm(int minute);                           // 450 -> "07:30"
std::optional<int> ParseHm(const std::wstring& s);           // "7:30", "07:30", "21h", "21h30"
const char*  RepeatCode(Repeat r);
std::optional<Repeat> RepeatFromCode(const std::string& s);

class ChecklistService {
public:
    explicit ChecklistService(one::ICoreServices& core);
    one::ICoreServices& Core() { return core_; }

    // ---- Việc
    std::vector<Item>   Items(bool includeInactive = true);
    std::optional<Item> Get(int64_t id);
    std::optional<Item> FindByUid(const std::wstring& uid);
    int64_t Save(Item it);                       // id == 0 -> thêm mới (gán uid nếu trống)
    void    Delete(int64_t id);
    void    Move(int64_t id, int delta);

    // ---- Theo ngày
    std::vector<DayEntry> Day(const Date& d);    // việc áp dụng trước (theo thứ tự), sau đó việc khác
    void    SetChecked(int64_t itemId, const Date& d, bool checked);
    std::map<int64_t, DayStat> Stats(const Date& from, const Date& to);   // serial -> thống kê
    DayStat Sum(const Date& from, const Date& to);   // cộng dồn (chỉ tính tới hôm nay)
    std::vector<ItemPeriodStat> ItemStats(const Date& from, const Date& to);
    int     PerfectStreak();                     // số ngày liên tiếp xong 100% (tính tới hôm nay/hôm qua)

    // ---- Cài đặt + nhắc nhở
    bool MorningEnabled();
    int  MorningMinute();
    bool EveningEnabled();
    int  EveningMinute();
    bool ItemRemindersEnabled();
    void SyncReminders();
    // Nội dung thông báo; false = không cần nhắc (không có việc / đã xong hết / việc đã xong).
    bool BuildReminder(const std::wstring& refKey, const Date& day, std::wstring& title, std::wstring& message);

    // ---- Dùng cho nhập JSON
    void ClearAll();
    void Check(int64_t itemId, const Date& d, const std::wstring& checkedAt);

private:
    void Validate(const Item& it);
    void Publish(const char* topic, one::Json payload);

    one::ICoreServices& core_;
};

} // namespace checklist
