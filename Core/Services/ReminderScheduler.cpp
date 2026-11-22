#include "pch.h"
#include "Core/Services/ReminderScheduler.h"
#include "Core/Services/CoreHost.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Json.h"

namespace one {

namespace {
constexpr wchar_t kNever[] = L"9999-12-31 00:00";

std::optional<ReminderKind> KindFromCode(const std::string& s)
{
    if (s == "once") return ReminderKind::Once;
    if (s == "daily") return ReminderKind::Daily;
    if (s == "weekly") return ReminderKind::Weekly;
    if (s == "monthly") return ReminderKind::Monthly;
    if (s == "before_due") return ReminderKind::BeforeDue;
    return std::nullopt;
}

// Thứ trong tuần theo quy ước bit của ReminderSpec: 0 = Thứ Hai ... 6 = Chủ nhật.
int MondayIndex(const Date& d) { return (d.DayOfWeek() + 6) % 7; }
} // namespace

// ---------------------------------------------------------------------------
LocalTime LocalTime::Now()
{
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    return { Date(st.wYear, st.wMonth, st.wDay), st.wHour * 60 + st.wMinute };
}

std::optional<LocalTime> LocalTime::Parse(const std::wstring& s)
{
    if (s.size() < 16)
        return std::nullopt;
    auto d = Date::Parse(std::wstring_view(s).substr(0, 10));
    if (!d)
        return std::nullopt;
    const int h = _wtoi(s.substr(11, 2).c_str());
    const int m = _wtoi(s.substr(14, 2).c_str());
    if (h < 0 || h > 23 || m < 0 || m > 59)
        return std::nullopt;
    return LocalTime{ *d, h * 60 + m };
}

std::wstring LocalTime::Format() const
{
    wchar_t buf[8];
    swprintf_s(buf, L" %02d:%02d", minute / 60, minute % 60);
    return date.ToIsoW() + buf;
}

LocalTime LocalTime::AddMinutes(int64_t m) const
{
    const int64_t s = Serial() + m;
    int64_t day = s / 1440, min = s % 1440;
    if (min < 0) {
        min += 1440;
        --day;
    }
    return { Date::FromSerial(day), static_cast<int>(min) };
}

// ---------------------------------------------------------------------------
std::optional<LocalTime> NextOccurrence(const ReminderRule& r, const LocalTime& after)
{
    const int mod = (std::max)(0, (std::min)(1439, r.minuteOfDay));
    auto candidate = [&](const Date& d) -> std::optional<LocalTime> {
        LocalTime t{ d, mod };
        if (t.Serial() > after.Serial())
            return t;
        return std::nullopt;
    };

    switch (r.kind) {
    case ReminderKind::Once:
        if (!r.date.IsValid())
            return std::nullopt;
        return candidate(r.date);
    case ReminderKind::BeforeDue:
        if (!r.date.IsValid())
            return std::nullopt;
        return candidate(r.date.AddDays(-r.leadDays));
    case ReminderKind::Daily:
        for (int i = 0; i < 2; ++i)
            if (auto t = candidate(after.date.AddDays(i)))
                return t;
        return std::nullopt;
    case ReminderKind::Weekly: {
        const uint8_t mask = r.weekdays ? r.weekdays : 0x7F;
        for (int i = 0; i < 8; ++i) {
            const Date d = after.date.AddDays(i);
            if (mask & (1u << MondayIndex(d)))
                if (auto t = candidate(d))
                    return t;
        }
        return std::nullopt;
    }
    case ReminderKind::Monthly: {
        const int day = r.date.IsValid() ? r.date.d : 1;
        for (int i = 0; i < 2; ++i) {
            const Date first = after.date.FirstOfMonth().AddMonths(i);
            const Date d(first.y, first.m, (std::min)(day, Date::DaysInMonth(first.y, first.m)));
            if (auto t = candidate(d))
                return t;
        }
        return std::nullopt;
    }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
int ReminderScheduler::Tick(const LocalTime& now)
{
    struct Row {
        int64_t      id = 0;
        std::wstring module, refKey, title, message, openTarget, next, last;
        ReminderRule rule;
    };
    std::vector<Row> rows;
    {
        auto st = core_.Db().Prepare(
            "SELECT id, module_id, ref_key, title, COALESCE(message, ''), kind, target_date, minute_of_day, "
            "weekdays, lead_days, COALESCE(open_target, ''), COALESCE(next_fire_at, ''), "
            "COALESCE(last_fired_at, '') FROM core_reminders WHERE enabled = 1");
        while (st->Step()) {
            Row r;
            r.id = st->GetInt64(0);
            r.module = st->GetText(1);
            r.refKey = st->GetText(2);
            r.title = st->GetText(3);
            r.message = st->GetText(4);
            auto kind = KindFromCode(st->GetUtf8(5));
            if (!kind)
                continue;
            r.rule.kind = *kind;
            if (!st->IsNull(6))
                if (auto d = Date::Parse(st->GetUtf8(6)))
                    r.rule.date = *d;
            r.rule.minuteOfDay = st->GetInt(7);
            r.rule.weekdays = static_cast<uint8_t>(st->GetInt(8));
            r.rule.leadDays = st->GetInt(9);
            r.openTarget = st->GetText(10);
            r.next = st->GetText(11);
            r.last = st->GetText(12);
            rows.push_back(std::move(r));
        }
    }

    auto setNext = [&](int64_t id, const std::optional<LocalTime>& next, bool fired) {
        auto st = core_.Db().Prepare(fired
            ? "UPDATE core_reminders SET next_fire_at = ?2, last_fired_at = ?3 WHERE id = ?1"
            : "UPDATE core_reminders SET next_fire_at = ?2 WHERE id = ?1");
        st->Bind(1, id).Bind(2, next ? next->Format() : std::wstring(kNever));
        if (fired)
            st->Bind(3, now.Format());
        st->Step();
    };

    int fired = 0;
    const LocalTime windowStart = now.AddMinutes(-kCatchUpMinutes);
    for (Row& r : rows) {
        std::optional<LocalTime> due;
        if (r.next.empty()) {
            // Mới tạo/sửa: tính từ lần bắn trước (để bù nhắc lỡ) nhưng không xa hơn cửa sổ bù.
            LocalTime base = now;
            if (auto last = LocalTime::Parse(r.last))
                base = last->Serial() > windowStart.Serial() ? *last : windowStart;
            due = NextOccurrence(r.rule, base);
            setNext(r.id, due, false);
        } else {
            due = LocalTime::Parse(r.next);
        }
        if (!due || due->Serial() > now.Serial())
            continue;

        const bool tooOld = due->Serial() < windowStart.Serial();
        const std::optional<LocalTime> next = NextOccurrence(r.rule, now);
        setNext(r.id, next, !tooOld);
        if (tooOld)
            continue;

        ModuleEntry* e = core_.Modules().FindActive(r.module);
        if (!e)
            continue;
        std::wstring message = r.message;
        ReminderInfo info{ r.refKey, r.title, r.message, due->date };
        bool show = true;
        try {
            show = e->module->OnReminderDue(info, message);
        } catch (const std::exception& ex) {
            core_.Log().Error(L"Module '" + r.module + L"' lỗi trong OnReminderDue: " + WhatW(ex));
        }
        if (!show) {
            core_.Log().Info(L"Bỏ qua nhắc nhở " + r.module + L":" + r.refKey + L" (module từ chối)");
            continue;
        }
        std::optional<OpenTarget> target;
        if (!r.openTarget.empty()) {
            Json j = Json::parse(ToUtf8(r.openTarget), nullptr, false);
            if (j.is_object()) {
                OpenTarget t;
                t.moduleId = JsonGetWString(j, "module");
                t.request.navKey = JsonGetWString(j, "navKey");
                if (j.contains("args"))
                    t.request.args = j["args"];
                if (!t.moduleId.empty())
                    target = std::move(t);
            }
        }
        core_.Notifier().Notify(r.title, message, NotifyLevel::Info, target);
        ++fired;
    }
    return fired;
}

} // namespace one
