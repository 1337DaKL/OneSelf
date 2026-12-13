#include "pch.h"
#include "Modules/Finance/Service/FinanceService.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"

namespace finance {

using one::FormatMoney;

namespace {
one::LookupColumn Col(const char* column, const wchar_t* label, one::LookupColumnType type, bool required = false,
                      const wchar_t* def = L"")
{
    one::LookupColumn c;
    c.column = column;
    c.label = label;
    c.type = type;
    c.required = required;
    c.defaultValue = def;
    return c;
}
} // namespace

FinanceService::FinanceService(one::ICoreServices& core) : core_(core), repo_(core.Db()), deposits_(core)
{
}

void FinanceService::Publish(const char* topic, one::Json payload)
{
    core_.Events().Publish({ topic, L"", std::move(payload) });
}

std::wstring FinanceService::FundName(int64_t id)
{
    auto f = repo_.GetFund(id);
    return f ? f->name : L"?";
}

std::vector<Transaction> FinanceService::Transactions(int yyyymm, std::optional<int64_t> fundId)
{
    if (yyyymm == 0)
        return repo_.ListTransactions(std::nullopt, std::nullopt, fundId);
    const Date first(yyyymm / 100, yyyymm % 100, 1);
    return repo_.ListTransactions(first, first.LastOfMonth(), fundId);
}

MonthSummary FinanceService::SummaryFor(int year, int month)
{
    const Date first(year, month, 1);
    return repo_.Summarize(first, first.LastOfMonth());
}

// ===========================================================================
// Giao dịch
// ===========================================================================

void FinanceService::Validate(const Transaction& t)
{
    if (t.amount <= 0)
        throw one::Error(L"Số tiền phải lớn hơn 0");
    if (!t.date.IsValid())
        throw one::Error(L"Ngày giao dịch không hợp lệ");
    auto checkFund = [&](const std::optional<int64_t>& id, const wchar_t* what) {
        if (!id)
            throw one::Error(std::wstring(L"Chưa chọn ") + what);
        if (!repo_.GetFund(*id))
            throw one::Error(std::wstring(what) + L" không tồn tại");
    };
    switch (t.kind) {
    case TxnKind::Income:
        checkFund(t.toFund, L"quỹ nhận tiền");
        if (t.fromFund)
            throw one::Error(L"Giao dịch thu không có quỹ nguồn");
        break;
    case TxnKind::Expense:
        checkFund(t.fromFund, L"quỹ chi tiền");
        if (t.toFund)
            throw one::Error(L"Giao dịch chi không có quỹ nhận");
        break;
    case TxnKind::Transfer:
        checkFund(t.fromFund, L"quỹ nguồn");
        checkFund(t.toFund, L"quỹ nhận");
        if (*t.fromFund == *t.toFund)
            throw one::Error(L"Quỹ nguồn và quỹ nhận phải khác nhau");
        break;
    }
}

std::wstring FinanceService::Describe(const Transaction& t)
{
    std::wstring s = TxnKindLabel(t.kind) + L" " + FormatMoney(t.amount) + L" ngày " + t.date.ToDisplay();
    if (t.fromFund)
        s += L", từ " + FundName(*t.fromFund);
    if (t.toFund)
        s += L", vào " + FundName(*t.toFund);
    if (!t.description.empty())
        s += L" — " + t.description;
    return s;
}

namespace {
// Chỉ thu / chi của THÁNG HIỆN TẠI được thêm, sửa, xóa: tháng trước đã khóa, tháng sau chưa đến.
void RequireOpenMonth(const Date& d, const wchar_t* what)
{
    const Date first = Date::Today().FirstOfMonth();
    const Date last = first.LastOfMonth();
    if (!d.IsValid())
        return;
    const std::wstring label = std::to_wstring(d.m) + L"/" + std::to_wstring(d.y);
    if (d < first)
        throw one::Error(L"Tháng " + label + L" đã khóa: không " + what + L" giao dịch của các tháng trước. Số liệu tháng trước được giữ nguyên.");
    if (last < d)
        throw one::Error(L"Tháng " + label + L" chưa đến: không " + what + L" giao dịch của các tháng sau. Chỉ ghi thu / chi của tháng hiện tại.");
}
} // namespace

int64_t FinanceService::SaveTransaction(Transaction t)
{
    // Chuẩn hóa theo loại để không lưu trường thừa.
    if (t.kind == TxnKind::Income) {
        t.fromFund.reset();
        t.budgetItem.reset();
    } else {
        t.incomeSource.reset();
        if (t.kind == TxnKind::Expense)
            t.toFund.reset();
    }
    Validate(t);
    RequireOpenMonth(t.date, L"thêm hay sửa");

    one::Transaction tx(core_.Db());
    if (t.id == 0) {
        if (t.uid.empty())
            t.uid = one::NewUid();
        t.id = repo_.InsertTransaction(t);
        core_.History().Record(L"txn", t.uid, one::ChangeAction::Create, L"Giao dịch", L"", Describe(t));
        Publish("finance.transaction.added", { { "uid", one::ToUtf8(t.uid) }, { "kind", TxnKindCode(t.kind) },
                                               { "amount", t.amount }, { "date", t.date.ToIso() } });
    } else {
        auto old = repo_.GetTransaction(t.id);
        if (!old)
            throw one::Error(L"Giao dịch không còn tồn tại");
        RequireOpenMonth(old->date, L"sửa");
        t.uid = old->uid;
        t.batch = old->batch;
        repo_.UpdateTransaction(t);
        core_.History().Record(L"txn", t.uid, one::ChangeAction::Update, L"Giao dịch", Describe(*old), Describe(t));
        Publish("finance.transaction.updated", { { "uid", one::ToUtf8(t.uid) }, { "amount", t.amount } });
    }
    tx.Commit();
    return t.id;
}

int64_t FinanceService::EnsureIncomeSource(const std::wstring& name)
{
    const wchar_t* ws = L" \t\r\n";
    const size_t a = name.find_first_not_of(ws);
    if (a == std::wstring::npos)
        throw one::Error(L"Chưa nhập nguồn thu");
    const std::wstring clean = name.substr(a, name.find_last_not_of(ws) - a + 1);
    auto& db = core_.Db();
    auto st = db.Prepare("SELECT id FROM fin_income_sources WHERE name = ?1 COLLATE NOCASE LIMIT 1");
    st->Bind(1, clean);
    if (st->Step()) {
        const int64_t id = st->GetInt64(0);
        auto up = db.Prepare("UPDATE fin_income_sources SET active = 1 WHERE id = ?1");   // nguồn từng ngừng dùng mà nay ghi lại thì bật lại
        up->Bind(1, id);
        up->Step();
        return id;
    }
    const int64_t fund = PendingFundId();
    const int64_t next = one::QueryInt(db, "SELECT COALESCE(MAX(sort_order), 0) + 1 FROM fin_income_sources");
    auto ins = db.Prepare("INSERT INTO fin_income_sources(uid, name, kind, default_fund_id, active, sort_order) VALUES(?1, ?2, 'other', ?3, 1, ?4)");
    ins->Bind(1, one::NewUid()).Bind(2, clean).Bind(3, fund).Bind(4, next);
    ins->Step();
    return db.LastInsertId();
}

FinanceService::MoneyPools FinanceService::Pools()
{
    MoneyPools p;
    auto& db = core_.Db();
    if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name = 'fin_v_fund_balances'") > 0)
        p.cash = one::QueryInt(db, "SELECT COALESCE(SUM(balance), 0) FROM fin_v_fund_balances");
    if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('bud_limits', 'bud_items')") >= 2) {
        p.hasBudget = true;
        const Date today = Date::Today();
        wchar_t mk[16];
        swprintf_s(mk, L"%04d-%02d", today.y, today.m);
        auto one1 = [&](const char* sql) {
            auto st = db.Prepare(sql);
            st->Bind(1, std::wstring(mk));
            return st->Step() ? st->GetInt64(0) : static_cast<int64_t>(0);
        };
        const int64_t alloc = one1("SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE l.month = ?1 AND i.kind = 'spend'");
        const int64_t spent = one1("SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id JOIN bud_items i ON i.uid = fi.uid "
                                   "WHERE t.kind = 'expense' AND i.kind = 'spend' AND substr(t.txn_date, 1, 7) = ?1 "
                                   "AND EXISTS (SELECT 1 FROM bud_limits l2 WHERE l2.item_uid = i.uid AND l2.month = ?1)");
        p.wallet = alloc - spent;
        p.saving = one::QueryInt(db, "SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE i.kind = 'saving'") -
                   one::QueryInt(db, "SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id "
                                     "JOIN bud_items i ON i.uid = fi.uid WHERE t.kind = 'expense' AND i.kind = 'saving'");
        if (one::QueryInt(db, "SELECT COUNT(*) FROM pragma_table_info('sav_deposits') WHERE name = 'funded'") > 0)
            p.saving -= one::QueryInt(db, "SELECT COALESCE(SUM(principal), 0) FROM sav_deposits WHERE closed = 1 AND funded = 1");
    }
    p.pending = p.cash - p.wallet - p.saving;
    return p;
}

