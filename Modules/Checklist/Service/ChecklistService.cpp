#include "pch.h"
#include "Modules/Checklist/Service/ChecklistService.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace checklist {

namespace {
int MondayIndex(const Date& d) { return (d.DayOfWeek() + 6) % 7; }

std::wstring TrimWs(const std::wstring& s)
{
    static const wchar_t kWs[] = L" \t\r\n";
    const auto b = s.find_first_not_of(kWs);
    if (b == std::wstring::npos)
        return {};
    const auto e = s.find_last_not_of(kWs);
    return s.substr(b, e - b + 1);
}

const wchar_t* const kDayShort[] = { L"T2", L"T3", L"T4", L"T5", L"T6", L"T7", L"CN" };

Item ReadItem(one::IStatement& st)
{
    // Thứ tự cột: id, uid, title, note, repeat, weekdays, once_date, due_minute, active, start_date, sort_order
    Item it;
    it.id = st.GetInt64(0);
    it.uid = st.GetText(1);
    it.title = st.GetText(2);
    it.note = st.IsNull(3) ? L"" : st.GetText(3);
    it.repeat = RepeatFromCode(st.GetUtf8(4)).value_or(Repeat::Daily);
    it.weekdays = static_cast<uint8_t>(st.GetInt(5) & 0x7F);
    if (!st.IsNull(6))
        if (auto d = Date::Parse(st.GetUtf8(6)))
            it.onceDate = *d;
    if (!st.IsNull(7))
        it.dueMinute = st.GetInt(7);
    it.active = st.GetBool(8);
    if (auto d = Date::Parse(st.GetUtf8(9)))
        it.startDate = *d;
    it.sortOrder = st.GetInt64(10);
    return it;
}

constexpr char kSelect[] =
    "SELECT id, uid, title, note, repeat, weekdays, once_date, due_minute, active, start_date, sort_order "
    "FROM checklist_items ";

std::wstring JoinTitles(const std::vector<std::wstring>& titles, size_t maxShown)
{
    std::wstring s;
    for (size_t i = 0; i < titles.size() && i < maxShown; ++i)
        s += (i ? L", " : L"") + titles[i];
    if (titles.size() > maxShown)
        s += L" và " + std::to_wstring(titles.size() - maxShown) + L" việc khác";
    return s;
}
} // namespace

// ---------------------------------------------------------------------------
bool IsScheduled(const Item& it, const Date& d)
{
    switch (it.repeat) {
    case Repeat::Daily:  return true;
    case Repeat::Weekly: return (it.weekdays & (1u << MondayIndex(d))) != 0;
    case Repeat::Once:   return it.onceDate == d;
    }
    return false;
}

std::wstring RepeatText(const Item& it)
{
    switch (it.repeat) {
    case Repeat::Daily:
        return L"Hằng ngày";
    case Repeat::Weekly: {
        if ((it.weekdays & 0x7F) == 0x7F)
            return L"Hằng ngày";
        if ((it.weekdays & 0x7F) == 0x1F)
            return L"Thứ Hai – Thứ Sáu";
        std::wstring s;
        for (int i = 0; i < 7; ++i)
            if (it.weekdays & (1u << i))
                s += (s.empty() ? L"" : L", ") + std::wstring(kDayShort[i]);
        return s.empty() ? L"(chưa chọn thứ)" : s;
    }
    case Repeat::Once:
        return L"Một lần: " + it.onceDate.ToDisplay();
    }
    return L"";
}

std::wstring FormatHm(int minute)
{
    wchar_t buf[8];
    swprintf_s(buf, L"%02d:%02d", minute / 60, minute % 60);
    return buf;
}

std::optional<int> ParseHm(const std::wstring& raw)
{
    std::wstring s;
    for (wchar_t c : raw)
        if (!iswspace(c))
            s += static_cast<wchar_t>(towlower(c));
    if (s.empty())
        return std::nullopt;
    size_t sep = s.find_first_of(L":h");
    int h = 0, m = 0;
    try {
        if (sep == std::wstring::npos) {
            h = std::stoi(s);
        } else {
            h = std::stoi(s.substr(0, sep));
            const std::wstring rest = s.substr(sep + 1);
            m = rest.empty() ? 0 : std::stoi(rest);
        }
    } catch (...) {
        return std::nullopt;
    }
    if (h < 0 || h > 23 || m < 0 || m > 59)
        return std::nullopt;
    return h * 60 + m;
}

