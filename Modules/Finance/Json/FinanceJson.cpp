#include "pch.h"
#include "Modules/Finance/Json/FinanceJson.h"
#include "Modules/Finance/Service/FinanceService.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <set>

namespace finance {

using one::Json;
using one::FromUtf8;
using one::ToUtf8;

namespace {

constexpr int64_t kMaxMoney = 1'000'000'000'000'000;   // 10^15 đồng

std::string Idx(const std::string& path, size_t i)
{
    return path + "[" + std::to_string(i) + "]";
}

class Importer {
public:
    Importer(FinanceService& svc, const one::ImportOptions& opt, one::ImportReport& rep)
        : svc_(svc), repo_(svc.Repo()), db_(svc.Core().Db()), opt_(opt), rep_(rep), r_(rep)
    {
    }

    void Run(const Json& data)
    {
        if (!data.is_object()) {
            r_.Fail("data", L"phải là object");
            return;
        }
        r_.CheckKeys(data, "data", { "currency", "funds", "incomeSources", "budgetItems", "savingsPlans",
                                     "plannedExpenses", "transactions", "deposits" });
        if (auto cur = r_.Str(data, "currency", "data"); cur && *cur != L"VND")
            r_.Warn("data.currency", L"OneSelf chỉ hỗ trợ VND; số tiền được hiểu là đồng");
        if (opt_.mode == one::ImportMode::Replace)
            ClearAll();

        // Thứ tự quan trọng: quỹ trước (các phần sau tham chiếu quỹ), giao dịch trước chi dự kiến.
        ForEach(data, "funds", [&](const Json& o, const std::string& p, size_t i) { ImportFund(o, p, i); });
        if (r_.Errors())
            return;
        ForEach(data, "incomeSources", [&](const Json& o, const std::string& p, size_t i) { ImportSource(o, p, i); });
        ForEach(data, "budgetItems", [&](const Json& o, const std::string& p, size_t i) { ImportBudget(o, p, i); });
        ForEach(data, "savingsPlans", [&](const Json& o, const std::string& p, size_t i) { ImportSavings(o, p, i); });
        if (r_.Errors())
            return;
        ForEach(data, "transactions", [&](const Json& o, const std::string& p, size_t) { ImportTxn(o, p); });
        ForEach(data, "plannedExpenses", [&](const Json& o, const std::string& p, size_t i) { ImportPlanned(o, p, i); });
        ForEach(data, "deposits", [&](const Json& o, const std::string& p, size_t) { ImportDeposit(o, p); });
        if (!r_.Errors())
            svc_.Core().History().Record(L"catalog", L"finance", one::ChangeAction::Import, L"Dữ liệu tài chính", L"",
                                         L"nhập từ JSON");
    }

private:
    template <class F>
    void ForEach(const Json& data, const char* key, F fn)
    {
        const Json* arr = r_.Array(data, key, "data");
        if (!arr)
            return;
        std::set<std::wstring> seen;
        for (size_t i = 0; i < arr->size(); ++i) {
            const Json& o = (*arr)[i];
            const std::string p = Idx(std::string("data.") + key, i);
            if (!o.is_object()) {
                r_.Fail(p, L"phải là object");
                continue;
            }
            if (auto id = r_.Str(o, "id", p, true)) {
                if (!seen.insert(*id).second) {
                    r_.Fail(p + ".id", L"trùng id \"" + *id + L"\"");
                    continue;
                }
                fn(o, p, i);
            }
        }
    }

    void ClearAll()
    {
        int64_t removed = 0;
        svc_.Deposits().ClearAll();
        for (const char* t : { "fin_salary_splits", "fin_planned_expenses", "fin_transactions", "fin_savings_plan_points",
                               "fin_savings_plans", "fin_budget_allocations", "fin_budget_amounts", "fin_budget_items",
                               "fin_income_rates", "fin_income_sources", "fin_funds" }) {
            removed += one::QueryInt(db_, std::string("SELECT COUNT(*) FROM ") + t);
            db_.Exec(std::string("DELETE FROM ") + t);
        }
        rep_.removed += static_cast<int>(removed);
    }

