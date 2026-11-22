#include "pch.h"
#include "Modules/Finance/Repo/FinanceRepository.h"
#include "Core/Sdk/Text.h"

namespace finance {

namespace {

void BindOptText(one::IStatement& st, int idx, const std::wstring& v)
{
    if (v.empty())
        st.Bind(idx, nullptr);
    else
        st.Bind(idx, v);
}

Fund ReadFund(one::IStatement& st)
{
    // id, uid, name, kind, color, target_amount, opening_balance, opening_date, archived, balance
    Fund f;
    f.id = st.GetInt64(0);
    f.uid = st.GetText(1);
    f.name = st.GetText(2);
    f.kind = st.GetUtf8(3) == "wallet" ? FundKind::Wallet : FundKind::Saving;
    f.color = st.IsNull(4) ? 0x5F6368 : st.GetInt64(4);
    f.target = st.GetOptInt64(5);
    f.openingBalance = st.GetInt64(6);
    f.openingDate = st.GetDate(7).value_or(Date::Today());
    f.archived = st.GetBool(8);
    f.balance = st.GetInt64(9);
    return f;
}

constexpr char kFundSelect[] =
    "SELECT f.id, f.uid, f.name, f.kind, f.color, f.target_amount, f.opening_balance, f.opening_date, f.archived, "
    "v.balance FROM fin_funds f JOIN fin_v_fund_balances v ON v.id = f.id";

constexpr char kTxnColumns[] =
    "id, uid, txn_date, kind, amount, from_fund_id, to_fund_id, budget_item_id, income_source_id, description, batch_uid";

constexpr char kPlannedColumns[] =
    "id, uid, title, estimated_amount, max_amount, due_date, due_precision, fund_id, status, linked_ref, "
    "transaction_id, note";

} // namespace

// ===========================================================================
// Quỹ
// ===========================================================================

std::vector<Fund> FinanceRepository::ListFunds(bool includeArchived)
{
    std::vector<Fund> out;
    auto st = db_.Prepare(std::string(kFundSelect) + (includeArchived ? "" : " WHERE f.archived = 0") +
                          " ORDER BY f.sort_order, f.id");
    while (st->Step())
        out.push_back(ReadFund(*st));
    return out;
}

std::optional<Fund> FinanceRepository::GetFund(int64_t id)
{
    auto st = db_.Prepare(std::string(kFundSelect) + " WHERE f.id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    return ReadFund(*st);
}

std::optional<Fund> FinanceRepository::FindFundByUid(const std::wstring& uid)
{
    auto st = db_.Prepare(std::string(kFundSelect) + " WHERE f.uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    return ReadFund(*st);
}

int64_t FinanceRepository::InsertFund(const Fund& f, int sortOrder)
{
    auto st = db_.Prepare(
        "INSERT INTO fin_funds(uid, name, kind, color, target_amount, opening_balance, opening_date, archived, sort_order) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)");
    st->Bind(1, f.uid).Bind(2, f.name).BindUtf8(3, f.kind == FundKind::Wallet ? "wallet" : "saving").Bind(4, f.color)
        .BindOpt(5, f.target).Bind(6, f.openingBalance).BindDate(7, f.openingDate).BindBool(8, f.archived)
        .Bind(9, sortOrder);
    st->Step();
    return db_.LastInsertId();
}

void FinanceRepository::UpdateFund(const Fund& f, int sortOrder)
{
    auto st = db_.Prepare(
        "UPDATE fin_funds SET name = ?2, kind = ?3, color = ?4, target_amount = ?5, opening_balance = ?6, "
        "opening_date = ?7, archived = ?8, sort_order = ?9 WHERE id = ?1");
    st->Bind(1, f.id).Bind(2, f.name).BindUtf8(3, f.kind == FundKind::Wallet ? "wallet" : "saving").Bind(4, f.color)
        .BindOpt(5, f.target).Bind(6, f.openingBalance).BindDate(7, f.openingDate).BindBool(8, f.archived)
        .Bind(9, sortOrder);
    st->Step();
}

int64_t FinanceRepository::BalanceAt(int64_t fundId, const Date& date)
{
    auto st = db_.Prepare(
        "SELECT CASE WHEN f.opening_date <= ?2 THEN f.opening_balance ELSE 0 END "
        " + COALESCE((SELECT SUM(amount) FROM fin_transactions t WHERE t.to_fund_id = f.id AND t.txn_date <= ?2), 0) "
        " - COALESCE((SELECT SUM(amount) FROM fin_transactions t WHERE t.from_fund_id = f.id AND t.txn_date <= ?2), 0) "
        "FROM fin_funds f WHERE f.id = ?1");
    st->Bind(1, fundId).BindDate(2, date);
    return st->Step() ? st->GetInt64(0) : 0;
}

// ===========================================================================
// Nguồn thu
// ===========================================================================

std::vector<IncomeSource> FinanceRepository::ListIncomeSources()
{
    std::vector<IncomeSource> out;
    {
        auto st = db_.Prepare(
            "SELECT id, uid, name, kind, default_fund_id, active FROM fin_income_sources ORDER BY sort_order, id");
        while (st->Step()) {
            IncomeSource s;
            s.id = st->GetInt64(0);
            s.uid = st->GetText(1);
            s.name = st->GetText(2);
            s.kind = st->GetText(3);
            s.fundId = st->GetInt64(4);
            s.active = st->GetBool(5);
            out.push_back(std::move(s));
        }
    }
    auto st = db_.Prepare("SELECT effective_from, amount, note FROM fin_income_rates WHERE source_id = ?1 ORDER BY effective_from");
    for (auto& s : out) {
        st->Reset();
        st->Bind(1, s.id);
        while (st->Step())
            s.rates.push_back({ st->GetDate(0).value_or(Date::Today()), st->GetInt64(1), st->GetText(2) });
    }
    return out;
}

std::optional<IncomeSource> FinanceRepository::FindSourceByUid(const std::wstring& uid)
{
    for (auto& s : ListIncomeSources())
        if (s.uid == uid)
            return s;
    return std::nullopt;
}

int64_t FinanceRepository::InsertSource(const IncomeSource& s, int sortOrder)
{
    auto st = db_.Prepare(
        "INSERT INTO fin_income_sources(uid, name, kind, default_fund_id, active, sort_order) VALUES(?1, ?2, ?3, ?4, ?5, ?6)");
    st->Bind(1, s.uid).Bind(2, s.name).Bind(3, s.kind).Bind(4, s.fundId).BindBool(5, s.active).Bind(6, sortOrder);
    st->Step();
    const int64_t id = db_.LastInsertId();
    ReplaceRates(id, s.rates);
    return id;
}

void FinanceRepository::UpdateSource(const IncomeSource& s, int sortOrder)
{
    auto st = db_.Prepare(
        "UPDATE fin_income_sources SET name = ?2, kind = ?3, default_fund_id = ?4, active = ?5, sort_order = ?6 WHERE id = ?1");
    st->Bind(1, s.id).Bind(2, s.name).Bind(3, s.kind).Bind(4, s.fundId).BindBool(5, s.active).Bind(6, sortOrder);
    st->Step();
    ReplaceRates(s.id, s.rates);
}

void FinanceRepository::ReplaceRates(int64_t sourceId, const std::vector<IncomeRate>& rates)
{
    auto del = db_.Prepare("DELETE FROM fin_income_rates WHERE source_id = ?1");
    del->Bind(1, sourceId);
    del->Step();
    auto ins = db_.Prepare("INSERT INTO fin_income_rates(source_id, amount, effective_from, note) VALUES(?1, ?2, ?3, ?4)");
    for (const auto& r : rates) {
        ins->Reset();
        ins->Bind(1, sourceId).Bind(2, r.amount).BindDate(3, r.from);
        BindOptText(*ins, 4, r.note);
        ins->Step();
    }
}

void FinanceRepository::DeleteSource(int64_t id)
{
    auto st = db_.Prepare("DELETE FROM fin_income_sources WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
}

int64_t FinanceRepository::CountSourceUsage(int64_t id)
{
    auto st = db_.Prepare("SELECT COUNT(*) FROM fin_transactions WHERE income_source_id = ?1");
    st->Bind(1, id);
    return st->Step() ? st->GetInt64(0) : 0;
}

// ===========================================================================
// Ngân sách
// ===========================================================================

std::vector<BudgetItem> FinanceRepository::ListBudgetItems()
{
    std::vector<BudgetItem> out;
    {
        auto st = db_.Prepare("SELECT id, uid, name, color, active FROM fin_budget_items ORDER BY sort_order, id");
        while (st->Step()) {
            BudgetItem b;
            b.id = st->GetInt64(0);
            b.uid = st->GetText(1);
            b.name = st->GetText(2);
            b.color = st->IsNull(3) ? 0x1A73E8 : st->GetInt64(3);
            b.active = st->GetBool(4);
            out.push_back(std::move(b));
        }
    }
    auto am = db_.Prepare("SELECT effective_from, amount FROM fin_budget_amounts WHERE budget_item_id = ?1 ORDER BY effective_from");
    auto al = db_.Prepare("SELECT fund_id, mode, value FROM fin_budget_allocations WHERE budget_item_id = ?1 ORDER BY sort_order, id");
    for (auto& b : out) {
        am->Reset();
        am->Bind(1, b.id);
        while (am->Step())
            b.amounts.push_back({ am->GetDate(0).value_or(Date::Today()), am->GetInt64(1) });
        al->Reset();
        al->Bind(1, b.id);
        while (al->Step())
            b.allocations.push_back({ al->GetInt64(0), ParseAllocMode(al->GetUtf8(1)), al->GetInt64(2) });
    }
    return out;
}

std::optional<BudgetItem> FinanceRepository::FindBudgetByUid(const std::wstring& uid)
{
    for (auto& b : ListBudgetItems())
        if (b.uid == uid)
            return b;
    return std::nullopt;
}

int FinanceRepository::NextBudgetOrder()
{
    return static_cast<int>(one::QueryInt(db_, "SELECT COALESCE(MAX(sort_order), 0) + 1 FROM fin_budget_items", 1));
}

int64_t FinanceRepository::InsertBudget(const BudgetItem& b, int sortOrder)
{
    auto st = db_.Prepare("INSERT INTO fin_budget_items(uid, name, color, active, sort_order) VALUES(?1, ?2, ?3, ?4, ?5)");
    st->Bind(1, b.uid).Bind(2, b.name).Bind(3, b.color).BindBool(4, b.active).Bind(5, sortOrder);
    st->Step();
    const int64_t id = db_.LastInsertId();
    ReplaceAmounts(id, b.amounts);
    ReplaceAllocations(id, b.allocations);
    return id;
}

void FinanceRepository::UpdateBudget(const BudgetItem& b)
{
    auto st = db_.Prepare("UPDATE fin_budget_items SET name = ?2, color = ?3, active = ?4 WHERE id = ?1");
    st->Bind(1, b.id).Bind(2, b.name).Bind(3, b.color).BindBool(4, b.active);
    st->Step();
    ReplaceAmounts(b.id, b.amounts);
    ReplaceAllocations(b.id, b.allocations);
}

void FinanceRepository::SetBudgetOrder(int64_t id, int sortOrder)
{
    auto st = db_.Prepare("UPDATE fin_budget_items SET sort_order = ?2 WHERE id = ?1");
    st->Bind(1, id).Bind(2, sortOrder);
    st->Step();
}

void FinanceRepository::ReplaceAmounts(int64_t budgetId, const std::vector<BudgetAmount>& amounts)
{
    auto del = db_.Prepare("DELETE FROM fin_budget_amounts WHERE budget_item_id = ?1");
    del->Bind(1, budgetId);
    del->Step();
    auto ins = db_.Prepare("INSERT INTO fin_budget_amounts(budget_item_id, amount, effective_from) VALUES(?1, ?2, ?3)");
    for (const auto& a : amounts) {
        ins->Reset();
        ins->Bind(1, budgetId).Bind(2, a.amount).BindDate(3, a.from);
        ins->Step();
    }
}

void FinanceRepository::ReplaceAllocations(int64_t budgetId, const std::vector<Allocation>& allocations)
{
    auto del = db_.Prepare("DELETE FROM fin_budget_allocations WHERE budget_item_id = ?1");
    del->Bind(1, budgetId);
    del->Step();
    auto ins = db_.Prepare(
        "INSERT INTO fin_budget_allocations(budget_item_id, fund_id, mode, value, sort_order) VALUES(?1, ?2, ?3, ?4, ?5)");
    int order = 1;
    for (const auto& a : allocations) {
        ins->Reset();
        ins->Bind(1, budgetId).Bind(2, a.fundId).BindUtf8(3, AllocModeCode(a.mode)).Bind(4, a.value).Bind(5, order++);
        ins->Step();
    }
}

void FinanceRepository::DeleteBudget(int64_t id)
{
    auto st = db_.Prepare("DELETE FROM fin_budget_items WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
}

int64_t FinanceRepository::CountBudgetUsage(int64_t id)
{
    auto st = db_.Prepare("SELECT COUNT(*) FROM fin_transactions WHERE budget_item_id = ?1");
    st->Bind(1, id);
    return st->Step() ? st->GetInt64(0) : 0;
}

// ===========================================================================
// Giao dịch
// ===========================================================================

Transaction FinanceRepository::ReadTxn(one::IStatement& st)
{
    Transaction t;
    t.id = st.GetInt64(0);
    t.uid = st.GetText(1);
    t.date = st.GetDate(2).value_or(Date::Today());
    t.kind = ParseTxnKind(st.GetUtf8(3));
    t.amount = st.GetInt64(4);
    t.fromFund = st.GetOptInt64(5);
    t.toFund = st.GetOptInt64(6);
    t.budgetItem = st.GetOptInt64(7);
    t.incomeSource = st.GetOptInt64(8);
    t.description = st.GetText(9);
    t.batch = st.GetText(10);
    return t;
}

std::vector<Transaction> FinanceRepository::ListTransactions(std::optional<Date> from, std::optional<Date> to,
                                                             std::optional<int64_t> fundId)
{
    auto st = db_.Prepare(std::string("SELECT ") + kTxnColumns +
                          " FROM fin_transactions WHERE (?1 IS NULL OR txn_date >= ?1) AND (?2 IS NULL OR txn_date <= ?2) "
                          "AND (?3 IS NULL OR from_fund_id = ?3 OR to_fund_id = ?3) ORDER BY txn_date DESC, id DESC");
    st->BindDate(1, from).BindDate(2, to).BindOpt(3, fundId);
    std::vector<Transaction> out;
    while (st->Step())
        out.push_back(ReadTxn(*st));
    return out;
}

std::optional<Transaction> FinanceRepository::GetTransaction(int64_t id)
{
    auto st = db_.Prepare(std::string("SELECT ") + kTxnColumns + " FROM fin_transactions WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    return ReadTxn(*st);
}

std::optional<Transaction> FinanceRepository::FindTransactionByUid(const std::wstring& uid)
{
    auto st = db_.Prepare(std::string("SELECT ") + kTxnColumns + " FROM fin_transactions WHERE uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    return ReadTxn(*st);
}

int64_t FinanceRepository::InsertTransaction(const Transaction& t)
{
    auto st = db_.Prepare(
        "INSERT INTO fin_transactions(uid, txn_date, kind, amount, from_fund_id, to_fund_id, budget_item_id, "
        "income_source_id, description, batch_uid, created_at, updated_at) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?11)");
    st->Bind(1, t.uid).BindDate(2, t.date).BindUtf8(3, TxnKindCode(t.kind)).Bind(4, t.amount).BindOpt(5, t.fromFund)
        .BindOpt(6, t.toFund).BindOpt(7, t.budgetItem).BindOpt(8, t.incomeSource);
    BindOptText(*st, 9, t.description);
    BindOptText(*st, 10, t.batch);
    st->Bind(11, one::NowIso());
    st->Step();
    return db_.LastInsertId();
}

void FinanceRepository::UpdateTransaction(const Transaction& t)
{
    auto st = db_.Prepare(
        "UPDATE fin_transactions SET txn_date = ?2, kind = ?3, amount = ?4, from_fund_id = ?5, to_fund_id = ?6, "
        "budget_item_id = ?7, income_source_id = ?8, description = ?9, updated_at = ?10 WHERE id = ?1");
    st->Bind(1, t.id).BindDate(2, t.date).BindUtf8(3, TxnKindCode(t.kind)).Bind(4, t.amount).BindOpt(5, t.fromFund)
        .BindOpt(6, t.toFund).BindOpt(7, t.budgetItem).BindOpt(8, t.incomeSource);
    BindOptText(*st, 9, t.description);
    st->Bind(10, one::NowIso());
    st->Step();
}

void FinanceRepository::DeleteTransaction(int64_t id)
{
    auto st = db_.Prepare("DELETE FROM fin_transactions WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
}

MonthSummary FinanceRepository::Summarize(const Date& first, const Date& last)
{
    MonthSummary m;
    {
        auto st = db_.Prepare(
            "SELECT COALESCE(SUM(CASE WHEN kind = 'income' THEN amount END), 0), "
            "COALESCE(SUM(CASE WHEN kind = 'expense' THEN amount END), 0) "
            "FROM fin_transactions WHERE txn_date >= ?1 AND txn_date <= ?2");
        st->BindDate(1, first).BindDate(2, last);
        if (st->Step()) {
            m.income = st->GetInt64(0);
            m.expense = st->GetInt64(1);
        }
    }
    auto st = db_.Prepare(
        "SELECT budget_item_id, SUM(amount) FROM fin_transactions WHERE kind = 'expense' AND budget_item_id IS NOT NULL "
        "AND txn_date >= ?1 AND txn_date <= ?2 GROUP BY budget_item_id");
    st->BindDate(1, first).BindDate(2, last);
    while (st->Step())
        m.spentByBudget.emplace_back(st->GetInt64(0), st->GetInt64(1));
    return m;
}

std::vector<int> FinanceRepository::MonthsWithTransactions()
{
    std::vector<int> out;
    auto st = db_.Prepare(
        "SELECT DISTINCT CAST(substr(txn_date, 1, 4) AS INTEGER) * 100 + CAST(substr(txn_date, 6, 2) AS INTEGER) AS ym "
        "FROM fin_transactions ORDER BY ym DESC");
    while (st->Step())
        out.push_back(st->GetInt(0));
    return out;
}

// ===========================================================================
// Chia lương
// ===========================================================================

bool FinanceRepository::IsSplitDone(const std::wstring& period, int64_t sourceId)
{
    auto st = db_.Prepare("SELECT 1 FROM fin_salary_splits WHERE period = ?1 AND income_source_id = ?2");
    st->Bind(1, period).Bind(2, sourceId);
    return st->Step();
}

void FinanceRepository::InsertSplit(const std::wstring& period, int64_t sourceId, int64_t income, const std::wstring& batch)
{
    auto st = db_.Prepare(
        "INSERT INTO fin_salary_splits(period, income_source_id, income_amount, batch_uid, executed_at) VALUES(?1, ?2, ?3, ?4, ?5)");
    st->Bind(1, period).Bind(2, sourceId).Bind(3, income).Bind(4, batch).Bind(5, one::NowIso());
    st->Step();
}

// ===========================================================================
// Đường tích lũy
// ===========================================================================

std::vector<SavingsPlan> FinanceRepository::ListSavingsPlans()
{
    std::vector<SavingsPlan> out;
    {
        auto st = db_.Prepare("SELECT id, uid, name, scope, fund_id, color FROM fin_savings_plans ORDER BY sort_order, id");
        while (st->Step()) {
            SavingsPlan p;
            p.id = st->GetInt64(0);
            p.uid = st->GetText(1);
            p.name = st->GetText(2);
            p.scope = st->GetText(3);
            p.fundId = st->GetOptInt64(4);
            p.color = st->IsNull(5) ? 0x188038 : st->GetInt64(5);
            out.push_back(std::move(p));
        }
    }
    auto st = db_.Prepare("SELECT point_date, target_amount FROM fin_savings_plan_points WHERE plan_id = ?1 ORDER BY point_date");
    for (auto& p : out) {
        st->Reset();
        st->Bind(1, p.id);
        while (st->Step())
            p.points.push_back({ st->GetDate(0).value_or(Date::Today()), st->GetInt64(1) });
    }
    return out;
}

std::optional<SavingsPlan> FinanceRepository::FindSavingsPlanByUid(const std::wstring& uid)
{
    for (auto& p : ListSavingsPlans())
        if (p.uid == uid)
            return p;
    return std::nullopt;
}

int64_t FinanceRepository::InsertSavingsPlan(const SavingsPlan& p, int sortOrder)
{
    auto st = db_.Prepare(
        "INSERT INTO fin_savings_plans(uid, name, scope, fund_id, color, sort_order) VALUES(?1, ?2, ?3, ?4, ?5, ?6)");
    st->Bind(1, p.uid).Bind(2, p.name).Bind(3, p.scope).BindOpt(4, p.fundId).Bind(5, p.color).Bind(6, sortOrder);
    st->Step();
    const int64_t id = db_.LastInsertId();
    ReplacePoints(id, p.points);
    return id;
}

void FinanceRepository::UpdateSavingsPlan(const SavingsPlan& p)
{
    auto st = db_.Prepare("UPDATE fin_savings_plans SET name = ?2, scope = ?3, fund_id = ?4, color = ?5 WHERE id = ?1");
    st->Bind(1, p.id).Bind(2, p.name).Bind(3, p.scope).BindOpt(4, p.fundId).Bind(5, p.color);
    st->Step();
    ReplacePoints(p.id, p.points);
}

void FinanceRepository::ReplacePoints(int64_t planId, const std::vector<SavingsPoint>& points)
{
    auto del = db_.Prepare("DELETE FROM fin_savings_plan_points WHERE plan_id = ?1");
    del->Bind(1, planId);
    del->Step();
    auto ins = db_.Prepare("INSERT INTO fin_savings_plan_points(plan_id, point_date, target_amount) VALUES(?1, ?2, ?3)");
    for (const auto& pt : points) {
        ins->Reset();
        ins->Bind(1, planId).BindDate(2, pt.date).Bind(3, pt.amount);
        ins->Step();
    }
}

void FinanceRepository::DeleteSavingsPlan(int64_t id)
{
    auto st = db_.Prepare("DELETE FROM fin_savings_plans WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
}

// ===========================================================================
// Chi lớn dự kiến
// ===========================================================================

PlannedExpense FinanceRepository::ReadPlanned(one::IStatement& st)
{
    PlannedExpense p;
    p.id = st.GetInt64(0);
    p.uid = st.GetText(1);
    p.title = st.GetText(2);
    p.estimated = st.GetOptInt64(3);
    p.maxAmount = st.GetOptInt64(4);
    p.due = st.GetDate(5);
    p.dueMonth = st.GetUtf8(6) == "month";
    p.fundId = st.GetOptInt64(7);
    p.status = ParsePlannedStatus(st.GetUtf8(8));
    p.link = st.GetText(9);
    p.transactionId = st.GetOptInt64(10);
    p.note = st.GetText(11);
    return p;
}

std::vector<PlannedExpense> FinanceRepository::ListPlanned()
{
    std::vector<PlannedExpense> out;
    auto st = db_.Prepare(std::string("SELECT ") + kPlannedColumns +
                          " FROM fin_planned_expenses ORDER BY (status <> 'planned'), (due_date IS NULL), due_date, sort_order");
    while (st->Step())
        out.push_back(ReadPlanned(*st));
    return out;
}

std::optional<PlannedExpense> FinanceRepository::GetPlanned(int64_t id)
{
    auto st = db_.Prepare(std::string("SELECT ") + kPlannedColumns + " FROM fin_planned_expenses WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    return ReadPlanned(*st);
}

std::optional<PlannedExpense> FinanceRepository::FindPlannedByUid(const std::wstring& uid)
{
    auto st = db_.Prepare(std::string("SELECT ") + kPlannedColumns + " FROM fin_planned_expenses WHERE uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    return ReadPlanned(*st);
}

std::vector<PlannedExpense> FinanceRepository::FindPlannedByLink(const std::wstring& ref)
{
    std::vector<PlannedExpense> out;
    auto st = db_.Prepare(std::string("SELECT ") + kPlannedColumns + " FROM fin_planned_expenses WHERE linked_ref = ?1");
    st->Bind(1, ref);
    while (st->Step())
        out.push_back(ReadPlanned(*st));
    return out;
}

int FinanceRepository::NextPlannedOrder()
{
    return static_cast<int>(one::QueryInt(db_, "SELECT COALESCE(MAX(sort_order), 0) + 1 FROM fin_planned_expenses", 1));
}

int64_t FinanceRepository::InsertPlanned(const PlannedExpense& p, int sortOrder)
{
    auto st = db_.Prepare(
        "INSERT INTO fin_planned_expenses(uid, title, estimated_amount, max_amount, due_date, due_precision, fund_id, "
        "status, linked_ref, transaction_id, note, sort_order) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12)");
    st->Bind(1, p.uid).Bind(2, p.title).BindOpt(3, p.estimated).BindOpt(4, p.maxAmount).BindDate(5, p.due)
        .BindUtf8(6, p.dueMonth ? "month" : "day").BindOpt(7, p.fundId).BindUtf8(8, PlannedStatusCode(p.status));
    BindOptText(*st, 9, p.link);
    st->BindOpt(10, p.transactionId);
    BindOptText(*st, 11, p.note);
    st->Bind(12, sortOrder);
    st->Step();
    return db_.LastInsertId();
}

void FinanceRepository::UpdatePlanned(const PlannedExpense& p)
{
    auto st = db_.Prepare(
        "UPDATE fin_planned_expenses SET title = ?2, estimated_amount = ?3, max_amount = ?4, due_date = ?5, "
        "due_precision = ?6, fund_id = ?7, status = ?8, linked_ref = ?9, transaction_id = ?10, note = ?11 WHERE id = ?1");
    st->Bind(1, p.id).Bind(2, p.title).BindOpt(3, p.estimated).BindOpt(4, p.maxAmount).BindDate(5, p.due)
        .BindUtf8(6, p.dueMonth ? "month" : "day").BindOpt(7, p.fundId).BindUtf8(8, PlannedStatusCode(p.status));
    BindOptText(*st, 9, p.link);
    st->BindOpt(10, p.transactionId);
    BindOptText(*st, 11, p.note);
    st->Step();
}

void FinanceRepository::DeletePlanned(int64_t id)
{
    auto st = db_.Prepare("DELETE FROM fin_planned_expenses WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
}

} // namespace finance
