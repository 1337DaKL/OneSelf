// Module Tiết kiệm: sổ gửi tiết kiệm ngân hàng (kỳ hạn, lãi, đáo hạn, nhắc nhở) + tổng đã chuyển vào các quỹ Tiết kiệm của Chia tiêu dùng.
// Toàn bộ module nằm trong thư mục này; lõi chỉ biết nó qua IModule + dòng ONE_REGISTER_MODULE cuối file.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include "Modules/Savings/SavRes.h"
#include "Modules/Savings/SavingsRepository.h"
#include "Modules/Savings/SavingsView.h"
#include <set>

namespace savings {

namespace {

// Widget "Tiết kiệm": tổng đang để dành.
class TotalWidget final : public one::IDashboardWidget {
public:
    explicit TotalWidget(SavingsRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"total"; }
    std::wstring Title() const override { return L"Tiết kiệm"; }
    std::vector<std::string> RefreshTopics() const override { return { "savings.*" }; }

    one::WidgetContent Build() override
    {
        one::StatCard c;
        c.caption = L"Đang để dành";
        c.accent = RGB(15, 118, 110);
        if (!repo_) {
            c.value = L"—";
            return c;
        }
        const Totals t = repo_->Summarize();
        c.value = one::FormatMoneyShort(t.Total());
        if (t.matured > 0) {
            c.accent = RGB(217, 48, 37);
            c.delta = std::to_wstring(t.matured) + L" sổ đã đáo hạn, chưa tất toán";
        } else if (t.dueSoon > 0) {
            c.accent = RGB(240, 150, 0);
            c.delta = std::to_wstring(t.dueSoon) + L" sổ đáo hạn trong 30 ngày";
        } else {
            c.delta = L"Sổ gửi " + one::FormatMoneyShort(t.depositsPrincipal) + L" · Từ Chia tiêu dùng " + one::FormatMoneyShort(t.fromBudget);
        }
        return c;
    }

private:
    SavingsRepository*& repo_;
};

// Widget danh sách "Hũ gần đạt mục tiêu / sổ sắp đáo hạn".
class UpcomingWidget final : public one::IDashboardWidget {
public:
    explicit UpcomingWidget(SavingsRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"upcoming"; }
    std::wstring Title() const override { return L"Sổ gửi sắp đáo hạn"; }
    one::WidgetSize Size() const override { return one::WidgetSize::Wide; }
    std::vector<std::string> RefreshTopics() const override { return { "savings.*" }; }