int64_t FinanceService::PendingFundId()
{
    auto& db = core_.Db();
    auto st = db.Prepare("SELECT id FROM fin_funds WHERE name = ?1 AND archived = 0 LIMIT 1");
    st->Bind(1, std::wstring(L"Chờ chia"));
    if (st->Step())
        return st->GetInt64(0);
    auto ins = db.Prepare("INSERT INTO fin_funds(uid, name, kind, opening_balance, opening_date, archived, sort_order) VALUES(?1, ?2, 'wallet', 0, ?3, 0, 0)");
    ins->Bind(1, one::NewUid()).Bind(2, std::wstring(L"Chờ chia")).BindDate(3, Date::Today());
    ins->Step();
    return db.LastInsertId();
}

void FinanceService::ClearAllData()
{
    auto& db = core_.Db();
    one::Transaction tx(db);
    // Thứ tự: bảng con trước, bảng cha sau.
    db.Exec("DELETE FROM fin_transactions; DELETE FROM fin_salary_splits; DELETE FROM fin_savings_plan_points; DELETE FROM fin_savings_plans; "
            "DELETE FROM fin_planned_expenses; DELETE FROM fin_deposits; DELETE FROM fin_budget_allocations; DELETE FROM fin_budget_amounts; "
            "DELETE FROM fin_budget_items; DELETE FROM fin_income_rates; DELETE FROM fin_income_sources; DELETE FROM fin_funds;");
    PendingFundId();   // giữ lại quỹ "Chờ chia" trống: thu / chi cần có quỹ để ghi vào
    core_.History().Record(L"catalog", L"finance", one::ChangeAction::Delete, L"Xóa toàn bộ dữ liệu Thu-Chi", L"", L"theo yêu cầu của người dùng");
    Publish("finance.catalog.changed", { { "table", "all" } });
    Publish("finance.data.cleared", one::Json::object());
    tx.Commit();
}

