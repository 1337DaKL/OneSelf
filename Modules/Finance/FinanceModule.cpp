// Module Tài chính: quỹ, thu nhập, ngân sách, giao dịch, chia lương, chi lớn dự kiến, đường tích lũy.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include "Core/Sdk/Color.h"
#include <set>
#include "Modules/Finance/FinanceRes.h"
#include "Modules/Finance/FinanceMigrations.h"
#include "Modules/Finance/Service/FinanceService.h"
#include "Modules/Finance/Service/TelegramIntake.h"
#include "Modules/Finance/Json/FinanceJson.h"
#include "Modules/Finance/Views/FinanceView.h"

namespace finance {

namespace {

// Cho module khác tham chiếu: "finance:planned:<uid>", "finance:fund:<uid>".
class FinanceEntityProvider final : public one::IEntityProvider {
public:
    explicit FinanceEntityProvider(FinanceService*& svc) : svc_(svc) {}

    std::optional<one::EntityInfo> Describe(std::wstring_view type, std::wstring_view uid) override
    {
        if (!svc_)
            return std::nullopt;
        if (type == L"planned") {
            auto p = svc_->Repo().FindPlannedByUid(std::wstring(uid));
            if (!p)
                return std::nullopt;
            one::EntityInfo info;
            info.title = p->title;
            const int64_t amount = p->estimated.value_or(p->maxAmount.value_or(0));
            info.subtitle = (amount ? L"dự kiến " + one::FormatMoneyShort(amount) : L"chưa ước tính") +
                            (p->due ? L" · hạn " + p->due->ToDisplay() : L"");
            info.statusText = PlannedStatusLabel(p->status);
            info.done = p->status == PlannedStatus::Done;
            return info;
        }
        if (type == L"fund") {
            auto f = svc_->Repo().FindFundByUid(std::wstring(uid));
            if (!f)
                return std::nullopt;
            return one::EntityInfo{ f->name, L"Số dư " + one::FormatMoney(f->balance), L"", false, f->archived };
        }
        return std::nullopt;
    }

    std::optional<std::wstring> PickEntity(CWnd*, std::wstring_view) override { return std::nullopt; }

    void Open(std::wstring_view type, std::wstring_view uid) override
    {
        if (!svc_)
            return;
        one::ViewRequest req;
        if (type == L"planned")
            req.args = one::Json{ { "page", "planned" }, { "select", one::ToUtf8(uid) } };
        svc_->Core().Ui().OpenView(kModuleId, req);
    }

private:
    FinanceService*& svc_;
};

} // namespace

namespace {

// Widget "Các quỹ": tổng tài sản + số dư từng quỹ.
class FundsWidget final : public one::IDashboardWidget {
public:
    explicit FundsWidget(FinanceService*& svc) : svc_(svc) {}
    std::wstring Id() const override { return L"funds"; }
    std::wstring Title() const override { return L"Tiền đang có"; }
    std::vector<std::string> RefreshTopics() const override { return { "finance.*", "budget.*", "savings.*" }; }

    one::WidgetContent Build() override
    {
        one::ShortList list;
        list.emptyText = L"Chưa có dữ liệu.";
        if (!svc_)
            return list;
        const auto p = svc_->Pools();
        auto add = [&](const std::wstring& text, int64_t v, COLORREF marker, bool warn = false) {
            one::ListRow r;
            r.text = text;
            r.detail = one::FormatMoney(v);
            r.marker = marker;
            r.warn = warn;
            r.key = L"pool";
            list.rows.push_back(std::move(r));
        };
        add(L"Tổng tiền đang có", p.cash, RGB(32, 33, 36), p.cash < 0);
        add(L"Chờ chia (chưa chia vào quỹ nào)", p.pending, RGB(128, 134, 139), p.pending < 0);
        if (p.hasBudget) {
            add(L"Ví chính (các quỹ chi tiêu)", p.wallet, RGB(26, 115, 232), p.wallet < 0);
            add(L"Tiết kiệm", p.saving, RGB(15, 118, 110));
        }
        return list;
    }

    void OnClick(const std::wstring&) override
    {
        if (svc_)
            svc_->Core().Ui().OpenView(kModuleId, {});
    }

private:
    FinanceService*& svc_;
};

class MonthWidget final : public one::IDashboardWidget {
public:
    explicit MonthWidget(FinanceService*& svc) : svc_(svc) {}
    std::wstring Id() const override { return L"month"; }
    std::wstring Title() const override { return L"Thu chi tháng này"; }
    std::vector<std::string> RefreshTopics() const override { return { "finance.*" }; }