const char* RepeatCode(Repeat r)
{
    switch (r) {
    case Repeat::Daily:  return "daily";
    case Repeat::Weekly: return "weekly";
    case Repeat::Once:   return "once";
    }
    return "daily";
}

std::optional<Repeat> RepeatFromCode(const std::string& s)
{
    if (s == "daily") return Repeat::Daily;
    if (s == "weekly") return Repeat::Weekly;
    if (s == "once") return Repeat::Once;
    return std::nullopt;
}

// ---------------------------------------------------------------------------
ChecklistService::ChecklistService(one::ICoreServices& core) : core_(core)
{
}

std::vector<Item> ChecklistService::Items(bool includeInactive)
{
    std::vector<Item> v;
    auto st = core_.Db().Prepare(std::string(kSelect) + (includeInactive ? "" : "WHERE active = 1 ") +
                                 "ORDER BY sort_order, id");
    while (st->Step())
        v.push_back(ReadItem(*st));
    return v;
}

std::optional<Item> ChecklistService::Get(int64_t id)
{
    auto st = core_.Db().Prepare(std::string(kSelect) + "WHERE id = ?1");
    st->Bind(1, id);
    if (st->Step())
        return ReadItem(*st);
    return std::nullopt;
}

std::optional<Item> ChecklistService::FindByUid(const std::wstring& uid)
{
    auto st = core_.Db().Prepare(std::string(kSelect) + "WHERE uid = ?1");
    st->Bind(1, uid);
    if (st->Step())
        return ReadItem(*st);
    return std::nullopt;
}

void ChecklistService::Validate(const Item& it)
{
    if (TrimWs(it.title).empty())
        throw one::Error(L"Tên việc không được để trống.");
    if (it.title.size() > 200)
        throw one::Error(L"Tên việc quá dài (tối đa 200 ký tự).");
    if (it.repeat == Repeat::Weekly && (it.weekdays & 0x7F) == 0)
        throw one::Error(L"Chọn ít nhất một thứ trong tuần.");
    if (it.repeat == Repeat::Once && !it.onceDate.IsValid())
        throw one::Error(L"Việc một lần cần có ngày.");
    if (it.dueMinute && (*it.dueMinute < 0 || *it.dueMinute >= 1440))
        throw one::Error(L"Giờ hạn không hợp lệ.");
}

int64_t ChecklistService::Save(Item it)
{
    it.title = TrimWs(it.title);
    it.note = TrimWs(it.note);
    Validate(it);
    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring now = one::NowIso();
    const bool create = it.id == 0;
    if (create) {
        if (it.uid.empty())
            it.uid = one::NewUid();
        if (FindByUid(it.uid))
            throw one::Error(L"Mã việc \"" + it.uid + L"\" đã tồn tại.");
        if (!it.startDate.IsValid())
            it.startDate = Date::Today();
        const int64_t order = one::QueryInt(db, "SELECT COALESCE(MAX(sort_order), 0) + 10 FROM checklist_items");
        auto st = db.Prepare(
            "INSERT INTO checklist_items(uid, title, note, repeat, weekdays, once_date, due_minute, active, "
            "start_date, sort_order, created_at, updated_at) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?11)");
        st->Bind(1, it.uid).Bind(2, it.title).Bind(3, it.note).BindUtf8(4, RepeatCode(it.repeat))
            .Bind(5, static_cast<int>(it.weekdays)).BindDate(6, it.repeat == Repeat::Once ? it.onceDate : Date())
            .BindOpt(7, it.dueMinute).BindBool(8, it.active).BindDate(9, it.startDate)
            .Bind(10, it.sortOrder ? it.sortOrder : order).Bind(11, now);
        st->Step();
        it.id = db.LastInsertId();
        core_.History().Record(L"item", it.uid, one::ChangeAction::Create, L"", L"", it.title);
    } else {
        auto old = Get(it.id);
        if (!old)
            throw one::Error(L"Việc không còn tồn tại.");
        auto st = db.Prepare(
            "UPDATE checklist_items SET title = ?2, note = ?3, repeat = ?4, weekdays = ?5, once_date = ?6, "
            "due_minute = ?7, active = ?8, updated_at = ?9 WHERE id = ?1");
        st->Bind(1, it.id).Bind(2, it.title).Bind(3, it.note).BindUtf8(4, RepeatCode(it.repeat))
            .Bind(5, static_cast<int>(it.weekdays)).BindDate(6, it.repeat == Repeat::Once ? it.onceDate : Date())
            .BindOpt(7, it.dueMinute).BindBool(8, it.active).Bind(9, now);
        st->Step();
        it.uid = old->uid;
        if (old->title != it.title)
            core_.History().Record(L"item", it.uid, one::ChangeAction::Update, L"title", old->title, it.title);
        if (RepeatText(*old) != RepeatText(it))
            core_.History().Record(L"item", it.uid, one::ChangeAction::Update, L"repeat", RepeatText(*old), RepeatText(it));
        if (old->active != it.active)
            core_.History().Record(L"item", it.uid, one::ChangeAction::Update, L"active",
                                   old->active ? L"đang dùng" : L"tắt", it.active ? L"đang dùng" : L"tắt");
    }
    tx.Commit();
    SyncReminders();
    Publish(create ? "checklist.item.created" : "checklist.item.updated", { { "id", it.id } });
    return it.id;
}