void FinanceService::DeleteTransaction(int64_t id)
{
    auto t = repo_.GetTransaction(id);
    if (!t)
        return;
    RequireOpenMonth(t->date, L"xóa");
    one::Transaction tx(core_.Db());
    // Khoản chi dự kiến đã gắn giao dịch này -> quay lại trạng thái "Dự kiến".
    for (auto& p : repo_.ListPlanned()) {
        if (p.transactionId == id) {
            p.transactionId.reset();
            p.status = PlannedStatus::Planned;
            repo_.UpdatePlanned(p);
        }
    }
    repo_.DeleteTransaction(id);
    core_.History().Record(L"txn", t->uid, one::ChangeAction::Delete, L"Giao dịch", Describe(*t), L"");
    Publish("finance.transaction.deleted", { { "uid", one::ToUtf8(t->uid) } });
    tx.Commit();
}

// ===========================================================================
// Chia lương
// ===========================================================================

SplitPlan FinanceService::PrepareSplit(int64_t sourceId, const Date& date, const std::map<int64_t, int64_t>* overrides)
{
    SplitPlan plan;
    plan.date = date;
    plan.period = PeriodOf(date);
    std::optional<IncomeSource> src;
    for (auto& s : repo_.ListIncomeSources())
        if (s.id == sourceId)
            src = s;
    if (!src)
        throw one::Error(L"Chưa chọn nguồn thu");
    plan.sourceId = src->id;
    plan.sourceName = src->name;
    plan.walletFundId = src->fundId;
    plan.alreadyDone = repo_.IsSplitDone(plan.period, src->id);
    if (auto rate = src->RateAt(date))
        plan.income = *rate;
    else
        plan.warnings.push_back(L"Nguồn thu \"" + src->name + L"\" chưa có mức tiền áp dụng cho ngày " + date.ToDisplay());

    const std::wstring wallet = FundName(plan.walletFundId);
    int64_t totalBudget = 0;
    for (const auto& b : repo_.ListBudgetItems()) {
        if (!b.active)
            continue;
        int64_t amount = b.AmountAt(date);
        if (overrides) {
            auto f = overrides->find(b.id);
            if (f != overrides->end())
                amount = f->second;
        }
        if (amount <= 0)
            continue;
        totalBudget += amount;
        if (!b.IsSaving()) {
            plan.lines.push_back({ b.name + L" — chi tiêu, ở lại " + wallet, amount, std::nullopt, b.id });
            plan.spending += amount;
            continue;
        }
        int64_t rest = amount;
        for (const auto& a : b.allocations) {
            int64_t part = 0;
            switch (a.mode) {
            case AllocMode::Fixed:     part = (std::min)(a.value, rest); break;
            case AllocMode::Percent:   part = (std::min)(amount * a.value / 100, rest); break;
            case AllocMode::Remainder: part = rest; break;
            }
            if (part <= 0)
                continue;
            rest -= part;
            if (a.fundId == plan.walletFundId) {
                plan.lines.push_back({ b.name + L" — ở lại " + wallet, part, std::nullopt, b.id });
                plan.spending += part;
            } else {
                plan.lines.push_back({ b.name + L" → " + FundName(a.fundId), part, a.fundId, b.id });
                plan.transferred += part;
            }
        }
        if (rest > 0) {
            plan.lines.push_back({ b.name + L" — phần chưa phân bổ, ở lại " + wallet, rest, std::nullopt, b.id });
            plan.spending += rest;
        }
    }
    plan.unallocated = plan.income - totalBudget;
    if (plan.unallocated < 0)
        plan.warnings.push_back(L"Tổng ngân sách vượt thu nhập " + FormatMoney(-plan.unallocated) +
                                L" — số chuyển quỹ vẫn thực hiện, ví sẽ bị âm nếu chi hết.");
    if (plan.alreadyDone)
        plan.warnings.push_back(L"Đã chia lương kỳ " + plan.period.substr(5, 2) + L"/" + plan.period.substr(0, 4) +
                                L" cho nguồn này rồi.");
    return plan;
}