    one::WidgetContent Build() override
    {
        one::StatCard card;
        if (!svc_)
            return card;
        const Date today = Date::Today();
        const MonthSummary s = svc_->SummaryFor(today.y, today.m);
        card.value = s.expense > 0 ? L"−" + one::FormatMoneyShort(s.expense) : std::wstring(L"0 đ");
        card.caption = L"Đã chi trong tháng " + std::to_wstring(today.m) + L"/" + std::to_wstring(today.y);
        card.delta = L"Thu: " + one::FormatMoney(s.income) + L"  ·  còn lại: " + one::FormatMoney(s.income - s.expense);
        card.accent = s.expense > s.income ? RGB(197, 34, 31) : RGB(24, 128, 56);
        return card;
    }

private:
    FinanceService*& svc_;
};

} // namespace

class FinanceModule final : public one::IModule {
public:
    FinanceModule() : provider_(svcRaw_) {}
    ~FinanceModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Thu-Chi"; }
    int GetDefaultOrder() const override { return 20; }
    int GetResourceBase() const override { return 3000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_FINANCE, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override { return Migrations(); }

    void Initialize(one::ICoreServices* core) override
    {
        core_ = core;
        service_ = std::make_unique<FinanceService>(*core);
        svcRaw_ = service_.get();
        service_->Deposits().SyncReminders();
        try {
            service_->PendingFundId();   // quỹ "Chờ chia" luôn có sẵn
        } catch (...) {
        }
    }

    void Shutdown() override
    {
        svcRaw_ = nullptr;
        service_.reset();
        core_ = nullptr;
    }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest& request) override
    {
        if (!service_)
            throw one::Error(L"Module Tài chính chưa sẵn sàng");
        auto view = std::make_unique<CFinanceView>(*service_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Tài chính");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<MonthWidget>(svcRaw_));
        w.push_back(std::make_unique<FundsWidget>(svcRaw_));
        return w;
    }

    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!service_)
            throw one::Error(L"Module Tài chính chưa sẵn sàng");
        ImportFinanceJson(*service_, data, options, report);
    }

    one::Json ExportJson(const one::ExportOptions& options) override
    {
        if (!service_)
            throw one::Error(L"Module Tài chính chưa sẵn sàng");
        return ExportFinanceJson(*service_, options);
    }

    one::IEntityProvider* GetEntityProvider() override { return &provider_; }

    // Mốc/mục kế hoạch xong -> nhắc ghi nhận khoản chi lớn đang liên kết với nó.
    // Không phụ thuộc module Kế hoạch: chỉ biết tên event và định dạng tham chiếu.
    std::vector<std::string> GetSubscribedTopics() const override { return { "planner.item.completed", "core.day.changed", "budget.items.changed", "savings.deposit.closed", "debts.cash.out", "debts.cash.in", "telegram.message.received", "telegram.daily.reminder" }; }

