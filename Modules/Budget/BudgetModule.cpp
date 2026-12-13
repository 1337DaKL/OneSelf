// Module Ngân sách: hạn mức chi tiêu theo tháng, so với chi tiêu của module Tài chính, nhắc khi gần chạm / vượt hạn mức.
// Toàn bộ module nằm trong thư mục này; lõi chỉ biết nó qua IModule + dòng ONE_REGISTER_MODULE cuối file.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include "Modules/Budget/BudgetRes.h"
#include "Modules/Budget/BudgetRepository.h"
#include "Modules/Budget/BudgetView.h"
#include <cwctype>
#include <set>

namespace budget {

namespace {

COLORREF LevelColor(Level l)
{
    return l == Level::Over ? RGB(217, 48, 37) : (l == Level::Warn ? RGB(240, 150, 0) : RGB(30, 142, 62));
}

// Widget "Ngân sách tháng này": đã chi / hạn mức.
class BudgetWidget final : public one::IDashboardWidget {
public:
    explicit BudgetWidget(BudgetRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"month"; }
    std::wstring Title() const override { return L"Chia tiêu dùng tháng"; }
    std::vector<std::string> RefreshTopics() const override { return { "budget.*", "finance.*" }; }

    one::WidgetContent Build() override
    {
        one::StatCard c;
        c.caption = L"Chia tiêu dùng tháng";
        c.accent = RGB(2, 119, 189);
        if (!repo_) {
            c.value = L"—";
            return c;
        }
        const Overview ov = repo_->Compute(one::Date::Today());
        if (ov.rows.empty()) {
            c.value = L"Chưa đặt";
            c.delta = L"Đặt hạn mức chi tiêu cho từng hạng mục";
            return c;
        }
        int64_t spent = 0, limit = 0;
        if (const LimitRow* t = ov.TotalRow()) {
            spent = t->spent;
            limit = t->limit.amount;
        } else {
            for (const auto& r : ov.rows) {
                if (r.saving)
                    continue;   // quỹ tiết kiệm không tính vào chi tiêu
                spent += r.spent;
                limit += r.limit.amount;
            }
        }
        const int pct = limit > 0 ? static_cast<int>(spent * 100 / limit) : 0;
        c.value = one::FormatMoneyShort(spent) + L" / " + one::FormatMoneyShort(limit);
        c.delta = std::to_wstring(pct) + L"% đã chi · Chờ chia " + one::FormatMoneyShort(ov.pending);
        if (ov.overCount > 0) {
            c.accent = LevelColor(Level::Over);
            c.delta += L" · " + std::to_wstring(ov.overCount) + L" hạng mục vượt";
        } else if (ov.warnCount > 0) {
            c.accent = LevelColor(Level::Warn);
            c.delta += L" · " + std::to_wstring(ov.warnCount) + L" hạng mục gần chạm";
        }
        return c;
    }

private:
    BudgetRepository*& repo_;
};

// Widget danh sách "Hạng mục sắp / đã vượt hạn mức".
class NearLimitWidget final : public one::IDashboardWidget {
public:
    explicit NearLimitWidget(BudgetRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"near"; }
    std::wstring Title() const override { return L"Hạng mục gần hết ngân sách"; }
    one::WidgetSize Size() const override { return one::WidgetSize::Wide; }
    std::vector<std::string> RefreshTopics() const override { return { "budget.*", "finance.*" }; }