void FinanceService::ExecuteSplit(const SplitPlan& plan)
{
    if (repo_.IsSplitDone(plan.period, plan.sourceId))
        throw one::Error(L"Kỳ lương này đã được chia rồi");
    if (plan.income <= 0)
        throw one::Error(L"Chưa có mức lương áp dụng cho kỳ này");

    const std::wstring batch = one::NewUid();
    const std::wstring label = plan.period.substr(5, 2) + L"/" + plan.period.substr(0, 4);
    one::Transaction tx(core_.Db());
    one::ChangeBatch hb(core_.History(), L"Chia lương " + label);

    Transaction income;
    income.uid = one::NewUid();
    income.date = plan.date;
    income.kind = TxnKind::Income;
    income.amount = plan.income;
    income.toFund = plan.walletFundId;
    income.incomeSource = plan.sourceId;
    income.description = plan.sourceName + L" " + label;
    income.batch = batch;
    Validate(income);
    repo_.InsertTransaction(income);
    core_.History().Record(L"txn", income.uid, one::ChangeAction::Create, L"Giao dịch", L"", Describe(income));

    for (const auto& line : plan.lines) {
        if (!line.toFund || line.amount <= 0)
            continue;
        Transaction t;
        t.uid = one::NewUid();
        t.date = plan.date;
        t.kind = TxnKind::Transfer;
        t.amount = line.amount;
        t.fromFund = plan.walletFundId;
        t.toFund = line.toFund;
        t.budgetItem = line.budgetItemId;
        t.description = L"Chia lương " + label + L": " + line.text;
        t.batch = batch;
        Validate(t);
        repo_.InsertTransaction(t);
        core_.History().Record(L"txn", t.uid, one::ChangeAction::Create, L"Giao dịch", L"", Describe(t));
    }
    repo_.InsertSplit(plan.period, plan.sourceId, plan.income, batch);
    Publish("finance.salary.split", { { "period", one::ToUtf8(plan.period) }, { "income", plan.income },
                                      { "transferred", plan.transferred } });
    tx.Commit();
}