    // Khoản chi tiêu do module Chia tiêu dùng quản lý; Thu-Chi giữ một bản sao (để các khoản chi trỏ vào) và chỉ biết tên event + định dạng.
    // payload = { "items": [ { "uid", "name", "active", "sort" } ] }
    void MirrorBudgetItems(const one::Json& payload)
    {
        if (!service_ || !payload.is_object() || !payload.contains("items") || !payload["items"].is_array())
            return;
        auto& db = service_->Core().Db();
        std::vector<std::wstring> fundsBefore;
        try {
            fundsBefore = ActiveFundNames(*service_);
        } catch (...) {
        }
        try {
            one::Transaction tx(db);
            std::set<std::wstring> keep;
            for (const auto& it : payload["items"]) {
                const std::wstring uid = one::JsonGetWString(it, "uid"), name = one::JsonGetWString(it, "name");
                if (uid.empty() || name.empty())
                    continue;
                const int64_t active = it.value("active", true) ? 1 : 0;
                const int64_t sort = it.value("sort", static_cast<int64_t>(0));
                keep.insert(uid);
                auto sel = db.Prepare("SELECT COUNT(*) FROM fin_budget_items WHERE uid = ?1");
                sel->Bind(1, uid);
                const bool exists = sel->Step() && sel->GetInt(0) > 0;
                auto st = db.Prepare(exists ? "UPDATE fin_budget_items SET name = ?2, active = ?3, sort_order = ?4 WHERE uid = ?1"
                                            : "INSERT INTO fin_budget_items(uid, name, active, sort_order) VALUES(?1, ?2, ?3, ?4)");
                st->Bind(1, uid).Bind(2, name).Bind(3, active).Bind(4, sort);
                st->Step();
            }
            std::vector<std::pair<int64_t, std::wstring>> existing;
            {
                auto all = db.Prepare("SELECT id, uid FROM fin_budget_items");
                while (all->Step())
                    existing.push_back({ all->GetInt64(0), all->GetText(1) });
            }
            for (const auto& ex : existing) {
                if (keep.count(ex.second))
                    continue;
                auto cnt = db.Prepare("SELECT COUNT(*) FROM fin_transactions WHERE budget_item_id = ?1");
                cnt->Bind(1, ex.first);
                const bool used = cnt->Step() && cnt->GetInt(0) > 0;
                auto st = db.Prepare(used ? "UPDATE fin_budget_items SET active = 0 WHERE id = ?1" : "DELETE FROM fin_budget_items WHERE id = ?1");
                st->Bind(1, ex.first);
                st->Step();
            }
            service_->Core().Events().Publish({ "finance.catalog.changed", L"", one::Json{ { "table", "fin_budget_items" } } });
            tx.Commit();
            // Có quỹ mới (hoặc mã quỹ đổi): bot Telegram báo luôn để mã quỹ trong tin nhắn nhập nhanh không bị thiếu.
            if (const std::wstring note = DescribeFundChanges(fundsBefore, ActiveFundNames(*service_)); !note.empty())
                service_->Core().Events().Publish({ "telegram.send", L"", one::Json{ { "text", one::ToUtf8(note) } } });
        } catch (const std::exception& ex) {
            service_->Core().Log().Error(L"Không cập nhật khoản chi tiêu từ Chia tiêu dùng: " + one::WhatW(ex));
        }
    }

    // Module Tiết kiệm tất toán một sổ: gốc + lãi quay về quỹ "Chờ chia" dưới dạng một khoản thu. Chỉ biết tên event + số liệu.
    // payload = { "uid", "name", "amount": gốc + lãi, "date": "YYYY-MM-DD" }
    void ReceiveDepositClosed(const one::Json& payload)
    {
        if (!service_ || !payload.is_object())
            return;
        const int64_t amount = payload.value("amount", static_cast<int64_t>(0));
        if (amount <= 0)
            return;
        const std::wstring name = one::JsonGetWString(payload, "name");
        const one::Date today = one::Date::Today();
        one::Date when = today;
        if (auto pd = one::Date::Parse(one::JsonGetWString(payload, "date")); pd && !(*pd < today.FirstOfMonth()) && !(today < *pd))
            when = *pd;   // tháng trước đã khóa: ngày tất toán trong quá khứ thì ghi vào hôm nay
        try {
            Transaction t;
            t.kind = TxnKind::Income;
            t.amount = amount;
            t.date = when;
            t.toFund = service_->PendingFundId();
            t.incomeSource = service_->EnsureIncomeSource(L"Tất toán sổ tiết kiệm");
            const bool funded = payload.value("funded", false);
            t.description = L"Tất toán sổ " + name + (funded ? L" (tiền lãi)" : L" (gốc + lãi)");
            service_->SaveTransaction(t);
            core_->Notifier().Notify(L"Đã chuyển về Chờ chia", L"Tất toán sổ " + name + L": " + one::FormatMoney(amount) + (funded ? L" tiền lãi đã về quỹ Chờ chia (tiền gốc đã nhả khỏi quỹ Tiết kiệm)." : L" (gốc + lãi) đã về quỹ Chờ chia."),
                                     one::NotifyLevel::Info, one::OpenTarget{ std::wstring(L"finance"), one::ViewRequest{} });
        } catch (const std::exception& ex) {
            core_->Log().Error(L"Không ghi được khoản thu từ tất toán sổ: " + one::WhatW(ex));
            core_->Notifier().Notify(L"Tất toán sổ", L"Không chuyển được tiền về Chờ chia: " + one::WhatW(ex), one::NotifyLevel::Warning);
        }
    }

