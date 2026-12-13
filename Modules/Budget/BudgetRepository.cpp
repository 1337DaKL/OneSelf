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

Limit ReadLimit(one::IStatement& st)
{
    Limit l;
    l.id = st.GetInt64(0);
    l.uid = st.GetText(1);
    l.itemUid = st.GetText(2);
    l.amount = st.GetInt64(3);
    l.alertPct = st.GetInt(4);
    l.month = st.GetText(5);
    return l;
}

constexpr char kLimitSelect[] = "SELECT id, uid, COALESCE(item_uid, ''), amount, alert_pct, month FROM bud_limits ";

} // namespace

std::wstring MonthKey(const one::Date& d)
{
    wchar_t b[16];
    swprintf_s(b, L"%04d-%02d", d.y, d.m);
    return b;
}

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

namespace {
// Chỉ chia quỹ cho THÁNG HIỆN TẠI: tháng trước đã khóa, tháng sau chưa đến.
void RequireOpenMonth(const std::wstring& month)
{
    if (month.empty())
        return;
    const std::wstring now = MonthKey(one::Date::Today());
    const std::wstring label = month.substr(5, 2) + L"/" + month.substr(0, 4);
    if (month < now)
        throw one::Error(L"Tháng " + label + L" đã khóa: số liệu đã chia của các tháng trước không sửa được.");
    if (month > now)
        throw one::Error(L"Tháng " + label + L" chưa đến: chỉ chia quỹ cho tháng hiện tại.");
}
} // namespace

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
    auto st = core_.Db().Prepare("SELECT uid, name, kind FROM bud_items WHERE active = 1 ORDER BY sort_order, name");
    while (st->Step())
        v.push_back({ st->GetText(0), st->GetText(1), st->GetText(2) == L"saving" });
    return v;
}

// ---------------------------------------------------------------------------
// Khoản chi tiêu
// ---------------------------------------------------------------------------
namespace {
one::Json ItemsPayload(const std::vector<Item>& items)
{
    one::Json arr = one::Json::array();
    for (const Item& it : items)
        arr.push_back(one::Json{ { "uid", one::ToUtf8(it.uid) }, { "name", one::ToUtf8(it.name) }, { "active", it.active && !it.saving }, { "sort", it.sortOrder } });
    return one::Json{ { "items", std::move(arr) } };
}
} // namespace

std::vector<Item> BudgetRepository::Items()
{
    std::vector<Item> v;
    auto st = core_.Db().Prepare("SELECT id, uid, name, active, sort_order, kind FROM bud_items ORDER BY sort_order, name");
    while (st->Step())
        v.push_back({ st->GetInt64(0), st->GetText(1), st->GetText(2), st->GetInt(3) != 0, st->GetInt(4), st->GetText(5) == L"saving" });
    return v;
}

int64_t BudgetRepository::SaveItem(Item it)
{
    const wchar_t* ws = L" \t\r\n";
    const size_t a = it.name.find_first_not_of(ws);
    it.name = a == std::wstring::npos ? L"" : it.name.substr(a, it.name.find_last_not_of(ws) - a + 1);
    if (it.name.empty())
        throw one::Error(L"Chưa nhập tên khoản");
    if (it.name.size() > 80)
        throw one::Error(L"Tên khoản quá dài (tối đa 80 ký tự)");
    auto& db = core_.Db();
    {
        auto dup = db.Prepare("SELECT COUNT(*) FROM bud_items WHERE name = ?1 AND id <> ?2");
        dup->Bind(1, it.name).Bind(2, it.id);
        if (dup->Step() && dup->GetInt(0) > 0)
            throw one::Error(L"Đã có khoản tên \"" + it.name + L"\"");
    }
    one::Transaction tx(db);
    if (it.id == 0) {
        it.uid = one::NewUid();
        const int64_t next = one::QueryInt(db, "SELECT COALESCE(MAX(sort_order), 0) + 1 FROM bud_items");
        auto st = db.Prepare("INSERT INTO bud_items(uid, name, active, sort_order, kind) VALUES(?1, ?2, 1, ?3, ?4)");
        st->Bind(1, it.uid).Bind(2, it.name).Bind(3, next).Bind(4, std::wstring(it.saving ? L"saving" : L"spend"));
        st->Step();
        it.id = db.LastInsertId();
        core_.History().Record(L"item", it.uid, one::ChangeAction::Create, L"Khoản chi tiêu", L"", it.name);
    } else {
        auto old = db.Prepare("SELECT uid, name FROM bud_items WHERE id = ?1");
        old->Bind(1, it.id);
        if (!old->Step())
            throw one::Error(L"Khoản này không còn tồn tại");
        const std::wstring oldName = old->GetText(1);
        auto st = db.Prepare("UPDATE bud_items SET name = ?2, kind = ?3 WHERE id = ?1");
        st->Bind(1, it.id).Bind(2, it.name).Bind(3, std::wstring(it.saving ? L"saving" : L"spend"));
        st->Step();
        core_.History().Record(L"item", old->GetText(0), one::ChangeAction::Update, L"Khoản chi tiêu", oldName, it.name);
    }
    Publish();
    core_.Events().Publish({ "budget.items.changed", L"", ItemsPayload(Items()) });
    tx.Commit();
    return it.id;
}