// ===========================================================================
// Danh mục
// ===========================================================================

int64_t FinanceService::SaveBudget(BudgetItem b)
{
    if (b.name.empty())
        throw one::Error(L"Khoản ngân sách cần có tên");
    std::sort(b.amounts.begin(), b.amounts.end(), [](const auto& x, const auto& y) { return x.from < y.from; });
    for (size_t i = 1; i < b.amounts.size(); ++i)
        if (b.amounts[i].from == b.amounts[i - 1].from)
            throw one::Error(L"Có hai mức tiền cùng ngày áp dụng " + b.amounts[i].from.ToDisplay());
    int remainders = 0;
    for (const auto& a : b.allocations) {
        if (!repo_.GetFund(a.fundId))
            throw one::Error(L"Quỹ trong phân bổ không tồn tại");
        if (a.mode == AllocMode::Percent && (a.value < 0 || a.value > 100))
            throw one::Error(L"Phần trăm phân bổ phải từ 0 đến 100");
        if (a.mode == AllocMode::Remainder)
            ++remainders;
    }
    if (remainders > 1)
        throw one::Error(L"Chỉ được một dòng \"phần còn lại\" trong phân bổ");

    one::Transaction tx(core_.Db());
    if (b.id == 0) {
        if (b.uid.empty())
            b.uid = one::NewUid();
        b.id = repo_.InsertBudget(b, repo_.NextBudgetOrder());
        core_.History().Record(L"budget", b.uid, one::ChangeAction::Create, L"Tên", L"", b.name);
    } else {
        repo_.UpdateBudget(b);
        const int64_t now = b.AmountAt(Date::Today());
        core_.History().Record(L"budget", b.uid, one::ChangeAction::Update, L"Khoản ngân sách", L"",
                               b.name + L": " + FormatMoney(now) + L"/tháng" + (b.active ? L"" : L" (ngừng dùng)"));
    }
    Publish("finance.catalog.changed", { { "table", "fin_budget_items" } });
    tx.Commit();
    return b.id;
}

bool FinanceService::DeleteBudget(int64_t id)
{
    std::optional<BudgetItem> b;
    for (auto& x : repo_.ListBudgetItems())
        if (x.id == id)
            b = x;
    if (!b)
        return true;
    one::Transaction tx(core_.Db());
    bool deleted = false;
    if (repo_.CountBudgetUsage(id) > 0) {
        b->active = false;
        repo_.UpdateBudget(*b);
        core_.History().Record(L"budget", b->uid, one::ChangeAction::Update, L"Trạng thái", L"Đang dùng", L"Ngừng dùng");
    } else {
        repo_.DeleteBudget(id);
        core_.History().Record(L"budget", b->uid, one::ChangeAction::Delete, L"Tên", b->name, L"");
        deleted = true;
    }
    Publish("finance.catalog.changed", { { "table", "fin_budget_items" } });
    tx.Commit();
    return deleted;
}

void FinanceService::MoveBudget(int64_t id, int delta)
{
    auto items = repo_.ListBudgetItems();
    auto it = std::find_if(items.begin(), items.end(), [&](const BudgetItem& b) { return b.id == id; });
    if (it == items.end())
        return;
    const ptrdiff_t idx = it - items.begin(), target = idx + delta;
    if (target < 0 || target >= static_cast<ptrdiff_t>(items.size()))
        return;
    std::swap(items[static_cast<size_t>(idx)], items[static_cast<size_t>(target)]);
    one::Transaction tx(core_.Db());
    for (size_t i = 0; i < items.size(); ++i)
        repo_.SetBudgetOrder(items[i].id, static_cast<int>(i) + 1);
    Publish("finance.catalog.changed", { { "table", "fin_budget_items" } });
    tx.Commit();
}