    one::WidgetContent Build() override
    {
        one::ShortList l;
        l.emptyText = L"Chưa có hạng mục nào gần chạm hạn mức.";
        if (!repo_)
            return l;
        const Overview ov = repo_->Compute(one::Date::Today());
        int n = 0;
        for (const auto& r : ov.rows) {
            if (r.level == Level::Ok)
                continue;
            one::ListRow row;
            row.text = r.name + L" · " + one::FormatMoney(r.spent) + L" / " + one::FormatMoney(r.limit.amount);
            row.detail = r.level == Level::Over ? L"vượt " + one::FormatMoney(-r.remaining) : std::to_wstring(r.percent) + L"% · còn " + one::FormatMoney(r.remaining);
            row.warn = r.level == Level::Over;
            row.marker = LevelColor(r.level);
            row.key = r.limit.uid;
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
    BudgetRepository*& repo_;
};

} // namespace

class BudgetModule final : public one::IModule {
public:
    ~BudgetModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Chia tiêu dùng"; }
    int GetDefaultOrder() const override { return 23; }
    int GetResourceBase() const override { return 17000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_BUDGET, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Hạn mức ngân sách và trạng thái nhắc", R"SQL(
                CREATE TABLE bud_limits (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    item_uid TEXT,
                    amount INTEGER NOT NULL CHECK (amount > 0),
                    alert_pct INTEGER NOT NULL DEFAULT 80 CHECK (alert_pct BETWEEN 1 AND 100),
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL
                );
                CREATE UNIQUE INDEX ux_bud_limits_item ON bud_limits(COALESCE(item_uid, ''));
                CREATE TABLE bud_alerts (
                    month TEXT NOT NULL,
                    limit_uid TEXT NOT NULL,
                    level INTEGER NOT NULL,
                    PRIMARY KEY (month, limit_uid)
                );
            )SQL", nullptr },
            { 2, L"Chia ngân sách theo tháng: mỗi tháng một kỳ, có quỹ tháng", R"SQL(
                ALTER TABLE bud_limits ADD COLUMN month TEXT NOT NULL DEFAULT '';
                UPDATE bud_limits SET month = strftime('%Y-%m', 'now', 'localtime') WHERE month = '';
                DROP INDEX IF EXISTS ux_bud_limits_item;
                CREATE UNIQUE INDEX ux_bud_limits_month_item ON bud_limits(month, COALESCE(item_uid, ''));
                CREATE TABLE bud_periods (
                    month TEXT PRIMARY KEY,
                    pool INTEGER NOT NULL CHECK (pool >= 0),
                    source TEXT
                );
            )SQL", nullptr },
            { 3, L"Kỳ tháng: chỉ tính chi tiêu từ một ngày (khi làm lại giữa tháng)", R"SQL(
                ALTER TABLE bud_periods ADD COLUMN from_date TEXT;
            )SQL", nullptr },
            { 4, L"Khoản chi tiêu thuộc Chia tiêu dùng", R"SQL(
                CREATE TABLE bud_items (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    name TEXT NOT NULL,
                    active INTEGER NOT NULL DEFAULT 1,
                    sort_order INTEGER NOT NULL DEFAULT 0
                );
            )SQL", nullptr },
            { 5, L"Loại khoản quỹ: Chi tiêu hoặc Tiết kiệm", R"SQL(
                ALTER TABLE bud_items ADD COLUMN kind TEXT NOT NULL DEFAULT 'spend';
            )SQL", nullptr },
        };
    }

    void Initialize(one::ICoreServices* core) override
    {
        repo_ = std::make_unique<BudgetRepository>(*core);
        repoRaw_ = repo_.get();
        // Có chi tiêu mới / sửa / xóa trong Tài chính -> kiểm tra ngưỡng. Lúc khởi động cũng kiểm tra một lần.
        subFinance_ = core->Events().Subscribe("finance.transaction.*", [this](const one::Event&) { Check(); });
        subCleared_ = core->Events().Subscribe("finance.data.cleared", [this](const one::Event&) {
            if (repo_) {
                try {
                    repo_->ClearAll();
                    repo_->ClearItems();
                } catch (...) {
                }
            }
        });
        subCheck_ = core->Events().Subscribe("budget.check", [this](const one::Event&) { Check(); });
        try {
            repo_->InitialSync();
        } catch (...) {
        }
        core->Events().Post({ "budget.check", L"", one::Json::object() });
    }