    one::WidgetContent Build() override
    {
        one::ShortList l;
        l.emptyText = L"Chưa có sổ gửi nào sắp đáo hạn.";
        if (!repo_)
            return l;
        for (const auto& r : repo_->Deposits(true)) {
            if (!r.maturity || r.daysToMaturity > 45)
                continue;
            one::ListRow row;
            row.text = L"Sổ " + r.d.name + L" · " + one::FormatMoney(r.d.principal) + L" + lãi " + one::FormatMoney(r.interest);
            row.detail = r.daysToMaturity < 0 ? L"đáo hạn " + std::to_wstring(-r.daysToMaturity) + L" ngày trước"
                                              : (r.daysToMaturity == 0 ? std::wstring(L"hôm nay") : L"còn " + std::to_wstring(r.daysToMaturity) + L" ngày");
            row.warn = r.daysToMaturity <= 0;
            row.marker = RGB(15, 118, 110);
            row.key = r.d.uid;
            l.rows.push_back(std::move(row));
            if (l.rows.size() >= 4)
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
    SavingsRepository*& repo_;
};

} // namespace

class SavingsModule final : public one::IModule {
public:
    ~SavingsModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Tiết kiệm"; }
    int GetDefaultOrder() const override { return 24; }
    int GetResourceBase() const override { return 18000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_SAVINGS, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Hũ tiết kiệm, giao dịch hũ và sổ gửi", R"SQL(
                CREATE TABLE sav_jars (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    name TEXT NOT NULL,
                    goal INTEGER CHECK (goal IS NULL OR goal > 0),
                    target_date TEXT,
                    note TEXT NOT NULL DEFAULT '',
                    created_at TEXT NOT NULL
                );
                CREATE TABLE sav_entries (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    jar_id INTEGER NOT NULL REFERENCES sav_jars(id),
                    entry_date TEXT NOT NULL,
                    amount INTEGER NOT NULL CHECK (amount <> 0),
                    note TEXT NOT NULL DEFAULT '',
                    created_at TEXT NOT NULL
                );
                CREATE INDEX ix_sav_entries_jar ON sav_entries(jar_id, entry_date);
                CREATE TABLE sav_deposits (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    name TEXT NOT NULL,
                    place TEXT NOT NULL DEFAULT '',
                    kind TEXT NOT NULL DEFAULT 'term' CHECK (kind IN ('term', 'flexible')),
                    principal INTEGER NOT NULL CHECK (principal > 0),
                    rate REAL NOT NULL DEFAULT 0,
                    term_months INTEGER NOT NULL DEFAULT 0,
                    start_date TEXT NOT NULL,
                    closed INTEGER NOT NULL DEFAULT 0,
                    closed_date TEXT,
                    actual_interest INTEGER NOT NULL DEFAULT 0,
                    note TEXT NOT NULL DEFAULT '',
                    created_at TEXT NOT NULL
                );
            )SQL", nullptr },
            { 2, L"Bỏ hũ tiết kiệm: module chỉ còn sổ gửi", R"SQL(
                DROP TABLE IF EXISTS sav_entries;
                DROP TABLE IF EXISTS sav_jars;
            )SQL", nullptr },
            { 3, L"Sổ gửi bằng tiền được chia cho quỹ Tiết kiệm", R"SQL(
                ALTER TABLE sav_deposits ADD COLUMN funded INTEGER NOT NULL DEFAULT 0;
            )SQL", nullptr },
        };
    }