void ChecklistService::Delete(int64_t id)
{
    auto it = Get(id);
    if (!it)
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto del = db.Prepare("DELETE FROM checklist_checks WHERE item_id = ?1");
    del->Bind(1, id);
    del->Step();
    auto st = db.Prepare("DELETE FROM checklist_items WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"item", it->uid, one::ChangeAction::Delete, L"", it->title, L"");
    tx.Commit();
    core_.Reminders().Remove(L"item:" + it->uid);
    Publish("checklist.item.deleted", { { "id", id } });
}

void ChecklistService::Move(int64_t id, int delta)
{
    auto items = Items(true);
    auto pos = std::find_if(items.begin(), items.end(), [&](const Item& i) { return i.id == id; });
    if (pos == items.end())
        return;
    const auto idx = std::distance(items.begin(), pos);
    const auto target = idx + delta;
    if (target < 0 || target >= static_cast<long long>(items.size()))
        return;
    std::swap(items[static_cast<size_t>(idx)], items[static_cast<size_t>(target)]);
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("UPDATE checklist_items SET sort_order = ?2 WHERE id = ?1");
    int64_t order = 10;
    for (const auto& i : items) {
        st->Reset();
        st->Bind(1, i.id).Bind(2, order);
        st->Step();
        order += 10;
    }
    tx.Commit();
    Publish("checklist.item.moved", { { "id", id } });
}

std::vector<DayEntry> ChecklistService::Day(const Date& d)
{
    std::map<int64_t, std::wstring> checks;
    {
        auto st = core_.Db().Prepare("SELECT item_id, checked_at FROM checklist_checks WHERE check_date = ?1");
        st->BindDate(1, d);
        while (st->Step())
            checks[st->GetInt64(0)] = st->GetText(1);
    }
    std::vector<DayEntry> on, off;
    for (auto& it : Items(true)) {
        DayEntry e;
        e.scheduled = it.active && IsScheduled(it, d);
        auto f = checks.find(it.id);
        e.checked = f != checks.end();
        if (e.checked)
            e.checkedAt = f->second;
        e.item = std::move(it);
        (e.scheduled ? on : off).push_back(std::move(e));
    }
    on.insert(on.end(), std::make_move_iterator(off.begin()), std::make_move_iterator(off.end()));
    return on;
}

void ChecklistService::SetChecked(int64_t itemId, const Date& d, bool checked)
{
    auto it = Get(itemId);
    if (!it)
        throw one::Error(L"Việc không còn tồn tại.");
    if (checked && d.ToSerial() > Date::Today().ToSerial())
        throw one::Error(L"Không thể đánh dấu xong cho ngày trong tương lai.");
    if (checked) {
        Check(itemId, d, one::NowIso());
    } else {
        auto st = core_.Db().Prepare("DELETE FROM checklist_checks WHERE item_id = ?1 AND check_date = ?2");
        st->Bind(1, itemId).BindDate(2, d);
        st->Step();
    }
    Publish("checklist.check.changed", { { "id", itemId }, { "date", d.ToIso() }, { "checked", checked } });
}

void ChecklistService::Check(int64_t itemId, const Date& d, const std::wstring& checkedAt)
{
    auto st = core_.Db().Prepare(
        "INSERT INTO checklist_checks(item_id, check_date, checked_at) VALUES(?1, ?2, ?3) "
        "ON CONFLICT(item_id, check_date) DO NOTHING");
    st->Bind(1, itemId).BindDate(2, d).Bind(3, checkedAt);
    st->Step();
}

std::map<int64_t, DayStat> ChecklistService::Stats(const Date& from, const Date& to)
{
    std::map<int64_t, DayStat> res;
    const auto items = Items(false);
    std::map<std::pair<int64_t, int64_t>, bool> checked;   // (item, serial)
    {
        auto st = core_.Db().Prepare(
            "SELECT item_id, check_date FROM checklist_checks WHERE check_date BETWEEN ?1 AND ?2");
        st->BindDate(1, from).BindDate(2, to);
        while (st->Step())
            if (auto d = Date::Parse(st->GetUtf8(1)))
                checked[{ st->GetInt64(0), d->ToSerial() }] = true;
    }
    for (int64_t s = from.ToSerial(); s <= to.ToSerial(); ++s) {
        const Date d = Date::FromSerial(s);
        DayStat ds;
        for (const auto& it : items) {
            if (it.startDate.IsValid() && s < it.startDate.ToSerial())
                continue;
            if (!IsScheduled(it, d))
                continue;
            ++ds.total;
            if (checked.count({ it.id, s }))
                ++ds.done;
        }
        res[s] = ds;
    }
    return res;
}

DayStat ChecklistService::Sum(const Date& from, const Date& to)
{
    DayStat sum;
    const Date today = Date::Today();
    const Date end = to.ToSerial() > today.ToSerial() ? today : to;
    if (end.ToSerial() < from.ToSerial())
        return sum;
    for (const auto& kv : Stats(from, end)) {
        sum.total += kv.second.total;
        sum.done += kv.second.done;
    }
    return sum;
}

std::vector<ItemPeriodStat> ChecklistService::ItemStats(const Date& from, const Date& to)
{
    std::vector<ItemPeriodStat> res;
    const Date today = Date::Today();
    const Date end = to.ToSerial() > today.ToSerial() ? today : to;
    std::map<int64_t, std::map<int64_t, bool>> checked;   // item -> serial
    {
        auto st = core_.Db().Prepare(
            "SELECT item_id, check_date FROM checklist_checks WHERE check_date BETWEEN ?1 AND ?2");
        st->BindDate(1, from).BindDate(2, end);
        while (st->Step())
            if (auto d = Date::Parse(st->GetUtf8(1)))
                checked[st->GetInt64(0)][d->ToSerial()] = true;
    }
    for (auto& it : Items(false)) {
        ItemPeriodStat s;
        for (int64_t d = from.ToSerial(); d <= end.ToSerial(); ++d) {
            if (it.startDate.IsValid() && d < it.startDate.ToSerial())
                continue;
            if (!IsScheduled(it, Date::FromSerial(d)))
                continue;
            ++s.scheduled;
            if (checked[it.id].count(d))
                ++s.done;
        }
        s.item = std::move(it);
        res.push_back(std::move(s));
    }
    return res;
}

int ChecklistService::PerfectStreak()
{
    const Date today = Date::Today();
    const auto stats = Stats(today.AddDays(-400), today);
    int streak = 0;
    int64_t s = today.ToSerial();
    // Hôm nay chưa xong hết thì chưa làm đứt chuỗi: bắt đầu đếm từ hôm qua.
    auto t = stats.find(s);
    if (t != stats.end() && (t->second.total == 0 || t->second.done < t->second.total))
        --s;
    for (; s >= today.ToSerial() - 400; --s) {
        auto f = stats.find(s);
        if (f == stats.end())
            break;
        if (f->second.total == 0)
            continue;   // ngày không có việc: không tính, không làm đứt chuỗi
        if (f->second.done < f->second.total)
            break;
        ++streak;
    }
    return streak;
}

// ---------------------------------------------------------------------------
// Cài đặt + nhắc nhở
// ---------------------------------------------------------------------------

bool ChecklistService::MorningEnabled() { return core_.Settings().GetBool("remind.morning.enabled", true); }
bool ChecklistService::EveningEnabled() { return core_.Settings().GetBool("remind.evening.enabled", true); }
bool ChecklistService::ItemRemindersEnabled() { return core_.Settings().GetBool("remind.items.enabled", true); }

int ChecklistService::MorningMinute()
{
    return ParseHm(core_.Settings().GetString("remind.morning.time", L"07:30")).value_or(7 * 60 + 30);
}

int ChecklistService::EveningMinute()
{
    return ParseHm(core_.Settings().GetString("remind.evening.time", L"21:00")).value_or(21 * 60);
}

void ChecklistService::SyncReminders()
{
    auto& rem = core_.Reminders();
    const one::OpenTarget target{ kModuleId, {} };

    auto daily = [&](const wchar_t* key, bool enabled, int minute, const wchar_t* title) {
        if (!enabled) {
            rem.Remove(key);
            return;
        }
        one::ReminderSpec s;
        s.refKey = key;
        s.title = title;
        s.message = L"Mở Checklist để xem các việc hôm nay.";   // nội dung thật tính lúc bắn (OnReminderDue)
        s.kind = one::ReminderKind::Daily;
        s.date = Date::Today();
        s.minuteOfDay = minute;
        s.onClick = target;
        rem.Upsert(s);
    };
    daily(L"morning", MorningEnabled(), MorningMinute(), L"Checklist hôm nay");
    daily(L"evening", EveningEnabled(), EveningMinute(), L"Còn việc chưa xong");

    rem.RemoveByPrefix(L"item:");
    if (!ItemRemindersEnabled())
        return;
    for (const auto& it : Items(false)) {
        if (!it.dueMinute)
            continue;
        one::ReminderSpec s;
        s.refKey = L"item:" + it.uid;
        s.title = L"Đến hạn: " + it.title;
        s.message = L"Việc này chưa được đánh dấu xong.";
        s.minuteOfDay = *it.dueMinute;
        s.onClick = target;
        switch (it.repeat) {
        case Repeat::Daily:
            s.kind = one::ReminderKind::Daily;
            s.date = Date::Today();
            break;
        case Repeat::Weekly:
            s.kind = one::ReminderKind::Weekly;
            s.weekdays = it.weekdays;
            s.date = Date::Today();
            break;
        case Repeat::Once:
            if (it.onceDate.ToSerial() < Date::Today().ToSerial())
                continue;
            s.kind = one::ReminderKind::Once;
            s.date = it.onceDate;
            break;
        }
        rem.Upsert(s);
    }
}

bool ChecklistService::BuildReminder(const std::wstring& refKey, const Date& day, std::wstring& title,
                                     std::wstring& message)
{
    const auto entries = Day(day);
    std::vector<std::wstring> todo, all;
    for (const auto& e : entries) {
        if (!e.scheduled)
            continue;
        all.push_back(e.item.title);
        if (!e.checked)
            todo.push_back(e.item.dueMinute ? e.item.title + L" (" + FormatHm(*e.item.dueMinute) + L")" : e.item.title);
    }

    if (refKey == L"morning") {
        if (all.empty())
            return false;
        title = L"Hôm nay có " + std::to_wstring(all.size()) + L" việc trong checklist";
        message = todo.empty() ? L"Bạn đã xong hết rồi!" : L"Cần làm: " + JoinTitles(todo, 4);
        return !todo.empty();
    }
    if (refKey == L"evening") {
        if (todo.empty())
            return false;   // xong hết -> không làm phiền
        title = L"⚠ Còn " + std::to_wstring(todo.size()) + L"/" + std::to_wstring(all.size()) +
                L" việc chưa xong hôm nay";
        message = JoinTitles(todo, 4) + L". Làm nốt hoặc đánh dấu trước khi hết ngày nhé.";
        return true;
    }
    if (refKey.rfind(L"item:", 0) == 0) {
        const std::wstring uid = refKey.substr(5);
        for (const auto& e : entries) {
            if (e.item.uid != uid)
                continue;
            if (!e.scheduled || e.checked)
                return false;
            title = L"⏰ Đã tới hạn " + (e.item.dueMinute ? FormatHm(*e.item.dueMinute) : std::wstring()) +
                    L" mà việc này chưa xong";
            message = L"Làm ngay hoặc mở Checklist để đánh dấu đã xong.";
            return true;
        }
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
void ChecklistService::ClearAll()
{
    core_.Db().Exec("DELETE FROM checklist_checks; DELETE FROM checklist_items;");
}

void ChecklistService::Publish(const char* topic, one::Json payload)
{
    core_.Events().Publish({ topic, L"", std::move(payload) });
}

} // namespace checklist