    std::optional<int64_t> FundRef(const Json& o, const char* key, const std::string& path, bool required)
    {
        auto uid = r_.Str(o, key, path, required);
        if (!uid)
            return std::nullopt;
        auto f = repo_.FindFundByUid(*uid);
        if (!f) {
            r_.Fail(path + "." + key, L"không có quỹ \"" + *uid + L"\"");
            return std::nullopt;
        }
        return f->id;
    }

    void Count(bool existed) { existed ? ++rep_.updated : ++rep_.added; }

    // ---------------------------------------------------------------- sổ tiết kiệm
    void ImportDeposit(const Json& o, const std::string& p)
    {
        r_.CheckKeys(o, p, { "id", "name", "place", "kind", "principal", "rate", "termMonths", "start", "interest",
                             "rollover", "fund", "closed", "closedDate", "actualInterest", "note" });
        const int before = r_.Errors();
        Deposit d;
        d.uid = *r_.Str(o, "id", p, true);
        d.name = r_.Str(o, "name", p, true).value_or(L"");
        d.place = r_.Str(o, "place", p).value_or(L"");
        d.kind = r_.Str(o, "kind", p).value_or(L"term") == L"flexible" ? DepositKind::Flexible : DepositKind::Term;
        d.principal = r_.Int(o, "principal", p, 1, INT64_MAX / 4).value_or(0);
        d.rate = r_.Number(o, "rate", p, 0, 50).value_or(0);
        d.termMonths = static_cast<int>(r_.Int(o, "termMonths", p, 0, 120).value_or(d.kind == DepositKind::Term ? 6 : 0));
        if (auto s = r_.DateIso(o, "start", p, true))
            d.startDate = *s;
        d.mode = r_.Str(o, "interest", p).value_or(L"maturity") == L"monthly" ? InterestMode::Monthly : InterestMode::AtMaturity;
        d.rollover = r_.Bool(o, "rollover", p).value_or(false);
        if (JsonReaderHas(o, "fund"))
            d.fundId = FundRef(o, "fund", p, false);
        d.closed = r_.Bool(o, "closed", p).value_or(false);
        if (d.closed)
            if (auto c = r_.DateIso(o, "closedDate", p, true))
                d.closedDate = *c;
        d.actualInterest = r_.Int(o, "actualInterest", p, 0, INT64_MAX / 4).value_or(0);
        d.note = r_.Str(o, "note", p).value_or(L"");
        if (r_.Errors() != before)
            return;
        const bool existed = svc_.Deposits().FindByUid(d.uid).has_value();
        try {
            svc_.Deposits().Upsert(d);
            Count(existed);
        } catch (const std::exception& e) {
            r_.Fail(p, one::WhatW(e));
        }
    }
    static bool JsonReaderHas(const Json& o, const char* k) { return o.contains(k) && !o[k].is_null(); }

    // ---------------------------------------------------------------- quỹ
    void ImportFund(const Json& o, const std::string& p, size_t i)
    {
        r_.CheckKeys(o, p, { "id", "name", "kind", "color", "openingBalance", "openingDate", "target", "archived" });
        const int before = r_.Errors();
        Fund f;
        f.uid = *r_.Str(o, "id", p, true);
        f.name = r_.Str(o, "name", p, true).value_or(L"");
        const std::wstring kind = r_.Str(o, "kind", p).value_or(L"saving");
        if (kind != L"wallet" && kind != L"saving")
            r_.Fail(p + ".kind", L"phải là \"wallet\" hoặc \"saving\"");
        f.kind = kind == L"wallet" ? FundKind::Wallet : FundKind::Saving;
        f.color = r_.Color(o, "color", p).value_or(0x5F6368);
        f.openingBalance = r_.Int(o, "openingBalance", p, -kMaxMoney, kMaxMoney).value_or(0);
        f.openingDate = r_.DateIso(o, "openingDate", p).value_or(Date::Today());
        f.target = r_.Int(o, "target", p, 0, kMaxMoney);
        f.archived = r_.Bool(o, "archived", p).value_or(false);
        if (r_.Errors() != before)
            return;
        auto existing = repo_.FindFundByUid(f.uid);
        if (existing) {
            f.id = existing->id;
            repo_.UpdateFund(f, static_cast<int>(i) + 1);
        } else {
            repo_.InsertFund(f, static_cast<int>(i) + 1);
        }
        Count(existing.has_value());
    }

