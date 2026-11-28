#include "pch.h"
#include "Modules/Budget/BudgetRepository.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include <algorithm>
#include <cstdio>

namespace budget {

namespace {

constexpr wchar_t kUncategorized[] = L"(Chưa phân loại)";
constexpr wchar_t kTotalName[] = L"Tổng chi tiêu cả tháng";

std::string MonthKey(const one::Date& d)
{
    char b[16];
    sprintf_s(b, "%04d-%02d", d.y, d.m);
    return b;
}

Limit ReadLimit(one::IStatement& st)
{
    Limit l;
    l.id = st.GetInt64(0);
    l.uid = st.GetText(1);
    l.itemUid = st.GetText(2);
    l.amount = st.GetInt64(3);
    l.alertPct = st.GetInt(4);
    return l;
}

constexpr char kLimitSelect[] = "SELECT id, uid, COALESCE(item_uid, ''), amount, alert_pct FROM bud_limits ";

} // namespace

Level LevelOf(int64_t spent, int64_t amount, int alertPct)
{
    if (amount <= 0)
        return Level::Ok;
    if (spent >= amount)
        return Level::Over;
    if (spent * 100 >= amount * alertPct)
        return Level::Warn;
    return Level::Ok;
}

void BudgetRepository::Publish()
{
    core_.Events().Publish({ "budget.changed", L"", one::Json::object() });
}

bool BudgetRepository::FinanceAvailable()
{
    return one::QueryInt(core_.Db(), "SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name IN ('fin_transactions', 'fin_budget_items')") >= 2;
}

std::vector<Category> BudgetRepository::Categories()
{
    std::vector<Category> v;
    if (!FinanceAvailable())
        return v;
    auto st = core_.Db().Prepare("SELECT uid, name FROM fin_budget_items ORDER BY active DESC, sort_order, name");
    while (st->Step())
        v.push_back({ st->GetText(0), st->GetText(1) });
    return v;
}

std::wstring BudgetRepository::NameOf(const std::wstring& itemUid)
{
    if (itemUid.empty())
        return kTotalName;
    if (FinanceAvailable()) {
        auto st = core_.Db().Prepare("SELECT name FROM fin_budget_items WHERE uid = ?1");
        st->Bind(1, itemUid);
        if (st->Step())
            return st->GetText(0);
    }
    return L"(hạng mục đã xóa)";
}

std::map<std::wstring, int64_t> BudgetRepository::SpentByItem(const one::Date& from, const one::Date& to, std::map<std::wstring, std::wstring>* names)
{
    std::map<std::wstring, int64_t> out;
    if (!FinanceAvailable())
        return out;
    auto st = core_.Db().Prepare(
        "SELECT COALESCE(i.uid, ''), COALESCE(i.name, ''), SUM(t.amount) FROM fin_transactions t "
        "LEFT JOIN fin_budget_items i ON i.id = t.budget_item_id "
        "WHERE t.kind = 'expense' AND substr(t.txn_date, 1, 10) >= ?1 AND substr(t.txn_date, 1, 10) <= ?2 "
        "GROUP BY COALESCE(i.uid, '')");
    st->BindDate(1, from).BindDate(2, to);
    while (st->Step()) {
        const std::wstring uid = st->GetText(0);
        out[uid] = st->GetInt64(2);
        if (names)
            (*names)[uid] = uid.empty() ? std::wstring(kUncategorized) : st->GetText(1);
    }
    return out;
}

Overview BudgetRepository::Compute(const one::Date& anyDay)
{
    Overview ov;
    ov.month = anyDay.FirstOfMonth();
    ov.financeMissing = !FinanceAvailable();
    const one::Date last = ov.month.LastOfMonth();
    const one::Date today = one::Date::Today();
    const bool current = today.y == ov.month.y && today.m == ov.month.m;
    const bool past = today.y > ov.month.y || (today.y == ov.month.y && today.m > ov.month.m);
    if (current)
        ov.daysLeft = last.d - today.d;

    std::map<std::wstring, std::wstring> names;
    const auto spent = SpentByItem(ov.month, last, &names);
    for (const auto& kv : spent)
        ov.totalSpent += kv.second;

    std::vector<Limit> limits = Limits();
    std::set<std::wstring> capped;
    for (const Limit& l : limits) {
        LimitRow r;
        r.limit = l;
        r.name = NameOf(l.itemUid);
        if (l.itemUid.empty()) {
            r.spent = ov.totalSpent;
        } else {
            auto f = spent.find(l.itemUid);
            r.spent = f == spent.end() ? 0 : f->second;
            capped.insert(l.itemUid);
        }
        r.remaining = l.amount - r.spent;
        r.percent = l.amount > 0 ? static_cast<int>((std::min)(static_cast<int64_t>(9999), r.spent * 100 / l.amount)) : 0;
        r.level = LevelOf(r.spent, l.amount, l.alertPct);
        if (current && today.d > 0)
            r.projected = r.spent * last.d / today.d;
        else if (past)
            r.projected = r.spent;
        if (r.level == Level::Over)
            ++ov.overCount;
        else if (r.level == Level::Warn)
            ++ov.warnCount;
        ov.rows.push_back(std::move(r));
    }
    std::sort(ov.rows.begin(), ov.rows.end(), [](const LimitRow& a, const LimitRow& b) {
        if (a.total() != b.total())
            return a.total();
        if (a.percent != b.percent)
            return a.percent > b.percent;
        return a.name < b.name;
    });
    for (const auto& kv : spent) {
        if (kv.second <= 0 || capped.count(kv.first))
            continue;
        ov.uncapped.push_back({ names[kv.first], kv.second });
    }
    std::sort(ov.uncapped.begin(), ov.uncapped.end(), [](const Spend& a, const Spend& b) { return a.spent > b.spent; });
    return ov;
}

int64_t BudgetRepository::AverageSpent(const std::wstring& itemUid, int months)
{
    if (months <= 0)
        return 0;
    const one::Date thisMonth = one::Date::Today().FirstOfMonth();
    const one::Date from = thisMonth.AddMonths(-months);
    const one::Date to = thisMonth.AddDays(-1);
    int64_t sum = 0;
    for (const auto& kv : SpentByItem(from, to, nullptr))
        if (itemUid.empty() || kv.first == itemUid)
            sum += kv.second;
    return sum / months;
}

std::vector<Limit> BudgetRepository::Limits()
{
    std::vector<Limit> v;
    auto st = core_.Db().Prepare(std::string(kLimitSelect) + "ORDER BY id");
    while (st->Step())
        v.push_back(ReadLimit(*st));
    return v;
}

std::optional<Limit> BudgetRepository::Get(int64_t id)
{
    auto st = core_.Db().Prepare(std::string(kLimitSelect) + "WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    return ReadLimit(*st);
}

std::optional<Limit> BudgetRepository::FindByUid(const std::wstring& uid)
{
    auto st = core_.Db().Prepare(std::string(kLimitSelect) + "WHERE uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    return ReadLimit(*st);
}

std::optional<Limit> BudgetRepository::FindByItem(const std::wstring& itemUid)
{
    auto st = core_.Db().Prepare(std::string(kLimitSelect) + "WHERE COALESCE(item_uid, '') = ?1");
    st->Bind(1, itemUid);
    if (!st->Step())
        return std::nullopt;
    return ReadLimit(*st);
}

int64_t BudgetRepository::Save(Limit l)
{
    if (l.amount <= 0 || l.amount > 1000000000000LL)
        throw one::Error(L"Hạn mức phải lớn hơn 0");
    if (l.alertPct < 1 || l.alertPct > 100)
        throw one::Error(L"Ngưỡng nhắc phải từ 1 đến 100 %");
    if (auto dup = FindByItem(l.itemUid); dup && dup->id != l.id)
        throw one::Error(L"Hạng mục này đã có hạn mức");

    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring name = NameOf(l.itemUid);
    const std::wstring desc = name + L" · " + one::FormatMoney(l.amount) + L" · nhắc ở " + std::to_wstring(l.alertPct) + L"%";
    if (l.id == 0) {
        if (l.uid.empty())
            l.uid = one::NewUid();
        auto st = db.Prepare("INSERT INTO bud_limits(uid, item_uid, amount, alert_pct, created_at, updated_at) VALUES(?1, ?2, ?3, ?4, ?5, ?5)");
        st->Bind(1, l.uid);
        if (l.itemUid.empty())
            st->Bind(2, nullptr);
        else
            st->Bind(2, l.itemUid);
        st->Bind(3, l.amount).Bind(4, static_cast<int64_t>(l.alertPct)).Bind(5, one::NowIso());
        st->Step();
        l.id = db.LastInsertId();
        core_.History().Record(L"limit", l.uid, one::ChangeAction::Create, L"Hạn mức ngân sách", L"", desc);
    } else {
        auto old = Get(l.id);
        if (!old)
            throw one::Error(L"Hạn mức này không còn tồn tại");
        l.uid = old->uid;
        auto st = db.Prepare("UPDATE bud_limits SET item_uid = ?2, amount = ?3, alert_pct = ?4, updated_at = ?5 WHERE id = ?1");
        st->Bind(1, l.id);
        if (l.itemUid.empty())
            st->Bind(2, nullptr);
        else
            st->Bind(2, l.itemUid);
        st->Bind(3, l.amount).Bind(4, static_cast<int64_t>(l.alertPct)).Bind(5, one::NowIso());
        st->Step();
        core_.History().Record(L"limit", l.uid, one::ChangeAction::Update, L"Hạn mức ngân sách",
                               NameOf(old->itemUid) + L" · " + one::FormatMoney(old->amount) + L" · nhắc ở " + std::to_wstring(old->alertPct) + L"%", desc);
    }
    Publish();
    tx.Commit();
    try {
        CheckAlerts();
    } catch (...) {
    }
    return l.id;
}

void BudgetRepository::Delete(int64_t id)
{
    auto old = Get(id);
    if (!old)
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto a = db.Prepare("DELETE FROM bud_alerts WHERE limit_uid = ?1");
    a->Bind(1, old->uid);
    a->Step();
    auto st = db.Prepare("DELETE FROM bud_limits WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"limit", old->uid, one::ChangeAction::Delete, L"Hạn mức ngân sách",
                           NameOf(old->itemUid) + L" · " + one::FormatMoney(old->amount), L"");
    Publish();
    tx.Commit();
}

void BudgetRepository::ClearAll()
{
    core_.Db().Exec("DELETE FROM bud_alerts; DELETE FROM bud_limits;");
    Publish();
}

void BudgetRepository::CheckAlerts()
{
    if (!FinanceAvailable())
        return;
    const one::Date today = one::Date::Today();
    const Overview ov = Compute(today);
    const std::string month = MonthKey(ov.month);
    auto& db = core_.Db();
    for (const LimitRow& r : ov.rows) {
        const int now = r.level == Level::Over ? 2 : (r.level == Level::Warn ? 1 : 0);
        int stored = 0;
        {
            auto st = db.Prepare("SELECT level FROM bud_alerts WHERE month = ?1 AND limit_uid = ?2");
            st->BindUtf8(1, month);
            st->Bind(2, r.limit.uid);
            if (st->Step())
                stored = st->GetInt(0);
        }
        if (now == stored)
            continue;
        {
            auto st = db.Prepare("INSERT INTO bud_alerts(month, limit_uid, level) VALUES(?1, ?2, ?3) "
                                 "ON CONFLICT(month, limit_uid) DO UPDATE SET level = excluded.level");
            st->BindUtf8(1, month);
            st->Bind(2, r.limit.uid).Bind(3, static_cast<int64_t>(now));
            st->Step();
        }
        if (now < stored)
            continue;   // hạn mức vừa được nâng lên: chỉ cập nhật trạng thái, không báo
        std::wstring text;
        if (now == 2) {
            text = L"Đã vượt hạn mức " + one::FormatMoney(r.limit.amount) + L": đã chi " + one::FormatMoney(r.spent) + L" (vượt " +
                   one::FormatMoney(r.spent - r.limit.amount) + L").";
        } else {
            text = L"Đã dùng " + std::to_wstring(r.percent) + L"% hạn mức (" + one::FormatMoney(r.spent) + L" / " + one::FormatMoney(r.limit.amount) +
                   L"), còn " + one::FormatMoney(r.remaining) + L".";
            if (ov.daysLeft > 0)
                text += L" Còn " + std::to_wstring(ov.daysLeft) + L" ngày nữa hết tháng.";
        }
        core_.Notifier().Notify((now == 2 ? L"Vượt ngân sách · " : L"Sắp hết ngân sách · ") + r.name, text, one::NotifyLevel::Warning,
                                one::OpenTarget{ kModuleId, one::ViewRequest{} });
    }
}

} // namespace budget
