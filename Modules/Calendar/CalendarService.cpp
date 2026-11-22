#include "pch.h"
#include "Modules/Calendar/CalendarService.h"
#include "Modules/Calendar/LunarCalendar.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Color.h"
#include "Core/Sdk/Text.h"
#include <set>

namespace calendar {

const char* KindCode(EventKind k)
{
    switch (k) {
    case EventKind::Once:        return "once";
    case EventKind::Yearly:      return "yearly";
    case EventKind::LunarYearly: return "lunar";
    }
    return "yearly";
}

std::wstring KindText(EventKind k)
{
    switch (k) {
    case EventKind::Once:        return L"Một lần";
    case EventKind::Yearly:      return L"Hằng năm (dương lịch)";
    case EventKind::LunarYearly: return L"Hằng năm (âm lịch)";
    }
    return L"";
}

namespace {
EventKind KindFrom(const std::string& s)
{
    if (s == "once") return EventKind::Once;
    if (s == "lunar") return EventKind::LunarYearly;
    return EventKind::Yearly;
}
constexpr char kSelect[] =
    "SELECT id, uid, title, COALESCE(category,''), COALESCE(note,''), kind, event_date, lunar_day, lunar_month, "
    "remind_days, color FROM cal_events ";

SpecialDay Read(one::IStatement& st)
{
    SpecialDay e;
    e.id = st.GetInt64(0);
    e.uid = st.GetText(1);
    e.title = st.GetText(2);
    e.category = st.GetText(3);
    e.note = st.GetText(4);
    e.kind = KindFrom(st.GetUtf8(5));
    if (!st.IsNull(6))
        if (auto d = Date::Parse(st.GetUtf8(6)))
            e.date = *d;
    e.lunarDay = st.GetInt(7);
    e.lunarMonth = st.GetInt(8);
    e.remindDays = st.GetInt(9);
    e.color = st.GetInt64(10);
    return e;
}
} // namespace

std::vector<SpecialDay> CalendarService::All()
{
    std::vector<SpecialDay> v;
    auto st = core_.Db().Prepare(std::string(kSelect) + "ORDER BY id");
    while (st->Step())
        v.push_back(Read(*st));
    return v;
}

std::optional<SpecialDay> CalendarService::Get(int64_t id)
{
    auto st = core_.Db().Prepare(std::string(kSelect) + "WHERE id = ?1");
    st->Bind(1, id);
    if (st->Step())
        return Read(*st);
    return std::nullopt;
}

int64_t CalendarService::Save(SpecialDay e)
{
    if (e.title.empty())
        throw one::Error(L"Ngày đặc biệt cần có tên (ví dụ \"Sinh nhật mẹ\").");
    if (e.kind != EventKind::LunarYearly && !e.date.IsValid())
        throw one::Error(L"Ngày không hợp lệ.");
    if (e.kind == EventKind::LunarYearly && (e.lunarDay < 1 || e.lunarDay > 30 || e.lunarMonth < 1 || e.lunarMonth > 12))
        throw one::Error(L"Ngày âm lịch phải là ngày 1–30, tháng 1–12.");
    if (e.remindDays < 0 || e.remindDays > 60)
        throw one::Error(L"Số ngày nhắc trước phải từ 0 đến 60.");
    auto& db = core_.Db();
    const std::wstring now = one::NowIso();
    if (e.id == 0) {
        if (e.uid.empty())
            e.uid = one::NewUid();
        auto st = db.Prepare(
            "INSERT INTO cal_events(uid, title, category, note, kind, event_date, lunar_day, lunar_month, remind_days, color, "
            "created_at, updated_at) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?11)");
        st->Bind(1, e.uid).Bind(2, e.title).Bind(3, e.category).Bind(4, e.note).BindUtf8(5, KindCode(e.kind))
            .BindDate(6, e.date).Bind(7, e.lunarDay).Bind(8, e.lunarMonth).Bind(9, e.remindDays).Bind(10, e.color).Bind(11, now);
        st->Step();
        e.id = db.LastInsertId();
    } else {
        auto st = db.Prepare(
            "UPDATE cal_events SET title = ?2, category = ?3, note = ?4, kind = ?5, event_date = ?6, lunar_day = ?7, "
            "lunar_month = ?8, remind_days = ?9, color = ?10, updated_at = ?11 WHERE id = ?1");
        st->Bind(1, e.id).Bind(2, e.title).Bind(3, e.category).Bind(4, e.note).BindUtf8(5, KindCode(e.kind))
            .BindDate(6, e.date).Bind(7, e.lunarDay).Bind(8, e.lunarMonth).Bind(9, e.remindDays).Bind(10, e.color).Bind(11, now);
        st->Step();
    }
    core_.History().Record(L"event", e.uid, one::ChangeAction::Update, L"", L"", e.title);
    core_.Events().Publish({ "calendar.changed", L"", one::Json::object() });
    SyncReminders();
    return e.id;
}

void CalendarService::Delete(int64_t id)
{
    auto e = Get(id);
    if (!e)
        return;
    auto st = core_.Db().Prepare("DELETE FROM cal_events WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.Reminders().RemoveByPrefix(L"event:" + e->uid + L":");
    core_.Events().Publish({ "calendar.changed", L"", one::Json::object() });
}

std::optional<Date> CalendarService::OccurrenceInYear(const SpecialDay& e, int year)
{
    switch (e.kind) {
    case EventKind::Once:
        return e.date.y == year ? std::optional<Date>(e.date) : std::nullopt;
    case EventKind::Yearly: {
        const int day = (std::min)(e.date.d, Date::DaysInMonth(year, e.date.m));   // 29/2 -> 28/2
        return Date(year, e.date.m, day);
    }
    case EventKind::LunarYearly: {
        // Ngày âm của năm âm lịch `year` (tháng 30 không có -> lùi về 29).
        Date d = LunarToSolar(e.lunarDay, e.lunarMonth, year);
        if (!d.IsValid())
            return std::nullopt;
        const LunarDate back = SolarToLunar(d);
        if (back.month != e.lunarMonth && e.lunarDay == 30)
            d = LunarToSolar(29, e.lunarMonth, year);
        return d;
    }
    }
    return std::nullopt;
}

std::optional<Date> CalendarService::NextOccurrence(const SpecialDay& e, const Date& from)
{
    if (e.kind == EventKind::Once)
        return e.date.ToSerial() >= from.ToSerial() ? std::optional<Date>(e.date) : std::nullopt;
    for (int y = from.y - 1; y <= from.y + 2; ++y) {
        auto d = OccurrenceInYear(e, y);
        if (d && d->ToSerial() >= from.ToSerial())
            return d;
    }
    return std::nullopt;
}

std::vector<Occurrence> CalendarService::Between(const Date& from, const Date& to)
{
    std::vector<Occurrence> res;
    for (const auto& e : All()) {
        for (int y = from.y - 1; y <= to.y + 1; ++y) {
            auto d = OccurrenceInYear(e, y);
            if (!d || d->ToSerial() < from.ToSerial() || d->ToSerial() > to.ToSerial())
                continue;
            Occurrence o{ e, *d, 0 };
            if (e.date.IsValid() && e.kind == EventKind::Yearly)
                o.years = d->y - e.date.y;
            else if (e.date.IsValid() && e.kind == EventKind::LunarYearly)
                o.years = SolarToLunar(*d).year - SolarToLunar(e.date).year;
            res.push_back(std::move(o));
        }
    }
    std::sort(res.begin(), res.end(), [](const Occurrence& a, const Occurrence& b) { return a.date.ToSerial() < b.date.ToSerial(); });
    return res;
}

void CalendarService::SyncReminders()
{
    auto& rem = core_.Reminders();
    rem.RemoveByPrefix(L"event:");
    const Date today = Date::Today();
    for (const auto& e : All()) {
        auto next = NextOccurrence(e, today);
        if (!next)
            continue;
        std::vector<int> leads = { 0 };
        if (e.remindDays > 0)
            leads.push_back(e.remindDays);
        if (e.remindDays > 1)
            leads.push_back(1);
        for (int lead : leads) {
            one::ReminderSpec s;
            s.refKey = L"event:" + e.uid + L":" + std::to_wstring(lead);
            s.title = lead == 0 ? L"🎉 Hôm nay: " + e.title
                                : (lead == 1 ? L"Ngày mai: " : L"Còn " + std::to_wstring(lead) + L" ngày: ") + e.title;
            s.message = next->ToDisplay() + (e.kind == EventKind::LunarYearly
                                                 ? L" (âm lịch " + std::to_wstring(e.lunarDay) + L"/" + std::to_wstring(e.lunarMonth) + L")"
                                                 : std::wstring()) +
                        (e.note.empty() ? std::wstring() : L" — " + e.note);
            s.kind = one::ReminderKind::BeforeDue;
            s.date = *next;
            s.leadDays = lead;
            s.minuteOfDay = 8 * 60;
            s.onClick = one::OpenTarget{ kModuleId, {} };
            rem.Upsert(s);
        }
    }
}

// JSON: { "days": [ { id, title, kind: once|yearly|lunar, date?, lunar?: {day, month}, remindDays, category, color, note } ] }
void CalendarService::ImportJson(const one::Json& data, const one::ImportOptions& opt, one::ImportReport& rep)
{
    one::JsonReader r(rep);
    if (!data.is_object()) {
        r.Fail("data", L"phải là object");
        return;
    }
    r.CheckKeys(data, "data", { "days" });
    if (opt.mode == one::ImportMode::Replace) {
        rep.removed += static_cast<int>(one::QueryInt(core_.Db(), "SELECT COUNT(*) FROM cal_events"));
        core_.Db().Exec("DELETE FROM cal_events;");
        core_.Reminders().RemoveByPrefix(L"event:");
    }
    std::set<std::wstring> seen;
    if (const one::Json* arr = r.Array(data, "days", "data")) {
        for (size_t i = 0; i < arr->size(); ++i) {
            const one::Json& o = (*arr)[i];
            const std::string p = "data.days[" + std::to_string(i) + "]";
            r.CheckKeys(o, p, { "id", "title", "kind", "date", "lunar", "remindDays", "category", "color", "note" });
            const int before = r.Errors();
            SpecialDay e;
            auto id = r.Str(o, "id", p, true);
            e.title = r.Str(o, "title", p, true).value_or(L"");
            e.kind = KindFrom(one::ToUtf8(r.Str(o, "kind", p).value_or(L"yearly")));
            if (auto d = r.DateIso(o, "date", p, e.kind != EventKind::LunarYearly))
                e.date = *d;
            if (e.kind == EventKind::LunarYearly) {
                if (o.contains("lunar") && o["lunar"].is_object()) {
                    e.lunarDay = static_cast<int>(r.Int(o["lunar"], "day", p + ".lunar", 1, 30).value_or(0));
                    e.lunarMonth = static_cast<int>(r.Int(o["lunar"], "month", p + ".lunar", 1, 12).value_or(0));
                } else {
                    r.Fail(p + ".lunar", L"cần {\"day\", \"month\"} cho ngày âm lịch");
                }
            }
            e.remindDays = static_cast<int>(r.Int(o, "remindDays", p, 0, 60).value_or(3));
            e.category = r.Str(o, "category", p).value_or(L"");
            e.color = r.Color(o, "color", p).value_or(0xD93025);
            e.note = r.Str(o, "note", p).value_or(L"");
            if (!id || r.Errors() != before || !seen.insert(*id).second)
                continue;
            e.uid = *id;
            auto q = core_.Db().Prepare("SELECT id FROM cal_events WHERE uid = ?1");
            q->Bind(1, e.uid);
            if (q->Step()) {
                e.id = q->GetInt64(0);
                ++rep.updated;
            } else {
                ++rep.added;
            }
            try {
                Save(e);
            } catch (const std::exception& ex) {
                r.Fail(p, one::WhatW(ex));
            }
        }
    }
}

one::Json CalendarService::ExportJson()
{
    one::Json arr = one::Json::array();
    for (const auto& e : All()) {
        one::Json o{ { "id", one::ToUtf8(e.uid) }, { "title", one::ToUtf8(e.title) }, { "kind", KindCode(e.kind) } };
        if (e.date.IsValid())
            o["date"] = e.date.ToIso();
        if (e.kind == EventKind::LunarYearly)
            o["lunar"] = { { "day", e.lunarDay }, { "month", e.lunarMonth } };
        o["remindDays"] = e.remindDays;
        if (!e.category.empty())
            o["category"] = one::ToUtf8(e.category);
        o["color"] = one::ToUtf8(one::HexColor(e.color));
        if (!e.note.empty())
            o["note"] = one::ToUtf8(e.note);
        arr.push_back(std::move(o));
    }
    return one::Json{ { "days", std::move(arr) } };
}

} // namespace calendar