    // ---------------------------------------------------------------- nguồn thu
    void ImportSource(const Json& o, const std::string& p, size_t i)
    {
        r_.CheckKeys(o, p, { "id", "name", "kind", "fund", "active", "rates" });
        const int before = r_.Errors();
        IncomeSource s;
        s.uid = *r_.Str(o, "id", p, true);
        s.name = r_.Str(o, "name", p, true).value_or(L"");
        s.kind = r_.Str(o, "kind", p).value_or(L"salary");
        if (s.kind != L"salary" && s.kind != L"bonus" && s.kind != L"freelance" && s.kind != L"other")
            r_.Fail(p + ".kind", L"phải là salary, bonus, freelance hoặc other");
        s.fundId = FundRef(o, "fund", p, true).value_or(0);
        s.active = r_.Bool(o, "active", p).value_or(true);
        if (const Json* rates = r_.Array(o, "rates", p)) {
            std::set<std::wstring> dates;
            for (size_t k = 0; k < rates->size(); ++k) {
                const Json& x = (*rates)[k];
                const std::string rp = Idx(p + ".rates", k);
                r_.CheckKeys(x, rp, { "from", "amount", "note" });
                auto from = r_.DateIso(x, "from", rp, true);
                auto amount = r_.Int(x, "amount", rp, 0, kMaxMoney, true);
                if (from && !dates.insert(from->ToIsoW()).second)
                    r_.Fail(rp + ".from", L"trùng ngày áp dụng");
                if (from && amount)
                    s.rates.push_back({ *from, *amount, r_.Str(x, "note", rp).value_or(L"") });
            }
        }
        if (r_.Errors() != before)
            return;
        std::sort(s.rates.begin(), s.rates.end(), [](const auto& a, const auto& b) { return a.from < b.from; });
        auto existing = repo_.FindSourceByUid(s.uid);
        if (existing) {
            s.id = existing->id;
            repo_.UpdateSource(s, static_cast<int>(i) + 1);
        } else {
            repo_.InsertSource(s, static_cast<int>(i) + 1);
        }
        Count(existing.has_value());
    }

    // ---------------------------------------------------------------- ngân sách
    void ImportBudget(const Json& o, const std::string& p, size_t i)
    {
        r_.CheckKeys(o, p, { "id", "name", "color", "active", "amounts", "allocations" });
        const int before = r_.Errors();
        BudgetItem b;
        b.uid = *r_.Str(o, "id", p, true);
        b.name = r_.Str(o, "name", p, true).value_or(L"");
        b.color = r_.Color(o, "color", p).value_or(0x1A73E8);
        b.active = r_.Bool(o, "active", p).value_or(true);
        if (const Json* amounts = r_.Array(o, "amounts", p)) {
            std::set<std::wstring> dates;
            for (size_t k = 0; k < amounts->size(); ++k) {
                const Json& x = (*amounts)[k];
                const std::string ap = Idx(p + ".amounts", k);
                r_.CheckKeys(x, ap, { "from", "amount" });
                auto from = r_.DateIso(x, "from", ap, true);
                auto amount = r_.Int(x, "amount", ap, 0, kMaxMoney, true);
                if (from && !dates.insert(from->ToIsoW()).second)
                    r_.Fail(ap + ".from", L"trùng ngày áp dụng");
                if (from && amount)
                    b.amounts.push_back({ *from, *amount });
            }
        }
        if (const Json* allocs = r_.Array(o, "allocations", p)) {
            int remainders = 0;
            for (size_t k = 0; k < allocs->size(); ++k) {
                const Json& x = (*allocs)[k];
                const std::string ap = Idx(p + ".allocations", k);
                r_.CheckKeys(x, ap, { "fund", "mode", "value" });
                Allocation a;
                a.fundId = FundRef(x, "fund", ap, true).value_or(0);
                bool ok = true;
                a.mode = ParseAllocMode(ToUtf8(r_.Str(x, "mode", ap).value_or(L"remainder")), &ok);
                if (!ok)
                    r_.Fail(ap + ".mode", L"phải là fixed, percent hoặc remainder");
                if (a.mode == AllocMode::Remainder)
                    ++remainders;
                else
                    a.value = r_.Int(x, "value", ap, 0, a.mode == AllocMode::Percent ? 100 : kMaxMoney, true).value_or(0);
                b.allocations.push_back(a);
            }
            if (remainders > 1)
                r_.Fail(p + ".allocations", L"chỉ được một dòng \"remainder\"");
        }
        if (r_.Errors() != before)
            return;
        std::sort(b.amounts.begin(), b.amounts.end(), [](const auto& x, const auto& y) { return x.from < y.from; });
        auto existing = repo_.FindBudgetByUid(b.uid);
        if (existing) {
            b.id = existing->id;
            repo_.UpdateBudget(b);
            repo_.SetBudgetOrder(b.id, static_cast<int>(i) + 1);
        } else {
            repo_.InsertBudget(b, static_cast<int>(i) + 1);
        }
        Count(existing.has_value());
    }

