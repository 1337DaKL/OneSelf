#pragma once
// Lịch & ngày đặc biệt: sự kiện một lần, hằng năm theo dương lịch hoặc âm lịch; nhắc trước N ngày.

#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"
#include "Core/Sdk/DataPort.h"

namespace calendar {

using one::Date;
inline constexpr wchar_t kModuleId[] = L"calendar";

enum class EventKind { Once, Yearly, LunarYearly };

struct SpecialDay {
    int64_t      id = 0;
    std::wstring uid, title, category, note;
    EventKind    kind = EventKind::Yearly;
    Date         date;                  // Once / Yearly: ngày dương; LunarYearly: ngày dương gốc (tham khảo)
    int          lunarDay = 0, lunarMonth = 0;
    int          remindDays = 3;        // nhắc trước N ngày (0 = chỉ nhắc đúng ngày)
    int64_t      color = 0xD93025;
};

struct Occurrence {
    SpecialDay ev;
    Date       date;
    int        years = 0;   // số năm kể từ ngày gốc (sinh nhật thứ..., kỷ niệm ... năm)
};

class CalendarService {
public:
    explicit CalendarService(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    std::vector<SpecialDay> All();
    std::optional<SpecialDay> Get(int64_t id);
    int64_t Save(SpecialDay e);
    void    Delete(int64_t id);

    std::optional<Date>     NextOccurrence(const SpecialDay& e, const Date& from);
    std::vector<Occurrence> Between(const Date& from, const Date& to);
    void SyncReminders();

    void      ImportJson(const one::Json& data, const one::ImportOptions& opt, one::ImportReport& rep);
    one::Json ExportJson();

private:
    std::optional<Date> OccurrenceInYear(const SpecialDay& e, int year);
    one::ICoreServices& core_;
};

const char*  KindCode(EventKind k);
std::wstring KindText(EventKind k);

} // namespace calendar
