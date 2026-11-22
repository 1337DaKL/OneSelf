#include "pch.h"
#include "Core/Services/ReminderStore.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Json.h"

namespace one {

namespace {
const char* KindCode(ReminderKind k)
{
    switch (k) {
    case ReminderKind::Once:      return "once";
    case ReminderKind::Daily:     return "daily";
    case ReminderKind::Weekly:    return "weekly";
    case ReminderKind::Monthly:   return "monthly";
    case ReminderKind::BeforeDue: return "before_due";
    }
    return "once";
}
} // namespace

void ReminderStore::Upsert(const std::wstring& moduleId, const ReminderSpec& spec)
{
    if (spec.refKey.empty())
        throw Error(L"Nhắc nhở thiếu refKey");
    if (spec.minuteOfDay < 0 || spec.minuteOfDay >= 24 * 60)
        throw Error(L"Giờ nhắc không hợp lệ");

    std::string target;
    if (spec.onClick) {
        Json j;
        j["module"] = ToUtf8(spec.onClick->moduleId);
        j["navKey"] = ToUtf8(spec.onClick->request.navKey);
        if (!spec.onClick->request.args.is_null())
            j["args"] = spec.onClick->request.args;
        target = j.dump();
    }

    auto st = db_.Prepare(
        "INSERT INTO core_reminders(module_id, ref_key, title, message, kind, target_date, minute_of_day, "
        "weekdays, lead_days, open_target, enabled, next_fire_at) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, NULL) "
        "ON CONFLICT(module_id, ref_key) DO UPDATE SET title = excluded.title, message = excluded.message, "
        "kind = excluded.kind, target_date = excluded.target_date, minute_of_day = excluded.minute_of_day, "
        "weekdays = excluded.weekdays, lead_days = excluded.lead_days, open_target = excluded.open_target, "
        "enabled = excluded.enabled, next_fire_at = NULL");
    st->Bind(1, moduleId).Bind(2, spec.refKey).Bind(3, spec.title).Bind(4, spec.message)
        .BindUtf8(5, KindCode(spec.kind)).BindDate(6, spec.date).Bind(7, spec.minuteOfDay)
        .Bind(8, static_cast<int>(spec.weekdays)).Bind(9, spec.leadDays);
    if (target.empty())
        st->Bind(10, nullptr);
    else
        st->BindUtf8(10, target);
    st->BindBool(11, spec.enabled);
    st->Step();
}

void ReminderStore::Remove(const std::wstring& moduleId, std::wstring_view refKey)
{
    auto st = db_.Prepare("DELETE FROM core_reminders WHERE module_id = ?1 AND ref_key = ?2");
    st->Bind(1, moduleId).Bind(2, refKey);
    st->Step();
}

void ReminderStore::RemoveByPrefix(const std::wstring& moduleId, std::wstring_view prefix)
{
    // substr thay cho LIKE để không phải thoát ký tự % và _ trong refKey.
    auto st = db_.Prepare(
        "DELETE FROM core_reminders WHERE module_id = ?1 AND substr(ref_key, 1, length(?2)) = ?2");
    st->Bind(1, moduleId).Bind(2, prefix);
    st->Step();
}

} // namespace one