    // ---------------------------------------------------------------- đường tích lũy
    void ImportSavings(const Json& o, const std::string& p, size_t i)
    {
        r_.CheckKeys(o, p, { "id", "name", "scope", "fund", "color", "points" });
        const int before = r_.Errors();
        SavingsPlan s;
        s.uid = *r_.Str(o, "id", p, true);
        s.name = r_.Str(o, "name", p, true).value_or(L"");
        s.scope = r_.Str(o, "scope", p).value_or(L"all_saving");
        if (s.scope != L"fund" && s.scope != L"all_saving" && s.scope != L"all")
            r_.Fail(p + ".scope", L"phải là fund, all_saving hoặc all");
        if (s.scope == L"fund")
            s.fundId = FundRef(o, "fund", p, true);
        s.color = r_.Color(o, "color", p).value_or(0x188038);
        if (const Json* pts = r_.Array(o, "points", p)) {
            std::set<std::wstring> dates;
            for (size_t k = 0; k < pts->size(); ++k) {
                const Json& x = (*pts)[k];
                const std::string pp = Idx(p + ".points", k);
                r_.CheckKeys(x, pp, { "date", "amount" });
                auto d = r_.DateIso(x, "date", pp, true);
                auto a = r_.Int(x, "amount", pp, -kMaxMoney, kMaxMoney, true);
                if (d && !dates.insert(d->ToIsoW()).second)
                    r_.Fail(pp + ".date", L"trùng ngày");
                if (d && a)
                    s.points.push_back({ *d, *a });
            }
        }
        if (r_.Errors() != before)
            return;
        std::sort(s.points.begin(), s.points.end(), [](const auto& a, const auto& b) { return a.date < b.date; });
        auto existing = repo_.FindSavingsPlanByUid(s.uid);
        if (existing) {
            s.id = existing->id;
            repo_.UpdateSavingsPlan(s);
        } else {
            repo_.InsertSavingsPlan(s, static_cast<int>(i) + 1);
        }
        Count(existing.has_value());
    }