int64_t FinanceService::SaveSource(IncomeSource s)
{
    if (s.name.empty())
        throw one::Error(L"Nguồn thu cần có tên");
    if (!repo_.GetFund(s.fundId))
        throw one::Error(L"Chưa chọn quỹ nhận tiền");
    std::sort(s.rates.begin(), s.rates.end(), [](const auto& x, const auto& y) { return x.from < y.from; });
    for (size_t i = 1; i < s.rates.size(); ++i)
        if (s.rates[i].from == s.rates[i - 1].from)
            throw one::Error(L"Có hai mức thu nhập cùng ngày áp dụng " + s.rates[i].from.ToDisplay());

    const auto all = repo_.ListIncomeSources();
    one::Transaction tx(core_.Db());
    if (s.id == 0) {
        if (s.uid.empty())
            s.uid = one::NewUid();
        s.id = repo_.InsertSource(s, static_cast<int>(all.size()) + 1);
        core_.History().Record(L"source", s.uid, one::ChangeAction::Create, L"Tên", L"", s.name);
    } else {
        int order = 1;
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].id == s.id)
                order = static_cast<int>(i) + 1;
        std::wstring oldRate, newRate;
        for (const auto& o : all)
            if (o.id == s.id && o.RateAt(Date::Today()))
                oldRate = FormatMoney(*o.RateAt(Date::Today()));
        if (auto r = s.RateAt(Date::Today()))
            newRate = FormatMoney(*r);
        repo_.UpdateSource(s, order);
        core_.History().Record(L"source", s.uid, one::ChangeAction::Update, L"Mức hiện hành", oldRate, newRate);
    }
    Publish("finance.catalog.changed", { { "table", "fin_income_sources" } });
    tx.Commit();
    return s.id;
}

bool FinanceService::DeleteSource(int64_t id)
{
    if (repo_.CountSourceUsage(id) > 0)
        return false;
    one::Transaction tx(core_.Db());
    for (const auto& s : repo_.ListIncomeSources())
        if (s.id == id)
            core_.History().Record(L"source", s.uid, one::ChangeAction::Delete, L"Tên", s.name, L"");
    repo_.DeleteSource(id);
    Publish("finance.catalog.changed", { { "table", "fin_income_sources" } });
    tx.Commit();
    return true;
}

one::LookupDescriptor FinanceService::FundLookup() const
{
    using T = one::LookupColumnType;
    one::LookupDescriptor d;
    d.moduleId = kModuleId;
    d.entityType = L"fund";
    d.title = L"Quỹ";
    d.table = "fin_funds";
    auto kind = Col("kind", L"Loại", T::Choice, true, L"saving");
    kind.choices = { { "saving", L"Quỹ tiết kiệm" }, { "wallet", L"Ví chi tiêu" } };
    auto target = Col("target_amount", L"Mục tiêu số dư", T::Money);
    target.maxValue = 10'000'000'000'000;
    auto opening = Col("opening_balance", L"Số dư đầu", T::Money, true, L"0");
    opening.maxValue = 10'000'000'000'000;
    auto archived = Col("archived", L"Ngừng dùng", T::Bool);
    d.columns = { Col("name", L"Tên", T::Text, true), kind, Col("color", L"Màu", T::Color, false, L"#188038"), target,
                  opening, Col("opening_date", L"Ngày số dư đầu", T::Date, true), archived };
    d.inUseSql =
        "SELECT (SELECT COUNT(*) FROM fin_transactions WHERE from_fund_id = ?1 OR to_fund_id = ?1)"
        " + (SELECT COUNT(*) FROM fin_income_sources WHERE default_fund_id = ?1)"
        " + (SELECT COUNT(*) FROM fin_budget_allocations WHERE fund_id = ?1)"
        " + (SELECT COUNT(*) FROM fin_planned_expenses WHERE fund_id = ?1)"
        " + (SELECT COUNT(*) FROM fin_savings_plans WHERE fund_id = ?1)";
    d.changedTopic = "finance.catalog.changed";
    return d;
}

// ===========================================================================
// Chi lớn dự kiến
// ===========================================================================

