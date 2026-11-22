// Module Tài chính: quỹ, thu nhập, ngân sách, giao dịch, chia lương, chi lớn dự kiến, đường tích lũy.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include "Core/Sdk/Color.h"
#include "Modules/Finance/FinanceRes.h"
#include "Modules/Finance/FinanceMigrations.h"
#include "Modules/Finance/Service/FinanceService.h"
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
    std::wstring Title() const override { return L"Các quỹ"; }
    std::vector<std::string> RefreshTopics() const override { return { "finance.*" }; }

    one::WidgetContent Build() override
    {
        one::ShortList list;
        list.emptyText = L"Chưa có quỹ nào.";
        if (!svc_)
            return list;
        int64_t total = 0;
        for (const auto& f : svc_->Funds()) {
            total += f.balance;
            one::ListRow r;
            r.text = f.name;
            r.detail = one::FormatMoney(f.balance);
            r.marker = one::RgbIntToColorRef(f.color);
            r.warn = f.balance < 0;
            r.key = L"fund";
            list.rows.push_back(std::move(r));
        }
        if (!list.rows.empty()) {
            one::ListRow t;
            t.text = L"Tổng cộng";
            t.detail = one::FormatMoney(total);
            t.marker = RGB(32, 33, 36);
            t.key = L"fund";
            list.rows.insert(list.rows.begin(), std::move(t));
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

// Widget "Sổ tiết kiệm": tổng đang gửi, lãi dự kiến, sổ sắp đáo hạn.
class DepositWidget final : public one::IDashboardWidget {
public:
    explicit DepositWidget(FinanceService*& svc) : svc_(svc) {}
    std::wstring Id() const override { return L"deposits"; }
    std::wstring Title() const override { return L"Sổ tiết kiệm"; }
    std::vector<std::string> RefreshTopics() const override { return { "finance.*", "core.day.changed" }; }

    one::WidgetContent Build() override
    {
        one::StatCard card;
        card.accent = RGB(24, 128, 56);
        if (!svc_)
            return card;
        const Date today = Date::Today();
        int64_t principal = 0, expected = 0, accrued = 0;
        std::wstring soon;
        int64_t soonDays = INT64_MAX;
        int count = 0;
        for (const auto& d : svc_->Deposits().List(false)) {
            const DepositCycle c = CurrentCycle(d, today);
            principal += c.principal;
            expected += ExpectedInterest(d, today);
            accrued += AccruedInterest(d, today);
            ++count;
            if (d.kind == DepositKind::Term) {
                const int64_t left = c.maturity.ToSerial() - today.ToSerial();
                if (left >= 0 && left < soonDays) {
                    soonDays = left;
                    soon = d.name;
                }
            }
        }
        if (!count) {
            card.value = L"—";
            card.caption = L"Chưa ghi sổ tiết kiệm nào";
            return card;
        }
        card.value = one::FormatMoneyShort(principal);
        card.caption = std::to_wstring(count) + L" sổ · lãi dự kiến " + one::FormatMoney(expected);
        card.delta = L"Lãi đã chạy: " + one::FormatMoney(accrued) +
                     (soon.empty() ? std::wstring() : L" · " + soon + L" đáo hạn sau " + std::to_wstring(soonDays) + L" ngày");
        return card;
    }
    void OnClick(const std::wstring&) override {}

private:
    FinanceService*& svc_;
};

// Widget "Tháng này": thu - chi của tháng hiện tại.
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
    std::wstring GetDisplayName() const override { return L"Tài chính"; }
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
        w.push_back(std::make_unique<DepositWidget>(svcRaw_));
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
    std::vector<std::string> GetSubscribedTopics() const override { return { "planner.item.completed", "core.day.changed" }; }

    void OnEvent(const one::Event& e) override
    {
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
            core_->Notifier().Notify(L"Tài chính",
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