void BudgetRepository::DeleteItem(int64_t id)
{
    auto& db = core_.Db();
    auto st0 = db.Prepare("SELECT uid, name FROM bud_items WHERE id = ?1");
    st0->Bind(1, id);
    if (!st0->Step())
        return;
    const std::wstring uid = st0->GetText(0), name = st0->GetText(1);
    one::Transaction tx(db);
    auto a = db.Prepare("DELETE FROM bud_alerts WHERE limit_uid IN (SELECT uid FROM bud_limits WHERE item_uid = ?1)");
    a->Bind(1, uid);
    a->Step();
    auto l = db.Prepare("DELETE FROM bud_limits WHERE item_uid = ?1");
    l->Bind(1, uid);
    l->Step();
    auto st = db.Prepare("DELETE FROM bud_items WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"item", uid, one::ChangeAction::Delete, L"Khoản chi tiêu", name, L"");
    Publish();
    core_.Events().Publish({ "budget.items.changed", L"", ItemsPayload(Items()) });
    tx.Commit();
}

void BudgetRepository::MoveItem(int64_t id, int delta)
{
    auto items = Items();
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].id != id)
            continue;
        const int64_t j = static_cast<int64_t>(i) + delta;
        if (j < 0 || j >= static_cast<int64_t>(items.size()))
            return;
        auto& db = core_.Db();
        one::Transaction tx(db);
        std::swap(items[i], items[static_cast<size_t>(j)]);
        for (size_t k = 0; k < items.size(); ++k) {   // đánh số lại 1..n theo thứ tự mới
            auto st = db.Prepare("UPDATE bud_items SET sort_order = ?2 WHERE id = ?1");
            st->Bind(1, items[k].id).Bind(2, static_cast<int64_t>(k + 1));
            st->Step();
            items[k].sortOrder = static_cast<int>(k + 1);
        }
        Publish();
        core_.Events().Publish({ "budget.items.changed", L"", ItemsPayload(items) });
        tx.Commit();
        return;
    }
}

void BudgetRepository::ClearItems()
{
    core_.Db().Exec("DELETE FROM bud_items;");
    Publish();
}

void BudgetRepository::InitialSync()
{
    auto& db = core_.Db();
    if (one::QueryInt(db, "SELECT COUNT(*) FROM bud_items") == 0 &&
        one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name = 'fin_budget_items'") > 0 &&
        one::QueryInt(db, "SELECT COUNT(*) FROM fin_budget_items") > 0) {
        db.Exec("INSERT INTO bud_items(uid, name, active, sort_order) SELECT uid, name, active, sort_order FROM fin_budget_items");
    }
    // Lần đầu có phân loại: các khoản tên có "tiết kiệm / để dành / dự phòng / tích lũy" tự xếp loại Tiết kiệm (sửa lại được).
    if (core_.Settings().GetString("budget.kindsInit", L"").empty()) {
        for (const Item& it : Items()) {
            std::wstring lo = it.name;
            if (!lo.empty())
                ::CharLowerBuffW(lo.data(), static_cast<DWORD>(lo.size()));
            for (const wchar_t* key : { L"tiết kiệm", L"để dành", L"tích lũy", L"tích luỹ" })
                if (lo.find(key) != std::wstring::npos) {
                    auto st = db.Prepare("UPDATE bud_items SET kind = 'saving' WHERE id = ?1");
                    st->Bind(1, it.id);
                    st->Step();
                    break;
                }
        }
        core_.Settings().SetRaw("budget.kindsInit", L"1");
    }
    core_.Events().Post({ "budget.items.changed", L"", ItemsPayload(Items()) });
}

