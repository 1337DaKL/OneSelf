// Module Công nợ: tiền mình nợ / người khác nợ mình, trả từng phần, hạn trả, lãi, nhắc nhở.
// Toàn bộ module nằm trong thư mục này; lõi chỉ biết nó qua IModule + dòng ONE_REGISTER_MODULE cuối file.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include "Modules/Debts/DebtRes.h"
#include "Modules/Debts/DebtRepository.h"
#include "Modules/Debts/DebtView.h"
#include <set>

namespace debts {

namespace {

// Widget "Công nợ": tổng nợ hai chiều + cảnh báo quá hạn.
class DebtWidget final : public one::IDashboardWidget {
public:
    explicit DebtWidget(DebtRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"balance"; }
    std::wstring Title() const override { return L"Công nợ"; }
    std::vector<std::string> RefreshTopics() const override { return { "debts.*" }; }

    one::WidgetContent Build() override
    {
        one::StatCard c;
        c.caption = L"Công nợ";
        c.accent = RGB(13, 148, 136);
        if (!repo_) {
            c.value = L"—";
            return c;
        }
        const Totals t = repo_->Summarize();
        c.value = L"Nợ " + one::FormatMoneyShort(t.oweRemaining) + L" · Thu " + one::FormatMoneyShort(t.lentRemaining);
        if (t.overdueCount > 0) {
            c.accent = RGB(217, 48, 37);
            c.delta = std::to_wstring(t.overdueCount) + L" khoản quá hạn";
        } else if (t.dueSoonCount > 0) {
            c.accent = RGB(240, 150, 0);
            c.delta = std::to_wstring(t.dueSoonCount) + L" khoản đến hạn trong 7 ngày";
        } else if (t.oweCount + t.lentCount == 0) {
            c.delta = L"Không có khoản nào";
        } else {
            c.delta = L"Không có khoản quá hạn";
        }
        return c;
    }

private:
    DebtRepository*& repo_;
};

// Widget danh sách "Sắp đến hạn".
class DueListWidget final : public one::IDashboardWidget {
public:
    explicit DueListWidget(DebtRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"due"; }
    std::wstring Title() const override { return L"Công nợ sắp đến hạn"; }
    one::WidgetSize Size() const override { return one::WidgetSize::Wide; }
    std::vector<std::string> RefreshTopics() const override { return { "debts.*" }; }

    one::WidgetContent Build() override
    {
        one::ShortList l;
        l.emptyText = L"Không có khoản nào sắp đến hạn.";
        if (!repo_)
            return l;
        Filter f;
        f.status = Filter::Status::Open;
        int n = 0;
        for (const auto& r : repo_->Debts(f)) {
            if (!r.debt.dueDate || r.daysToDue > 14)
                continue;
            one::ListRow row;
            row.text = std::wstring(DirectionLabel(r.debt.direction)) + L" · " + r.debt.person + L" · " + one::FormatMoney(r.remaining);
            row.detail = r.overdue ? L"quá hạn " + std::to_wstring(-r.daysToDue) + L" ngày"
                                   : (r.daysToDue == 0 ? std::wstring(L"hôm nay") : L"còn " + std::to_wstring(r.daysToDue) + L" ngày");
            row.warn = r.overdue;
            row.marker = r.debt.direction == Direction::Owe ? RGB(217, 48, 37) : RGB(30, 142, 62);
            row.key = r.debt.uid;
            l.rows.push_back(std::move(row));
            if (++n >= 6)
                break;
        }
        return l;
    }
    void OnClick(const std::wstring&) override
    {
        if (repo_)
            repo_->Core().Ui().OpenView(kModuleId, {});
    }

private:
    DebtRepository*& repo_;
};

} // namespace

class DebtModule final : public one::IModule {
public:
    ~DebtModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Công nợ"; }
    int GetDefaultOrder() const override { return 21; }
    int GetResourceBase() const override { return 16000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_DEBTS, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Khoản nợ và các lần trả", R"SQL(
                CREATE TABLE debts_items (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    direction TEXT NOT NULL CHECK (direction IN ('owe','lent')),
                    person TEXT NOT NULL,
                    principal INTEGER NOT NULL CHECK (principal > 0),
                    start_date TEXT NOT NULL,
                    due_date TEXT,
                    rate REAL CHECK (rate IS NULL OR rate >= 0),
                    note TEXT NOT NULL DEFAULT '',
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL
                );
                CREATE INDEX ix_debts_items_person ON debts_items(person);
                CREATE TABLE debts_payments (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    debt_id INTEGER NOT NULL REFERENCES debts_items(id),
                    pay_date TEXT NOT NULL,
                    amount INTEGER NOT NULL CHECK (amount > 0),
                    note TEXT NOT NULL DEFAULT '',
                    created_at TEXT NOT NULL
                );
                CREATE INDEX ix_debts_payments_debt ON debts_payments(debt_id, pay_date);
            )SQL", nullptr },
        };
    }