    void Initialize(one::ICoreServices* core) override
    {
        repo_ = std::make_unique<SavingsRepository>(*core);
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
            throw one::Error(L"Module Tiết kiệm chưa sẵn sàng");
        auto view = std::make_unique<CSavingsView>(*repo_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Tiết kiệm");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<TotalWidget>(repoRaw_));
        w.push_back(std::make_unique<UpcomingWidget>(repoRaw_));
        return w;
    }

    // Sổ đã tất toán thì không nhắc nữa.
    bool OnReminderDue(const one::ReminderInfo& reminder, std::wstring& messageInOut) override
    {
        if (!repo_ || reminder.refKey.rfind(L"dep:", 0) != 0)
            return true;
        const size_t a = 4, b = reminder.refKey.find(L':', a);
        if (b == std::wstring::npos)
            return true;
        auto row = repo_->FindDepositByUid(reminder.refKey.substr(a, b - a));
        if (!row || row->d.closed)
            return false;
        messageInOut = row->d.name + L" · " + one::FormatMoney(row->d.principal) + L" + lãi dự kiến " + one::FormatMoney(row->interest);
        return true;
    }

    // data = { "deposits": [ { "id", "name", "place"?, "kind": "term"|"flexible", "amount", "rate", "months"?, "start", "closed"?: bool, "closedDate"?, "interest"?, "note"? } ] }
    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!repo_)
            throw one::Error(L"Module Tiết kiệm chưa sẵn sàng");
        one::JsonReader r(report);
        if (!data.is_object()) {
            r.Fail("data", L"phải là object");
            return;
        }
        r.CheckKeys(data, "data", { "jars", "deposits" });   // "jars" (hũ) cũ được bỏ qua
        auto& db = repo_->Core().Db();
        if (options.mode == one::ImportMode::Replace) {
            report.removed += static_cast<int>(one::QueryInt(db, "SELECT COUNT(*) FROM sav_deposits"));
            repo_->ClearAll();
        }
        std::set<std::wstring> ids;
        if (const one::Json* arr = r.Array(data, "deposits", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.deposits[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "id", "name", "place", "kind", "amount", "rate", "months", "start", "closed", "closedDate", "interest", "note" });
                const int before = r.Errors();
                auto id = r.Str(o, "id", p, true);
                auto name = r.Str(o, "name", p, true);
                auto place = r.Str(o, "place", p);
                auto kind = r.Str(o, "kind", p, true);
                auto amount = r.Int(o, "amount", p, 1, 1000000000000LL, true);
                auto rate = r.Number(o, "rate", p, 0, 100);
                auto months = r.Int(o, "months", p, 0, 600);
                auto start = r.DateIso(o, "start", p, true);
                auto closed = r.Bool(o, "closed", p);
                auto closedDate = r.DateIso(o, "closedDate", p);
                auto interest = r.Int(o, "interest", p, 0, 1000000000000LL);
                auto note = r.Str(o, "note", p);
                if (!id || !name || !kind || !amount || !start || r.Errors() != before)
                    continue;
                if (*kind != L"term" && *kind != L"flexible") {
                    r.Fail(p + ".kind", L"phải là \"term\" hoặc \"flexible\"");
                    continue;
                }
                if (!ids.insert(*id).second) {
                    r.Fail(p + ".id", L"trùng id \"" + *id + L"\"");
                    continue;
                }
                Deposit d;
                d.uid = *id;
                d.name = *name;
                d.place = place.value_or(L"");
                d.kind = *kind == L"term" ? DepositKind::Term : DepositKind::Flexible;
                d.principal = *amount;
                d.rate = rate.value_or(0);
                d.termMonths = months ? static_cast<int>(*months) : (d.kind == DepositKind::Term ? 6 : 0);
                d.start = *start;
                d.note = note.value_or(L"");
                auto existing = repo_->FindDepositByUid(d.uid);
                if (existing)
                    d.id = existing->d.id;
                int64_t depId = 0;
                try {
                    depId = repo_->SaveDepositUnfunded(d);
                    if (closed.value_or(false) && !(existing && existing->d.closed))
                        repo_->CloseDeposit(depId, closedDate.value_or(one::Date::Today()), interest.value_or(0));
                } catch (const std::exception& ex) {
                    r.Fail(p, one::WhatW(ex));
                    continue;
                }
                existing ? ++report.updated : ++report.added;
            }
        }
        if (!r.Errors()) {
            repo_->Core().History().Record(L"catalog", L"savings", one::ChangeAction::Import, L"Tiết kiệm", L"", L"nhập từ JSON");
            repo_->Publish();
        }
    }

    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!repo_)
            throw one::Error(L"Module Tiết kiệm chưa sẵn sàng");
        one::Json deposits = one::Json::array();
        for (const auto& row : repo_->Deposits(false)) {
            const Deposit& d = row.d;
            one::Json o{ { "id", one::ToUtf8(d.uid) }, { "name", one::ToUtf8(d.name) }, { "kind", d.kind == DepositKind::Term ? "term" : "flexible" },
                         { "amount", d.principal }, { "rate", d.rate }, { "start", d.start.ToIso() } };
            if (!d.place.empty())
                o["place"] = one::ToUtf8(d.place);
            if (d.kind == DepositKind::Term)
                o["months"] = d.termMonths;
            if (d.closed) {
                o["closed"] = true;
                if (d.closedDate)
                    o["closedDate"] = d.closedDate->ToIso();
                o["interest"] = d.actualInterest;
            }
            if (!d.note.empty())
                o["note"] = one::ToUtf8(d.note);
            deposits.push_back(std::move(o));
        }
        return one::Json{ { "deposits", std::move(deposits) } };
    }

private:
    std::unique_ptr<SavingsRepository> repo_;
    SavingsRepository*                 repoRaw_ = nullptr;
    mutable std::map<int, HICON>       icons_;
};

} // namespace savings

ONE_REGISTER_MODULE(savings::SavingsModule)   // ← dòng đăng ký duy nhất