std::wstring BudgetRepository::NameOf(const std::wstring& itemUid)
{
    if (itemUid.empty())
        return kTotalName;
    auto st = core_.Db().Prepare("SELECT name FROM bud_items WHERE uid = ?1");
    st->Bind(1, itemUid);
    if (st->Step())
        return st->GetText(0);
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

int64_t BudgetRepository::SpentInMonth(const one::Date& anyDay)
{
    const one::Date m1 = anyDay.FirstOfMonth();
    one::Date from = m1;
    if (auto p = PeriodOf(MonthKey(m1)); p && p->from && *p->from > from)
        from = *p->from;
    int64_t sum = 0;
    for (const auto& kv : SpentByItem(from, m1.LastOfMonth(), nullptr))
        sum += kv.second;
    return sum;
}

std::vector<MonthStat> BudgetRepository::History(const one::Date& endMonth, int months)
{
    std::vector<MonthStat> out;
    const one::Date last = endMonth.FirstOfMonth();
    for (int i = months - 1; i >= 0; --i) {
        MonthStat m;
        m.month = last.AddMonths(-i);
        for (const Limit& l : Limits(MonthKey(m.month)))
            if (!l.itemUid.empty())
                m.allocated += l.amount;
        m.spent = SpentInMonth(m.month);
        out.push_back(m);
    }
    return out;
}

std::optional<Period> BudgetRepository::PeriodOf(const std::wstring& month)
{
    auto st = core_.Db().Prepare("SELECT month, pool, COALESCE(source, ''), from_date FROM bud_periods WHERE month = ?1");
    st->Bind(1, month);
    if (!st->Step())
        return std::nullopt;
    return Period{ st->GetText(0), st->GetInt64(1), st->GetText(2), st->GetDate(3) };
}

std::vector<Period> BudgetRepository::AllPeriods()
{
    std::vector<Period> v;
    auto st = core_.Db().Prepare("SELECT month, pool, COALESCE(source, ''), from_date FROM bud_periods ORDER BY month");
    while (st->Step())
        v.push_back({ st->GetText(0), st->GetInt64(1), st->GetText(2), st->GetDate(3) });
    return v;
}

void BudgetRepository::SavePeriod(const Period& p)
{
    if (p.month.size() != 7 || p.pool < 0 || p.pool > 1000000000000LL)
        throw one::Error(L"Quỹ tháng không hợp lệ");
    auto st = core_.Db().Prepare("INSERT INTO bud_periods(month, pool, source, from_date) VALUES(?1, ?2, ?3, ?4) "
                                 "ON CONFLICT(month) DO UPDATE SET pool = excluded.pool, source = excluded.source, from_date = excluded.from_date");
    st->Bind(1, p.month).Bind(2, p.pool).Bind(3, p.source).BindDate(4, p.from);
    st->Step();
}

void BudgetRepository::ResetFresh(const std::wstring& month, int64_t pool)
{
    if (month.size() != 7 || pool < 0 || pool > 1000000000000LL)
        throw one::Error(L"Số tiền không hợp lệ");
    auto& db = core_.Db();
    one::Transaction tx(db);
    db.Exec("DELETE FROM bud_alerts; DELETE FROM bud_limits; DELETE FROM bud_periods;");
    SavePeriod({ month, pool, L"", one::Date::Today() });
    core_.History().Record(L"catalog", L"budget", one::ChangeAction::Delete, L"Làm lại chia tiêu dùng", L"xóa thông tin các tháng",
                           L"tháng " + month + L" còn " + one::FormatMoney(pool) + L", chưa chia");
    Publish();
    tx.Commit();
}

int64_t BudgetRepository::CarryIn(const one::Date& anyDay)
{
    const one::Date prev = anyDay.FirstOfMonth().AddMonths(-1);
    auto p = PeriodOf(MonthKey(prev));
    if (!p)
        return 0;
    return p->pool - SpentInMonth(prev);
}

namespace {
int64_t ClosedFundedPrincipal(one::IDatabase& db)
{
    if (one::QueryInt(db, "SELECT COUNT(*) FROM pragma_table_info('sav_deposits') WHERE name = 'funded'") == 0)
        return 0;
    return one::QueryInt(db, "SELECT COALESCE(SUM(principal), 0) FROM sav_deposits WHERE closed = 1 AND funded = 1");
}
} // namespace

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

    const std::wstring key = MonthKey(ov.month);
    one::Date from = ov.month;   // chi tiêu tính từ đầu tháng, hoặc từ ngày "làm lại" nếu có
    if (auto p = PeriodOf(key)) {
        ov.hasPeriod = true;
        ov.pool = p->pool;
        if (p->from && *p->from > from)
            from = *p->from;
    }
    std::map<std::wstring, std::wstring> names;
    const auto spent = SpentByItem(from, last, &names);
    for (const auto& kv : spent)
        ov.totalSpent += kv.second;
    ov.carryIn = CarryIn(ov.month);

    std::set<std::wstring> savingUids;
    {
        auto sv = core_.Db().Prepare("SELECT uid FROM bud_items WHERE kind = 'saving'");
        while (sv->Step())
            savingUids.insert(sv->GetText(0));
    }
    int64_t spendSpent = 0;   // đã chi của các quỹ CHI TIÊU (quỹ tiết kiệm không tính vào "Tổng chi tiêu cả tháng")
    for (const auto& kv : spent)
        if (!savingUids.count(kv.first))
            spendSpent += kv.second;

    // Dòng "Tổng chi tiêu cả tháng" luôn có: nếu bạn không đặt riêng thì tự tính = quỹ tháng (hoặc tổng các khoản đã chia) so với tổng chi mọi khoản.
    std::vector<Limit> limits = Limits(key);
    bool hasTotalLimit = false;
    int64_t allocatedSum = 0;
    for (const Limit& l : limits) {
        if (l.itemUid.empty())
            hasTotalLimit = true;
        else if (!savingUids.count(l.itemUid))
            allocatedSum += l.amount;   // chỉ cộng quỹ chi tiêu
    }
    if (!hasTotalLimit) {
        const int64_t amount = allocatedSum;
        if (amount > 0) {
            Limit t;
            t.month = key;
            t.amount = amount;
            limits.push_back(t);   // id = 0, uid rỗng: dòng mặc định, không sửa / xóa được
        }
    }

    std::set<std::wstring> capped;
    for (const Limit& l : limits) {
        LimitRow r;
        r.limit = l;
        r.name = NameOf(l.itemUid);
        r.saving = !l.itemUid.empty() && savingUids.count(l.itemUid) > 0;
        if (l.itemUid.empty()) {
            r.spent = spendSpent;
        } else {
            auto f = spent.find(l.itemUid);
            r.spent = f == spent.end() ? 0 : f->second;
            capped.insert(l.itemUid);
        }
        r.remaining = l.amount - r.spent;
        r.percent = l.amount > 0 ? static_cast<int>((std::min)(static_cast<int64_t>(9999), r.spent * 100 / l.amount)) : 0;
        r.level = LevelOf(r.spent, l.amount, l.alertPct);
        if (!r.total())
            ov.allocated += l.amount;
        if (current && today.d >= 7)   // những ngày đầu tháng chi một khoản lớn (tiền điện, trọ) sẽ làm dự kiến phóng đại: chờ đủ 7 ngày mới ước tính
            r.projected = r.spent * last.d / today.d;
        else if (past)
            r.projected = r.spent;
        if (r.level == Level::Over)
            ++ov.overCount;
        else if (r.level == Level::Warn)
            ++ov.warnCount;
        ov.rows.push_back(std::move(r));
    }
    for (const LimitRow& r : ov.rows)
        if (!r.total() && !r.saving)
            ov.remainingSum += r.remaining;
    {
        auto& db = core_.Db();
        ov.savingTotal = one::QueryInt(db, "SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE i.kind = 'saving'");
        if (FinanceAvailable())
            ov.savingTotal -= one::QueryInt(db, "SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id "
                                                "JOIN bud_items i ON i.uid = fi.uid WHERE t.kind = 'expense' AND i.kind = 'saving'");
    }
    ov.savingTotal -= ClosedFundedPrincipal(core_.Db());   // sổ đã tất toán: gốc đã về Chờ chia, không còn tính là tiền tiết kiệm
    ov.cash = CashTotal();
    ov.pending = ov.cash - ov.remainingSum - ov.savingTotal;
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

// ---------------------------------------------------------------------------
// Hạn mức
// ---------------------------------------------------------------------------
std::vector<Limit> BudgetRepository::Limits(const std::wstring& month)
{
    std::vector<Limit> v;
    auto st = core_.Db().Prepare(std::string(kLimitSelect) + "WHERE month = ?1 ORDER BY id");
    st->Bind(1, month);
    while (st->Step())
        v.push_back(ReadLimit(*st));
    return v;
}

std::vector<Limit> BudgetRepository::AllLimits()
{
    std::vector<Limit> v;
    auto st = core_.Db().Prepare(std::string(kLimitSelect) + "ORDER BY month, id");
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

std::optional<Limit> BudgetRepository::FindByItem(const std::wstring& itemUid, const std::wstring& month)
{
    auto st = core_.Db().Prepare(std::string(kLimitSelect) + "WHERE month = ?2 AND COALESCE(item_uid, '') = ?1");
    st->Bind(1, itemUid).Bind(2, month);
    if (!st->Step())
        return std::nullopt;
    return ReadLimit(*st);
}

int64_t BudgetRepository::Save(Limit l)
{
    if (l.amount <= 0 || l.amount > 1000000000000LL)
        throw one::Error(L"Số tiền phải lớn hơn 0");
    if (l.alertPct < 1 || l.alertPct > 100)
        throw one::Error(L"Ngưỡng nhắc phải từ 1 đến 100 %");
    if (l.month.empty())
        l.month = MonthKey(one::Date::Today());
    RequireOpenMonth(l.month);
    if (l.id != 0)
        if (auto cur = Get(l.id))
            RequireOpenMonth(cur->month);
    if (auto dup = FindByItem(l.itemUid, l.month); dup && dup->id != l.id)
        throw one::Error(L"Hạng mục này đã được chia trong tháng này");

    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring name = NameOf(l.itemUid);
    const std::wstring desc = l.month + L" · " + name + L" · " + one::FormatMoney(l.amount) + L" · nhắc ở " + std::to_wstring(l.alertPct) + L"%";
    if (l.id == 0) {
        if (l.uid.empty())
            l.uid = one::NewUid();
        auto st = db.Prepare("INSERT INTO bud_limits(uid, item_uid, amount, alert_pct, month, created_at, updated_at) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?6)");
        st->Bind(1, l.uid);
        if (l.itemUid.empty())
            st->Bind(2, nullptr);
        else
            st->Bind(2, l.itemUid);
        st->Bind(3, l.amount).Bind(4, static_cast<int64_t>(l.alertPct)).Bind(5, l.month).Bind(6, one::NowIso());
        st->Step();
        l.id = db.LastInsertId();
        core_.History().Record(L"limit", l.uid, one::ChangeAction::Create, L"Chia ngân sách", L"", desc);
    } else {
        auto old = Get(l.id);
        if (!old)
            throw one::Error(L"Khoản chia này không còn tồn tại");
        l.uid = old->uid;
        auto st = db.Prepare("UPDATE bud_limits SET item_uid = ?2, amount = ?3, alert_pct = ?4, month = ?5, updated_at = ?6 WHERE id = ?1");
        st->Bind(1, l.id);
        if (l.itemUid.empty())
            st->Bind(2, nullptr);
        else
            st->Bind(2, l.itemUid);
        st->Bind(3, l.amount).Bind(4, static_cast<int64_t>(l.alertPct)).Bind(5, l.month).Bind(6, one::NowIso());
        st->Step();
        core_.History().Record(L"limit", l.uid, one::ChangeAction::Update, L"Chia ngân sách",
                               old->month + L" · " + NameOf(old->itemUid) + L" · " + one::FormatMoney(old->amount) + L" · nhắc ở " + std::to_wstring(old->alertPct) + L"%", desc);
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
    RequireOpenMonth(old->month);
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto a = db.Prepare("DELETE FROM bud_alerts WHERE limit_uid = ?1");
    a->Bind(1, old->uid);
    a->Step();
    auto st = db.Prepare("DELETE FROM bud_limits WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"limit", old->uid, one::ChangeAction::Delete, L"Chia ngân sách",
                           old->month + L" · " + NameOf(old->itemUid) + L" · " + one::FormatMoney(old->amount), L"");
    Publish();
    tx.Commit();
}

void BudgetRepository::ClearAll()
{
    core_.Db().Exec("DELETE FROM bud_alerts; DELETE FROM bud_limits; DELETE FROM bud_periods;");
    Publish();
}

// ---------------------------------------------------------------------------
// Chia quỹ tháng
// ---------------------------------------------------------------------------
std::vector<BudgetRepository::FundBalance> BudgetRepository::Wallets()
{
    std::vector<FundBalance> v;
    if (one::QueryInt(core_.Db(), "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('fin_funds', 'fin_v_fund_balances')") < 2)
        return v;
    auto st = core_.Db().Prepare("SELECT f.uid, f.name, b.balance FROM fin_funds f JOIN fin_v_fund_balances b ON b.id = f.id "
                                 "WHERE f.archived = 0 AND f.kind = 'wallet' ORDER BY f.sort_order, f.name");
    while (st->Step())
        v.push_back({ st->GetText(0), st->GetText(1), st->GetInt64(2) });
    return v;
}

int64_t BudgetRepository::CashTotal()
{
    auto& db = core_.Db();
    if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name = 'fin_v_fund_balances'") == 0)
        return 0;
    return one::QueryInt(db, "SELECT COALESCE(SUM(balance), 0) FROM fin_v_fund_balances");
}

// Tiền có thể chia cho tháng này = Chờ chia + phần đang chia trong tháng này (chi tiêu còn lại + quỹ tiết kiệm của tháng này).
// Tiền tiết kiệm đã chuyển từ các tháng trước nằm ngoài (thuộc module Tiết kiệm) nên không tính vào số cần chia.
int64_t BudgetRepository::DivisibleCash(const one::Date& anyDay)
{
    auto& db = core_.Db();
    int64_t savingAll = one::QueryInt(db, "SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE i.kind = 'saving'");
    if (FinanceAvailable())
        savingAll -= one::QueryInt(db, "SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id "
                                       "JOIN bud_items i ON i.uid = fi.uid WHERE t.kind = 'expense' AND i.kind = 'saving'");
    savingAll -= ClosedFundedPrincipal(db);
    int64_t savingThisMonth = 0;
    {
        auto st = db.Prepare("SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE i.kind = 'saving' AND l.month = ?1");
        st->Bind(1, MonthKey(anyDay));
        if (st->Step())
            savingThisMonth = st->GetInt64(0);
    }
    return CashTotal() - (savingAll - savingThisMonth);
}

// Phần còn chờ chia = Chờ chia thực sự: tiền chưa nằm trong quỹ chi tiêu của tháng (đã chia nhưng chưa chi) và chưa nằm trong quỹ tiết kiệm.
// Các quỹ đã chia rồi không tính lại vào số tiền cần chia.
int64_t BudgetRepository::PendingCash(const one::Date& anyDay)
{
    auto& db = core_.Db();
    const std::wstring month = MonthKey(anyDay);
    int64_t wallet = 0;
    {
        auto st = db.Prepare("SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE l.month = ?1 AND i.kind = 'spend'");
        st->Bind(1, month);
        if (st->Step())
            wallet = st->GetInt64(0);
    }
    if (FinanceAvailable()) {
        auto st = db.Prepare("SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id JOIN bud_items i ON i.uid = fi.uid "
                             "WHERE t.kind = 'expense' AND i.kind = 'spend' AND substr(t.txn_date, 1, 7) = ?1 "
                             "AND EXISTS (SELECT 1 FROM bud_limits l2 WHERE l2.item_uid = i.uid AND l2.month = ?1)");
        st->Bind(1, month);
        if (st->Step())
            wallet -= st->GetInt64(0);
    }
    int64_t savingThisMonth = 0;
    {
        auto st = db.Prepare("SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE i.kind = 'saving' AND l.month = ?1");
        st->Bind(1, month);
        if (st->Step())
            savingThisMonth = st->GetInt64(0);
    }
    return DivisibleCash(anyDay) - wallet - savingThisMonth;
}

// Nguồn chia duy nhất là "Chờ chia": mọi khoản thu vào đó trước, rồi chia sang các khoản quỹ.
std::vector<Source> BudgetRepository::Sources(const one::Date& anyDay)
{
    return { Source{ false, L"pending", L"Chờ chia", (std::max)(static_cast<int64_t>(0), PendingCash(anyDay)), false } };
}

std::vector<Source> BudgetRepository::SourcesLegacy(const one::Date& anyDay)
{
    std::vector<Source> v;
    for (const auto& w : Wallets())
        v.push_back({ false, w.uid, w.name, w.balance, false });
    if (!FinanceAvailable() || one::QueryInt(core_.Db(), "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('fin_income_sources', 'fin_income_rates')") < 2)
        return v;
    auto st = core_.Db().Prepare(
        "SELECT s.uid, s.name, "
        "COALESCE((SELECT SUM(t.amount) FROM fin_transactions t WHERE t.kind = 'income' AND t.income_source_id = s.id "
        "          AND substr(t.txn_date, 1, 7) = ?1), 0), "
        "COALESCE((SELECT r.amount FROM fin_income_rates r WHERE r.source_id = s.id AND r.effective_from <= ?2 "
        "          ORDER BY r.effective_from DESC LIMIT 1), 0) "
        "FROM fin_income_sources s WHERE s.active = 1 AND s.kind = 'salary' ORDER BY s.sort_order, s.name");
    st->Bind(1, MonthKey(anyDay)).BindDate(2, anyDay.FirstOfMonth().LastOfMonth());
    while (st->Step()) {
        const int64_t actual = st->GetInt64(2), rate = st->GetInt64(3);
        v.push_back({ true, st->GetText(0), st->GetText(1), actual > 0 ? actual : rate, actual > 0 });
    }
    return v;
}

std::optional<Source> BudgetRepository::CurrentSource(const one::Date& anyDay)
{
    const std::wstring key = core_.Settings().GetString("budget.source", L"");
    if (key.empty())
        return std::nullopt;
    for (const Source& s : Sources(anyDay))
        if (s.Key() == key)
            return s;
    return std::nullopt;
}

int64_t BudgetRepository::PreviousAmount(const std::wstring& itemUid, const std::wstring& month)
{
    auto st = core_.Db().Prepare("SELECT amount FROM bud_limits WHERE COALESCE(item_uid, '') = ?1 AND month < ?2 ORDER BY month DESC LIMIT 1");
    st->Bind(1, itemUid).Bind(2, month);
    return st->Step() ? st->GetInt64(0) : 0;
}

int64_t BudgetRepository::PlannedAmount(const std::wstring& itemUid)
{
    if (!FinanceAvailable() || itemUid.empty() ||
        one::QueryInt(core_.Db(), "SELECT COUNT(*) FROM sqlite_master WHERE name = 'fin_budget_amounts'") == 0)
        return 0;
    auto st = core_.Db().Prepare("SELECT a.amount FROM fin_budget_amounts a JOIN fin_budget_items i ON i.id = a.budget_item_id "
                                 "WHERE i.uid = ?1 AND a.effective_from <= ?2 ORDER BY a.effective_from DESC LIMIT 1");
    st->Bind(1, itemUid).BindDate(2, one::Date::Today());
    return st->Step() ? st->GetInt64(0) : 0;
}

std::wstring BudgetRepository::SurplusItemUid()
{
    return core_.Settings().GetString("budget.surplusItem", L"");
}

void BudgetRepository::SaveAllocation(const std::wstring& month, const std::wstring& sourceKey, int64_t pool,
                                      const std::vector<std::pair<std::wstring, int64_t>>& amounts, const std::wstring& surplusItemUid)
{
    if (month.size() != 7)
        throw one::Error(L"Tháng không hợp lệ");
    RequireOpenMonth(month);
    for (const auto& kv : amounts)
        if (kv.first.empty() || kv.second < 0 || kv.second > 1000000000000LL)
            throw one::Error(L"Số tiền chia không hợp lệ");
    auto& db = core_.Db();
    one::Transaction tx(db);
    int64_t total = 0;
    int kept = 0, removed = 0;
    for (const auto& kv : amounts) {   // số tiền ở đây là phần CHIA THÊM: cộng dồn vào khoản đã có, không động tới khoản không được chia thêm
        auto existing = FindByItem(kv.first, month);
        if (kv.second == 0)
            continue;
        total += kv.second;
        ++kept;
        if (existing) {
            auto u = db.Prepare("UPDATE bud_limits SET amount = ?2, updated_at = ?3 WHERE id = ?1");
            u->Bind(1, existing->id).Bind(2, existing->amount + kv.second).Bind(3, one::NowIso());
            u->Step();
        } else {
            auto i = db.Prepare("INSERT INTO bud_limits(uid, item_uid, amount, alert_pct, month, created_at, updated_at) VALUES(?1, ?2, ?3, 80, ?4, ?5, ?5)");
            i->Bind(1, one::NewUid()).Bind(2, kv.first).Bind(3, kv.second).Bind(4, month).Bind(5, one::NowIso());
            i->Step();
        }
    }
    {
        const auto cur = PeriodOf(month);
        SavePeriod({ month, (cur ? cur->pool : 0) + pool, sourceKey, cur ? cur->from : std::nullopt });
    }
    core_.Settings().SetRaw("budget.source", sourceKey);
    core_.Settings().SetRaw("budget.surplusItem", surplusItemUid);
    core_.History().Record(L"catalog", L"budget", one::ChangeAction::Update, L"Chia ngân sách tháng " + month, L"",
                           L"chia thêm " + one::FormatMoney(pool) + L" · " + std::to_wstring(kept) + L" khoản · đã chia " + one::FormatMoney(total) +
                               (removed ? L" · bỏ " + std::to_wstring(removed) + L" khoản" : L""));
    Publish();
    tx.Commit();
    try {
        CheckAlerts();
    } catch (...) {
    }
}

// ---------------------------------------------------------------------------
// Nhắc nhở
// ---------------------------------------------------------------------------
void BudgetRepository::CheckAlerts()
{
    if (!FinanceAvailable())
        return;
    const one::Date today = one::Date::Today();
    const Overview ov = Compute(today);
    const std::wstring month = MonthKey(ov.month);
    auto& db = core_.Db();
    for (const LimitRow& r : ov.rows) {
        if (r.saving)
            continue;   // quỹ tiết kiệm không có cảnh báo chi tiêu
        const int now = r.level == Level::Over ? 2 : (r.level == Level::Warn ? 1 : 0);
        int stored = 0;
        {
            auto st = db.Prepare("SELECT level FROM bud_alerts WHERE month = ?1 AND limit_uid = ?2");
            st->Bind(1, month).Bind(2, r.limit.uid);
            if (st->Step())
                stored = st->GetInt(0);
        }
        if (now == stored)
            continue;
        {
            auto st = db.Prepare("INSERT INTO bud_alerts(month, limit_uid, level) VALUES(?1, ?2, ?3) "
                                 "ON CONFLICT(month, limit_uid) DO UPDATE SET level = excluded.level");
            st->Bind(1, month).Bind(2, r.limit.uid).Bind(3, static_cast<int64_t>(now));
            st->Step();
        }
        if (now < stored)
            continue;   // số chia vừa được nâng lên: chỉ cập nhật trạng thái, không báo
        std::wstring text;
        if (now == 2) {
            text = L"Đã dùng hết " + one::FormatMoney(r.limit.amount) + L" được chia: đã chi " + one::FormatMoney(r.spent) + L" (vượt " +
                   one::FormatMoney(r.spent - r.limit.amount) + L"). Phần vượt sẽ bị trừ vào quỹ tháng sau.";
        } else {
            text = L"Đã dùng " + std::to_wstring(r.percent) + L"% (" + one::FormatMoney(r.spent) + L" / " + one::FormatMoney(r.limit.amount) +
                   L"), còn " + one::FormatMoney(r.remaining) + L".";
            if (ov.daysLeft > 0)
                text += L" Còn " + std::to_wstring(ov.daysLeft) + L" ngày nữa hết tháng.";
        }
        core_.Notifier().Notify((now == 2 ? L"Hết khoản chia · " : L"Sắp hết khoản chia · ") + r.name, text, one::NotifyLevel::Warning,
                                one::OpenTarget{ kModuleId, one::ViewRequest{} });
    }
}

} // namespace budget