    void Initialize(one::ICoreServices* core) override
    {
        repo_ = std::make_unique<DebtRepository>(*core);
        repoRaw_ = repo_.get();
        try {
            repo_->SyncReminders();
        } catch (...) {
        }
    }

    void Shutdown() override
    {
        repoRaw_ = nullptr;
        repo_.reset();
    }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest& request) override
    {
        if (!repo_)
            throw one::Error(L"Module Công nợ chưa sẵn sàng");
        auto view = std::make_unique<CDebtView>(*repo_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Công nợ");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<DebtWidget>(repoRaw_));
        w.push_back(std::make_unique<DueListWidget>(repoRaw_));
        return w;
    }

    // Không nhắc nếu khoản đã trả hết; cập nhật số tiền còn lại vào nội dung nhắc.
    bool OnReminderDue(const one::ReminderInfo& reminder, std::wstring& messageInOut) override
    {
        if (!repo_ || reminder.refKey.rfind(L"debt:", 0) != 0)
            return true;
        const size_t a = 5, b = reminder.refKey.find(L':', a);
        if (b == std::wstring::npos)
            return true;
        auto row = repo_->FindByUid(reminder.refKey.substr(a, b - a));
        if (!row || row->closed())
            return false;
        messageInOut = row->debt.direction == Direction::Owe ? L"Trả " + row->debt.person + L" " + one::FormatMoney(row->remaining)
                                                             : row->debt.person + L" nợ bạn " + one::FormatMoney(row->remaining);
        return true;
    }

    // data = { "debts": [ { "id", "direction": "owe"|"lent", "person", "amount", "date", "due"?, "rate"?, "note"?,
    //                       "payments": [ { "id", "date", "amount", "note"? } ] } ] }
    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!repo_)
            throw one::Error(L"Module Công nợ chưa sẵn sàng");
        one::JsonReader r(report);
        if (!data.is_object()) {
            r.Fail("data", L"phải là object");
            return;
        }
        r.CheckKeys(data, "data", { "debts" });
        auto& db = repo_->Core().Db();
        if (options.mode == one::ImportMode::Replace) {
            report.removed += static_cast<int>(one::QueryInt(db, "SELECT COUNT(*) FROM debts_items"));
            repo_->ClearAll();
        }
        std::set<std::wstring> ids;
        if (const one::Json* arr = r.Array(data, "debts", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.debts[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "id", "direction", "person", "amount", "date", "due", "rate", "note", "payments" });
                const int before = r.Errors();
                Debt d;
                auto id = r.Str(o, "id", p, true);
                auto dir = r.Str(o, "direction", p, true);
                auto person = r.Str(o, "person", p, true);
                auto amount = r.Int(o, "amount", p, 1, 1000000000000LL, true);
                auto date = r.DateIso(o, "date", p, true);
                d.dueDate = r.DateIso(o, "due", p);
                d.ratePct = r.Number(o, "rate", p, 0, 1000);
                d.note = r.Str(o, "note", p).value_or(L"");
                if (!id || !dir || !person || !amount || !date || r.Errors() != before)
                    continue;
                auto direction = DirectionFromCode(one::ToUtf8(*dir));
                if (!direction) {
                    r.Fail(p + ".direction", L"phải là \"owe\" hoặc \"lent\"");
                    continue;
                }
                if (!ids.insert(*id).second) {
                    r.Fail(p + ".id", L"trùng id \"" + *id + L"\"");
                    continue;
                }
                d.uid = *id;
                d.direction = *direction;
                d.person = *person;
                d.principal = *amount;
                d.startDate = *date;
                auto existing = repo_->FindByUid(d.uid);
                if (existing)
                    d.id = existing->debt.id;
                int64_t debtId = 0;
                try {
                    debtId = repo_->Save(d);
                } catch (const std::exception& ex) {
                    r.Fail(p, one::WhatW(ex));
                    continue;
                }
                existing ? ++report.updated : ++report.added;
                if (const one::Json* pays = r.Array(o, "payments", p)) {
                    for (size_t k = 0; k < pays->size(); ++k) {
                        const one::Json& po = (*pays)[k];
                        const std::string pp = p + ".payments[" + std::to_string(k) + "]";
                        if (!po.is_object()) {
                            r.Fail(pp, L"phải là object");
                            continue;
                        }
                        r.CheckKeys(po, pp, { "id", "date", "amount", "note" });
                        const int b2 = r.Errors();
                        Payment pay;
                        auto pid = r.Str(po, "id", pp, true);
                        auto pdate = r.DateIso(po, "date", pp, true);
                        auto pamt = r.Int(po, "amount", pp, 1, 1000000000000LL, true);
                        pay.note = r.Str(po, "note", pp).value_or(L"");
                        if (!pid || !pdate || !pamt || r.Errors() != b2)
                            continue;
                        if (one::QueryInt(db, "SELECT COUNT(*) FROM debts_payments WHERE uid = '" + one::ToUtf8(*pid) + "'") > 0)
                            continue;   // lần trả này đã có
                        pay.uid = *pid;
                        pay.debtId = debtId;
                        pay.date = *pdate;
                        pay.amount = *pamt;
                        try {
                            repo_->AddPayment(pay);
                        } catch (const std::exception& ex) {
                            r.Fail(pp, one::WhatW(ex));
                        }
                    }
                }
            }
        }
        if (!r.Errors()) {
            repo_->Core().History().Record(L"catalog", L"debts", one::ChangeAction::Import, L"Công nợ", L"", L"nhập từ JSON");
            repo_->Publish();
        }
    }

    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!repo_)
            throw one::Error(L"Module Công nợ chưa sẵn sàng");
        one::Json debts = one::Json::array();
        Filter f;
        f.status = Filter::Status::All;
        for (const auto& r : repo_->Debts(f)) {
            const Debt& d = r.debt;
            one::Json o{ { "id", one::ToUtf8(d.uid) }, { "direction", DirectionCode(d.direction) }, { "person", one::ToUtf8(d.person) },
                         { "amount", d.principal }, { "date", d.startDate.ToIso() } };
            if (d.dueDate)
                o["due"] = d.dueDate->ToIso();
            if (d.ratePct)
                o["rate"] = *d.ratePct;
            if (!d.note.empty())
                o["note"] = one::ToUtf8(d.note);
            one::Json pays = one::Json::array();
            auto list = repo_->Payments(d.id);
            for (auto it = list.rbegin(); it != list.rend(); ++it) {
                one::Json po{ { "id", one::ToUtf8(it->uid) }, { "date", it->date.ToIso() }, { "amount", it->amount } };
                if (!it->note.empty())
                    po["note"] = one::ToUtf8(it->note);
                pays.push_back(std::move(po));
            }
            if (!pays.empty())
                o["payments"] = std::move(pays);
            debts.push_back(std::move(o));
        }
        return one::Json{ { "debts", std::move(debts) } };
    }

private:
    std::unique_ptr<DebtRepository> repo_;
    DebtRepository*                 repoRaw_ = nullptr;
    mutable std::map<int, HICON>    icons_;
};

} // namespace debts

ONE_REGISTER_MODULE(debts::DebtModule)   // ← dòng đăng ký duy nhất