int64_t FinanceService::SavePlanned(PlannedExpense p)
{
    if (p.title.empty())
        throw one::Error(L"Khoản chi cần có tên");
    if (p.estimated && *p.estimated < 0)
        throw one::Error(L"Số tiền dự kiến không được âm");
    if (p.estimated && p.maxAmount && *p.maxAmount < *p.estimated)
        throw one::Error(L"Mức tối đa phải lớn hơn hoặc bằng mức dự kiến");
    if (p.fundId && !repo_.GetFund(*p.fundId))
        throw one::Error(L"Quỹ không tồn tại");
    if (!p.link.empty() && !one::EntityRef::Parse(p.link))
        throw one::Error(L"Liên kết phải dạng module:loại:id");
    if (p.due && p.dueMonth)
        p.due = p.due->LastOfMonth();

    one::Transaction tx(core_.Db());
    if (p.id == 0) {
        if (p.uid.empty())
            p.uid = one::NewUid();
        p.id = repo_.InsertPlanned(p, repo_.NextPlannedOrder());
        core_.History().Record(L"planned", p.uid, one::ChangeAction::Create, L"Khoản chi", L"", p.title);
    } else {
        auto old = repo_.GetPlanned(p.id);
        if (!old)
            throw one::Error(L"Khoản chi không còn tồn tại");
        p.uid = old->uid;
        repo_.UpdatePlanned(p);
        if (old->status != p.status)
            core_.History().Record(L"planned", p.uid, one::ChangeAction::Update, L"Trạng thái",
                                   PlannedStatusLabel(old->status), PlannedStatusLabel(p.status));
        if (old->estimated != p.estimated)
            core_.History().Record(L"planned", p.uid, one::ChangeAction::Update, L"Dự kiến",
                                   old->estimated ? FormatMoney(*old->estimated) : L"",
                                   p.estimated ? FormatMoney(*p.estimated) : L"");
        if (old->due != p.due)
            core_.History().Record(L"planned", p.uid, one::ChangeAction::Update, L"Hạn",
                                   old->due ? old->due->ToDisplay() : L"", p.due ? p.due->ToDisplay() : L"");
    }
    Publish("finance.planned.updated", { { "uid", one::ToUtf8(p.uid) } });
    tx.Commit();
    return p.id;
}

void FinanceService::DeletePlanned(int64_t id)
{
    auto p = repo_.GetPlanned(id);
    if (!p)
        return;
    one::Transaction tx(core_.Db());
    repo_.DeletePlanned(id);
    core_.History().Record(L"planned", p->uid, one::ChangeAction::Delete, L"Khoản chi", p->title, L"");
    Publish("finance.planned.updated", { { "uid", one::ToUtf8(p->uid) } });
    tx.Commit();
}

int64_t FinanceService::RecordPlannedPaid(int64_t plannedId, Transaction expense)
{
    auto p = repo_.GetPlanned(plannedId);
    if (!p)
        throw one::Error(L"Khoản chi không còn tồn tại");
    one::Transaction tx(core_.Db());
    expense.id = 0;
    expense.kind = TxnKind::Expense;
    const int64_t txnId = SaveTransaction(expense);
    p->status = PlannedStatus::Done;
    p->transactionId = txnId;
    repo_.UpdatePlanned(*p);
    core_.History().Record(L"planned", p->uid, one::ChangeAction::Update, L"Trạng thái", PlannedStatusLabel(PlannedStatus::Planned),
                           L"Đã chi " + FormatMoney(expense.amount));
    Publish("finance.planned.paid", { { "uid", one::ToUtf8(p->uid) }, { "amount", expense.amount },
                                      { "link", one::ToUtf8(p->link) } });
    tx.Commit();
    return txnId;
}

// ===========================================================================
// Đường tích lũy
// ===========================================================================