    // ---------------------------------------------------------------- giao dịch
    void ImportTxn(const Json& o, const std::string& p)
    {
        r_.CheckKeys(o, p, { "id", "date", "kind", "amount", "from", "to", "budget", "source", "description", "batch" });
        const int before = r_.Errors();
        Transaction t;
        t.uid = *r_.Str(o, "id", p, true);
        t.date = r_.DateIso(o, "date", p, true).value_or(Date::Today());
        bool ok = true;
        t.kind = ParseTxnKind(ToUtf8(r_.Str(o, "kind", p, true).value_or(L"")), &ok);
        if (!ok)
            r_.Fail(p + ".kind", L"phải là income, expense hoặc transfer");
        t.amount = r_.Int(o, "amount", p, 1, kMaxMoney, true).value_or(0);
        t.fromFund = FundRef(o, "from", p, t.kind != TxnKind::Income);
        t.toFund = FundRef(o, "to", p, t.kind != TxnKind::Expense);
        if (t.kind == TxnKind::Income && one::JsonReader::Has(o, "from"))
            r_.Fail(p + ".from", L"giao dịch thu không có quỹ nguồn");
        if (t.kind == TxnKind::Expense && one::JsonReader::Has(o, "to"))
            r_.Fail(p + ".to", L"giao dịch chi không có quỹ nhận");
        if (t.kind == TxnKind::Transfer && t.fromFund && t.toFund && *t.fromFund == *t.toFund)
            r_.Fail(p, L"quỹ nguồn và quỹ nhận phải khác nhau");
        if (auto b = r_.Str(o, "budget", p)) {
            auto bi = repo_.FindBudgetByUid(*b);
            if (!bi)
                r_.Fail(p + ".budget", L"không có khoản ngân sách \"" + *b + L"\"");
            else
                t.budgetItem = bi->id;
        }
        if (auto s = r_.Str(o, "source", p)) {
            auto src = repo_.FindSourceByUid(*s);
            if (!src)
                r_.Fail(p + ".source", L"không có nguồn thu \"" + *s + L"\"");
            else
                t.incomeSource = src->id;
        }
        t.description = r_.Str(o, "description", p).value_or(L"");
        t.batch = r_.Str(o, "batch", p).value_or(L"");
        if (r_.Errors() != before)
            return;
        auto existing = repo_.FindTransactionByUid(t.uid);
        if (existing) {
            t.id = existing->id;
            repo_.UpdateTransaction(t);
        } else {
            repo_.InsertTransaction(t);
        }
        Count(existing.has_value());
    }

    // ---------------------------------------------------------------- chi lớn dự kiến
    void ImportPlanned(const Json& o, const std::string& p, size_t i)
    {
        r_.CheckKeys(o, p, { "id", "title", "estimated", "max", "due", "fund", "status", "link", "note", "transaction" });
        const int before = r_.Errors();
        PlannedExpense e;
        e.uid = *r_.Str(o, "id", p, true);
        e.title = r_.Str(o, "title", p, true).value_or(L"");
        e.estimated = r_.Int(o, "estimated", p, 0, kMaxMoney);
        e.maxAmount = r_.Int(o, "max", p, 0, kMaxMoney);
        if (e.estimated && e.maxAmount && *e.maxAmount < *e.estimated)
            r_.Fail(p + ".max", L"phải lớn hơn hoặc bằng \"estimated\"");
        if (auto due = r_.Str(o, "due", p)) {
            const std::string s = ToUtf8(*due);
            if (auto d = Date::Parse(s)) {
                e.due = d;
            } else if (s.size() == 7 && s[4] == '-' && Date::Parse(s + "-01")) {
                e.due = Date::Parse(s + "-01")->LastOfMonth();
                e.dueMonth = true;
            } else {
                r_.Fail(p + ".due", L"ngày không hợp lệ \"" + *due + L"\" (dùng YYYY-MM-DD hoặc YYYY-MM)");
            }
        }
        e.fundId = FundRef(o, "fund", p, false);
        bool ok = true;
        e.status = ParsePlannedStatus(ToUtf8(r_.Str(o, "status", p).value_or(L"planned")), &ok);
        if (!ok)
            r_.Fail(p + ".status", L"phải là planned, done hoặc cancelled");
        e.link = r_.Str(o, "link", p).value_or(L"");
        if (!e.link.empty() && !one::EntityRef::Parse(e.link))
            r_.Fail(p + ".link", L"phải dạng \"module:loại:id\"");
        e.note = r_.Str(o, "note", p).value_or(L"");
        if (auto t = r_.Str(o, "transaction", p)) {
            auto txn = repo_.FindTransactionByUid(*t);
            if (!txn)
                r_.Warn(p + ".transaction", L"không có giao dịch \"" + *t + L"\" — bỏ qua liên kết");
            else
                e.transactionId = txn->id;
        }
        if (r_.Errors() != before)
            return;
        auto existing = repo_.FindPlannedByUid(e.uid);
        if (existing) {
            e.id = existing->id;
            repo_.UpdatePlanned(e);
        } else {
            repo_.InsertPlanned(e, static_cast<int>(i) + 1);
        }
        Count(existing.has_value());
    }