    void Shutdown() override
    {
        subFinance_.Reset();
        subCheck_.Reset();
        subCleared_.Reset();
        repoRaw_ = nullptr;
        repo_.reset();
    }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest& request) override
    {
        if (!repo_)
            throw one::Error(L"Module Chia tiêu dùng chưa sẵn sàng");
        auto view = std::make_unique<CBudgetView>(*repo_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Chia tiêu dùng");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<BudgetWidget>(repoRaw_));
        w.push_back(std::make_unique<NearLimitWidget>(repoRaw_));
        return w;
    }

    // data = { "periods": [ { "month": "YYYY-MM", "pool": đồng, "source"?: khóa nguồn } ],
    //          "limits":  [ { "id", "month"?: "YYYY-MM" (mặc định tháng hiện tại), "category"?: uid hạng mục (bỏ trống = tổng cả tháng), "amount", "alert"?: 1..100 } ] }
    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!repo_)
            throw one::Error(L"Module Chia tiêu dùng chưa sẵn sàng");
        one::JsonReader r(report);
        if (!data.is_object()) {
            r.Fail("data", L"phải là object");
            return;
        }
        r.CheckKeys(data, "data", { "limits", "periods" });
        auto& db = repo_->Core().Db();
        if (options.mode == one::ImportMode::Replace) {
            report.removed += static_cast<int>(one::QueryInt(db, "SELECT COUNT(*) FROM bud_limits"));
            repo_->ClearAll();
        }
        auto validMonth = [](const std::wstring& m) {
            return m.size() == 7 && m[4] == L'-' && iswdigit(m[0]) && iswdigit(m[1]) && iswdigit(m[2]) && iswdigit(m[3]) && iswdigit(m[5]) && iswdigit(m[6]);
        };
        if (const one::Json* arr = r.Array(data, "periods", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.periods[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "month", "pool", "source", "from" });
                const int before = r.Errors();
                auto month = r.Str(o, "month", p, true);
                auto pool = r.Int(o, "pool", p, 0, 1000000000000LL, true);
                auto source = r.Str(o, "source", p);
                auto fromDate = r.DateIso(o, "from", p);
                if (!month || !pool || r.Errors() != before)
                    continue;
                if (!validMonth(*month)) {
                    r.Fail(p + ".month", L"phải có dạng YYYY-MM");
                    continue;
                }
                try {
                    repo_->SavePeriod({ *month, *pool, source.value_or(L""), fromDate });
                } catch (const std::exception& ex) {
                    r.Fail(p, one::WhatW(ex));
                }
            }
        }
        std::set<std::wstring> ids;
        if (const one::Json* arr = r.Array(data, "limits", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.limits[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "id", "month", "category", "amount", "alert" });
                const int before = r.Errors();
                auto id = r.Str(o, "id", p, true);
                auto month = r.Str(o, "month", p);
                auto category = r.Str(o, "category", p);
                auto amount = r.Int(o, "amount", p, 1, 1000000000000LL, true);
                auto alert = r.Int(o, "alert", p, 1, 100);
                if (!id || !amount || r.Errors() != before)
                    continue;
                if (month && !validMonth(*month)) {
                    r.Fail(p + ".month", L"phải có dạng YYYY-MM");
                    continue;
                }
                if (!ids.insert(*id).second) {
                    r.Fail(p + ".id", L"trùng id \"" + *id + L"\"");
                    continue;
                }
                Limit l;
                l.uid = *id;
                l.month = month.value_or(MonthKey(one::Date::Today()));
                l.itemUid = category.value_or(L"");
                l.amount = *amount;
                l.alertPct = alert ? static_cast<int>(*alert) : 80;
                auto existing = repo_->FindByUid(l.uid);
                if (!existing)
                    existing = repo_->FindByItem(l.itemUid, l.month);   // cùng tháng, cùng hạng mục: cập nhật thay vì báo trùng
                if (existing) {
                    l.id = existing->id;
                    l.uid = existing->uid;
                }
                try {
                    repo_->Save(l);
                } catch (const std::exception& ex) {
                    r.Fail(p, one::WhatW(ex));
                    continue;
                }
                existing ? ++report.updated : ++report.added;
            }
        }
        if (!r.Errors()) {
            repo_->Core().History().Record(L"catalog", L"budget", one::ChangeAction::Import, L"Chia tiêu dùng", L"", L"nhập từ JSON");
            repo_->Publish();
        }
    }

    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!repo_)
            throw one::Error(L"Module Chia tiêu dùng chưa sẵn sàng");
        one::Json periods = one::Json::array();
        for (const Period& p : repo_->AllPeriods()) {
            one::Json o{ { "month", one::ToUtf8(p.month) }, { "pool", p.pool } };
            if (!p.source.empty())
                o["source"] = one::ToUtf8(p.source);
            if (p.from)
                o["from"] = p.from->ToIso();
            periods.push_back(std::move(o));
        }
        one::Json limits = one::Json::array();
        for (const Limit& l : repo_->AllLimits()) {
            one::Json o{ { "id", one::ToUtf8(l.uid) }, { "month", one::ToUtf8(l.month) }, { "amount", l.amount }, { "alert", l.alertPct } };
            if (!l.itemUid.empty())
                o["category"] = one::ToUtf8(l.itemUid);
            limits.push_back(std::move(o));
        }
        return one::Json{ { "periods", std::move(periods) }, { "limits", std::move(limits) } };
    }

private:
    void Check()
    {
        if (!repo_)
            return;
        try {
            repo_->CheckAlerts();
        } catch (const std::exception& ex) {
            repo_->Core().Log().Error(L"Kiểm tra ngân sách lỗi: " + one::WhatW(ex));
        }
    }

    std::unique_ptr<BudgetRepository> repo_;
    BudgetRepository*                 repoRaw_ = nullptr;
    one::Subscription                 subFinance_, subCheck_, subCleared_;
    mutable std::map<int, HICON>      icons_;
};

} // namespace budget

ONE_REGISTER_MODULE(budget::BudgetModule)   // ← dòng đăng ký duy nhất