int64_t FinanceService::SaveSavingsPlan(SavingsPlan p)
{
    if (p.name.empty())
        throw one::Error(L"Đường tích lũy cần có tên");
    if (p.scope != L"fund" && p.scope != L"all_saving" && p.scope != L"all")
        throw one::Error(L"Phạm vi không hợp lệ");
    if (p.scope == L"fund" && (!p.fundId || !repo_.GetFund(*p.fundId)))
        throw one::Error(L"Chưa chọn quỹ cho đường tích lũy");
    if (p.scope != L"fund")
        p.fundId.reset();
    std::sort(p.points.begin(), p.points.end(), [](const auto& a, const auto& b) { return a.date < b.date; });
    for (size_t i = 1; i < p.points.size(); ++i)
        if (p.points[i].date == p.points[i - 1].date)
            throw one::Error(L"Có hai điểm mốc cùng ngày " + p.points[i].date.ToDisplay());

    one::Transaction tx(core_.Db());
    if (p.id == 0) {
        if (p.uid.empty())
            p.uid = one::NewUid();
        p.id = repo_.InsertSavingsPlan(p, static_cast<int>(repo_.ListSavingsPlans().size()) + 1);
        core_.History().Record(L"savings", p.uid, one::ChangeAction::Create, L"Tên", L"", p.name);
    } else {
        repo_.UpdateSavingsPlan(p);
        core_.History().Record(L"savings", p.uid, one::ChangeAction::Update, L"Điểm mốc", L"",
                               std::to_wstring(p.points.size()) + L" điểm");
    }
    Publish("finance.catalog.changed", { { "table", "fin_savings_plans" } });
    tx.Commit();
    return p.id;
}

void FinanceService::DeleteSavingsPlan(int64_t id)
{
    one::Transaction tx(core_.Db());
    for (const auto& p : repo_.ListSavingsPlans())
        if (p.id == id)
            core_.History().Record(L"savings", p.uid, one::ChangeAction::Delete, L"Tên", p.name, L"");
    repo_.DeleteSavingsPlan(id);
    Publish("finance.catalog.changed", { { "table", "fin_savings_plans" } });
    tx.Commit();
}

int64_t FinanceService::ScopeBalanceAt(const SavingsPlan& plan, const Date& date)
{
    int64_t total = 0;
    for (const auto& f : repo_.ListFunds(true)) {
        const bool in = plan.scope == L"all" || (plan.scope == L"all_saving" && f.kind == FundKind::Saving) ||
                        (plan.scope == L"fund" && plan.fundId == f.id);
        if (in)
            total += repo_.BalanceAt(f.id, date);
    }
    return total;
}

std::vector<SavingsRow> FinanceService::CompareSavings(const SavingsPlan& plan)
{
    std::vector<SavingsRow> rows;
    const Date today = Date::Today();
    bool todayInserted = false;
    auto interpolate = [&](const Date& d) -> int64_t {
        const auto& pts = plan.points;
        if (pts.empty())
            return 0;
        if (d <= pts.front().date)
            return pts.front().amount;
        for (size_t i = 1; i < pts.size(); ++i) {
            if (d <= pts[i].date) {
                const double span = static_cast<double>(pts[i].date.ToSerial() - pts[i - 1].date.ToSerial());
                const double t = span > 0 ? (d.ToSerial() - pts[i - 1].date.ToSerial()) / span : 1.0;
                return pts[i - 1].amount + static_cast<int64_t>((pts[i].amount - pts[i - 1].amount) * t);
            }
        }
        return pts.back().amount;
    };
    for (const auto& pt : plan.points) {
        if (!todayInserted && today < pt.date && !rows.empty()) {
            rows.push_back({ today, interpolate(today), ScopeBalanceAt(plan, today), true });
            todayInserted = true;
        }
        SavingsRow r{ pt.date, pt.amount, std::nullopt, pt.date == today };
        if (!(today < pt.date))
            r.actual = ScopeBalanceAt(plan, pt.date);
        if (r.isToday)
            todayInserted = true;
        rows.push_back(r);
    }
    if (!todayInserted && !plan.points.empty())
        rows.push_back({ today, interpolate(today), ScopeBalanceAt(plan, today), true });
    return rows;
}

std::function<std::wstring(const one::ChangeEntry&)> FinanceService::HistoryDescriber()
{
    return [](const one::ChangeEntry& e) -> std::wstring {
        if (e.entityType == L"txn") return L"Giao dịch";
        if (e.entityType == L"budget") return L"Khoản ngân sách";
        if (e.entityType == L"source") return L"Nguồn thu";
        if (e.entityType == L"planned") return L"Chi lớn dự kiến";
        if (e.entityType == L"savings") return L"Đường tích lũy";
        if (e.entityType == L"fund") return L"Quỹ";
        if (e.entityType == L"catalog") return L"Dữ liệu tài chính";
        return L"";
    };
}

} // namespace finance