    // Module Công nợ: cho vay -> chi từ một quỹ; họ trả / mình đi vay -> thu vào "Chờ chia"; mình trả nợ -> chi từ một quỹ. Chỉ biết tên event + số liệu.
    // out: { "amount", "item": uid quỹ, "description" }   in: { "amount", "source": tên nguồn, "description" }
    void ReceiveDebtCash(const one::Json& payload, bool out)
    {
        if (!service_ || !payload.is_object())
            return;
        const int64_t amount = payload.value("amount", static_cast<int64_t>(0));
        if (amount <= 0)
            return;
        const std::wstring desc = one::JsonGetWString(payload, "description");
        try {
            Transaction t;
            t.amount = amount;
            t.date = one::Date::Today();
            t.description = desc;
            if (out) {
                const std::wstring uid = one::JsonGetWString(payload, "item");
                for (const auto& b : service_->Budgets())
                    if (b.uid == uid)
                        t.budgetItem = b.id;
                if (!t.budgetItem)
                    throw one::Error(L"Không tìm thấy quỹ để chi");
                t.kind = TxnKind::Expense;
                t.fromFund = service_->PendingFundId();
            } else {
                t.kind = TxnKind::Income;
                t.toFund = service_->PendingFundId();
                t.incomeSource = service_->EnsureIncomeSource(one::JsonGetWString(payload, "source", L"Công nợ"));
            }
            service_->SaveTransaction(t);
        } catch (const std::exception& ex) {
            core_->Log().Error(L"Không ghi được thu / chi từ công nợ: " + one::WhatW(ex));
            core_->Notifier().Notify(L"Công nợ", L"Không ghi được vào Thu-Chi: " + one::WhatW(ex), one::NotifyLevel::Warning);
        }
    }

    // Tin nhắn Telegram (lõi chuyển sang dạng event; module không biết Telegram): "Thu : ..." / "Chi : ..." -> ghi Thu-Chi rồi nhắn lại kết quả.
    // payload = { "chat", "text", "date": "YYYY-MM-DD", ... }; trả lời bằng event "telegram.send" { "chat", "text" }.
    void ReceiveTelegram(const one::Json& payload)
    {
        if (!service_ || !payload.is_object())
            return;
        const std::wstring text = one::JsonGetWString(payload, "text");
        const one::Date when = one::Date::Parse(one::JsonGetWString(payload, "date")).value_or(one::Date::Today());
        const std::wstring reply = HandleTelegramText(*service_, text, when);
        service_->Core().Events().Publish({ "telegram.send", L"", one::Json{ { "chat", one::ToUtf8(one::JsonGetWString(payload, "chat")) }, { "text", one::ToUtf8(reply) } } });
    }

    void OnEvent(const one::Event& e) override
    {
        if (e.topic == "telegram.daily.reminder") {
            if (service_)
                service_->Core().Events().Publish({ "telegram.send", L"", one::Json{ { "text", one::ToUtf8(BuildDailyReminder(*service_, one::Date::Today())) } } });
            return;
        }
        if (e.topic == "telegram.message.received") {
            ReceiveTelegram(e.payload);
            return;
        }
        if (e.topic == "debts.cash.out" || e.topic == "debts.cash.in") {
            ReceiveDebtCash(e.payload, e.topic == "debts.cash.out");
            return;
        }
        if (e.topic == "savings.deposit.closed") {
            ReceiveDepositClosed(e.payload);
            return;
        }
        if (e.topic == "budget.items.changed") {
            MirrorBudgetItems(e.payload);
            return;
        }
        if (service_ && e.topic == "core.day.changed") {
            service_->Deposits().SyncReminders();   // sổ tái tục sang kỳ mới
            return;
        }
        if (!service_ || e.topic != "planner.item.completed")
            return;
        const std::wstring uid = one::JsonGetWString(e.payload, "uid");
        if (uid.empty())
            return;
        for (const auto& p : service_->Repo().FindPlannedByLink(L"planner:item:" + uid)) {
            if (p.status != PlannedStatus::Planned)
                continue;
            const int64_t amount = p.estimated.value_or(p.maxAmount.value_or(0));
            const std::wstring title = one::JsonGetWString(e.payload, "title");
            one::OpenTarget target;
            target.moduleId = kModuleId;
            target.request.args = one::Json{ { "page", "planned" }, { "select", one::ToUtf8(p.uid) } };
            core_->Notifier().Notify(L"Thu-Chi",
                                     L"\"" + title + L"\" đã xong — ghi nhận khoản chi \"" + p.title + L"\"" +
                                         (amount ? L" (" + one::FormatMoneyShort(amount) + L")" : L"") +
                                         L" ở trang Chi lớn dự kiến.",
                                     one::NotifyLevel::Info, target);
        }
    }

private:
    one::ICoreServices*             core_ = nullptr;
    std::unique_ptr<FinanceService> service_;
    FinanceService*                 svcRaw_ = nullptr;
    FinanceEntityProvider           provider_;
    mutable std::map<int, HICON>    icons_;
};

} // namespace finance

ONE_REGISTER_MODULE(finance::FinanceModule)