    FinanceService&           svc_;
    FinanceRepository&        repo_;
    one::IDatabase&           db_;
    const one::ImportOptions& opt_;
    one::ImportReport&        rep_;
    one::JsonReader           r_;
};

std::string Hex(int64_t rgb)
{
    return ToUtf8(one::HexColor(rgb));
}

} // namespace

void ImportFinanceJson(FinanceService& service, const Json& data, const one::ImportOptions& options,
                       one::ImportReport& report)
{
    if (options.dataVersion > 1) {
        report.Fail(L"dataVersion " + std::to_wstring(options.dataVersion) + L" mới hơn bản OneSelf này hỗ trợ (1).");
        return;
    }
    Importer(service, options, report).Run(data);
}

Json ExportFinanceJson(FinanceService& service, const one::ExportOptions& options)
{
    FinanceRepository& repo = service.Repo();
    const auto funds = repo.ListFunds(true);
    auto fundUid = [&](std::optional<int64_t> id) -> std::string {
        if (!id)
            return {};
        for (const auto& f : funds)
            if (f.id == *id)
                return ToUtf8(f.uid);
        return {};
    };

    Json data;
    data["currency"] = "VND";

    Json fj = Json::array();
    for (const auto& f : funds) {
        Json o{ { "id", ToUtf8(f.uid) }, { "name", ToUtf8(f.name) }, { "kind", f.kind == FundKind::Wallet ? "wallet" : "saving" },
                { "color", Hex(f.color) }, { "openingBalance", f.openingBalance }, { "openingDate", f.openingDate.ToIso() } };
        if (f.target)
            o["target"] = *f.target;
        if (f.archived)
            o["archived"] = true;
        fj.push_back(std::move(o));
    }
    data["funds"] = std::move(fj);

    const auto sources = repo.ListIncomeSources();
    Json sj = Json::array();
    for (const auto& s : sources) {
        Json rates = Json::array();
        for (const auto& r : s.rates) {
            Json x{ { "from", r.from.ToIso() }, { "amount", r.amount } };
            if (!r.note.empty())
                x["note"] = ToUtf8(r.note);
            rates.push_back(std::move(x));
        }
        Json o{ { "id", ToUtf8(s.uid) }, { "name", ToUtf8(s.name) }, { "kind", ToUtf8(s.kind) }, { "fund", fundUid(s.fundId) } };
        if (!s.active)
            o["active"] = false;
        o["rates"] = std::move(rates);
        sj.push_back(std::move(o));
    }
    data["incomeSources"] = std::move(sj);

    const auto budgets = repo.ListBudgetItems();
    Json bj = Json::array();
    for (const auto& b : budgets) {
        Json o{ { "id", ToUtf8(b.uid) }, { "name", ToUtf8(b.name) }, { "color", Hex(b.color) } };
        if (!b.active)
            o["active"] = false;
        Json amounts = Json::array();
        for (const auto& a : b.amounts)
            amounts.push_back({ { "from", a.from.ToIso() }, { "amount", a.amount } });
        o["amounts"] = std::move(amounts);
        if (!b.allocations.empty()) {
            Json al = Json::array();
            for (const auto& a : b.allocations) {
                Json x{ { "fund", fundUid(a.fundId) }, { "mode", AllocModeCode(a.mode) } };
                if (a.mode != AllocMode::Remainder)
                    x["value"] = a.value;
                al.push_back(std::move(x));
            }
            o["allocations"] = std::move(al);
        }
        bj.push_back(std::move(o));
    }
    data["budgetItems"] = std::move(bj);

    Json spj = Json::array();
    for (const auto& s : repo.ListSavingsPlans()) {
        Json o{ { "id", ToUtf8(s.uid) }, { "name", ToUtf8(s.name) }, { "scope", ToUtf8(s.scope) } };
        if (s.fundId)
            o["fund"] = fundUid(s.fundId);
        o["color"] = Hex(s.color);
        Json pts = Json::array();
        for (const auto& pt : s.points)
            pts.push_back({ { "date", pt.date.ToIso() }, { "amount", pt.amount } });
        o["points"] = std::move(pts);
        spj.push_back(std::move(o));
    }
    data["savingsPlans"] = std::move(spj);

    std::vector<Transaction> txns;
    if (options.includeHistory)
        txns = repo.ListTransactions(std::nullopt, std::nullopt, std::nullopt);
    auto txnUid = [&](std::optional<int64_t> id) -> std::string {
        if (!id)
            return {};
        auto t = repo.GetTransaction(*id);
        return t ? ToUtf8(t->uid) : std::string();
    };

    Json pj = Json::array();
    for (const auto& e : repo.ListPlanned()) {
        Json o{ { "id", ToUtf8(e.uid) }, { "title", ToUtf8(e.title) } };
        if (e.estimated)
            o["estimated"] = *e.estimated;
        if (e.maxAmount)
            o["max"] = *e.maxAmount;
        if (e.due)
            o["due"] = e.dueMonth ? e.due->ToIso().substr(0, 7) : e.due->ToIso();
        if (e.fundId)
            o["fund"] = fundUid(e.fundId);
        if (e.status != PlannedStatus::Planned)
            o["status"] = PlannedStatusCode(e.status);
        if (!e.link.empty())
            o["link"] = ToUtf8(e.link);
        if (!e.note.empty())
            o["note"] = ToUtf8(e.note);
        if (e.transactionId && options.includeHistory)
            o["transaction"] = txnUid(e.transactionId);
        pj.push_back(std::move(o));
    }
    data["plannedExpenses"] = std::move(pj);

    auto budgetUid = [&](std::optional<int64_t> id) -> std::string {
        if (id)
            for (const auto& b : budgets)
                if (b.id == *id)
                    return ToUtf8(b.uid);
        return {};
    };
    auto sourceUid = [&](std::optional<int64_t> id) -> std::string {
        if (id)
            for (const auto& s : sources)
                if (s.id == *id)
                    return ToUtf8(s.uid);
        return {};
    };
    Json tj = Json::array();
    // Xuất theo thứ tự thời gian tăng dần cho dễ đọc.
    for (auto it = txns.rbegin(); it != txns.rend(); ++it) {
        const Transaction& t = *it;
        Json o{ { "id", ToUtf8(t.uid) }, { "date", t.date.ToIso() }, { "kind", TxnKindCode(t.kind) }, { "amount", t.amount } };
        if (t.fromFund)
            o["from"] = fundUid(t.fromFund);
        if (t.toFund)
            o["to"] = fundUid(t.toFund);
        if (t.budgetItem)
            o["budget"] = budgetUid(t.budgetItem);
        if (t.incomeSource)
            o["source"] = sourceUid(t.incomeSource);
        if (!t.description.empty())
            o["description"] = ToUtf8(t.description);
        if (!t.batch.empty())
            o["batch"] = ToUtf8(t.batch);
        tj.push_back(std::move(o));
    }
    data["transactions"] = std::move(tj);
    {
        Json arr = Json::array();
        for (const auto& d : service.Deposits().List(true)) {
            Json o{ { "id", ToUtf8(d.uid) }, { "name", ToUtf8(d.name) } };
            if (!d.place.empty())
                o["place"] = ToUtf8(d.place);
            o["kind"] = DepositKindCode(d.kind);
            o["principal"] = d.principal;
            o["rate"] = d.rate;
            if (d.kind == DepositKind::Term)
                o["termMonths"] = d.termMonths;
            o["start"] = d.startDate.ToIso();
            o["interest"] = InterestModeCode(d.mode);
            if (d.rollover)
                o["rollover"] = true;
            if (d.fundId)
                o["fund"] = fundUid(d.fundId);
            if (d.closed) {
                o["closed"] = true;
                o["closedDate"] = d.closedDate.ToIso();
                o["actualInterest"] = d.actualInterest;
            }
            if (!d.note.empty())
                o["note"] = ToUtf8(d.note);
            arr.push_back(std::move(o));
        }
        data["deposits"] = std::move(arr);
    }
    return data;
}

} // namespace finance
