// Module Kế hoạch: Kế hoạch -> Giai đoạn -> Mục tiêu -> Task, mốc, chặng sự nghiệp.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Color.h"
#include "Modules/Planner/PlannerRes.h"
#include "Modules/Planner/PlannerMigrations.h"
#include "Modules/Planner/Service/PlannerService.h"
#include "Modules/Planner/Views/PlannerView.h"
#include "Modules/Planner/Views/PlanListView.h"
#include "Modules/Planner/Views/PlannerDialogs.h"
#include "Modules/Planner/Json/PlannerJson.h"

namespace planner {

namespace {

// Cho module khác tham chiếu tới mục kế hoạch: "planner:item:<uid>" và "planner:plan:<uid>".
class PlannerEntityProvider final : public one::IEntityProvider {
public:
    explicit PlannerEntityProvider(PlannerService*& svc) : svc_(svc) {}

    std::optional<one::EntityInfo> Describe(std::wstring_view type, std::wstring_view uid) override
    {
        if (!svc_)
            return std::nullopt;
        if (type == L"plan") {
            auto p = svc_->FindPlanByUid(std::wstring(uid));
            if (!p)
                return std::nullopt;
            return one::EntityInfo{ p->title, L"Kế hoạch v" + std::to_wstring(p->version),
                                    p->archived ? L"Đã lưu trữ" : L"Đang dùng", false, p->archived };
        }
        if (type != L"item")
            return std::nullopt;
        auto item = Resolve(std::wstring(uid));
        if (!item)
            return std::nullopt;
        const Catalog cat = svc_->LoadCatalog();
        const Status* st = cat.StatusById(item->statusId);
        auto plan = svc_->GetPlan(item->planId);
        one::EntityInfo info;
        info.title = item->title;
        info.subtitle = (plan ? plan->title : L"") + (item->due.date ? L" · hạn " + FormatDate(item->due) : L"");
        info.statusText = st ? st->name : L"";
        info.done = st && st->category == StatusCategory::Done;
        info.archived = plan && plan->archived;
        return info;
    }

    std::optional<std::wstring> PickEntity(CWnd* owner, std::wstring_view type) override
    {
        if (!svc_ || type != L"item")
            return std::nullopt;
        CItemPickerDlg dlg(*svc_, owner);
        if (dlg.DoModal() != IDOK || dlg.selectedUid.empty())
            return std::nullopt;
        return dlg.selectedUid;
    }

    void Open(std::wstring_view type, std::wstring_view uid) override
    {
        if (!svc_)
            return;
        one::ViewRequest req;
        if (type == L"plan") {
            req.navKey = L"plan:" + std::wstring(uid);
        } else {
            auto item = Resolve(std::wstring(uid));
            if (!item)
                return;
            auto plan = svc_->GetPlan(item->planId);
            if (!plan)
                return;
            req.navKey = L"plan:" + plan->uid;
            req.args = one::Json{ { "select", one::ToUtf8(item->uid) } };
        }
        svc_->Core().Ui().OpenView(kModuleId, req);
    }

private:
    // Tham chiếu tới mục của kế hoạch đã lưu trữ -> chuyển sang mục tương ứng ở phiên bản mới nhất.
    std::optional<PlanItem> Resolve(const std::wstring& uid)
    {
        auto item = svc_->FindItemByUid(uid);
        if (!item)
            return std::nullopt;
        auto plan = svc_->GetPlan(item->planId);
        if (plan && plan->archived)
            if (auto latest = svc_->FindLatestByOrigin(uid))
                return latest;
        return item;
    }

    PlannerService*& svc_;
};

} // namespace

namespace {

// Widget "Sắp đến hạn": mục chưa xong có hạn trong 60 ngày tới (hoặc đã quá hạn) của các kế hoạch đang dùng.
class UpcomingWidget final : public one::IDashboardWidget {
public:
    explicit UpcomingWidget(PlannerService*& svc) : svc_(svc) {}
    std::wstring    Id() const override { return L"upcoming"; }
    std::wstring    Title() const override { return L"Sắp đến hạn"; }
    one::WidgetSize Size() const override { return one::WidgetSize::Wide; }
    std::vector<std::string> RefreshTopics() const override { return { "planner.*" }; }

    one::WidgetContent Build() override
    {
        one::ShortList list;
        list.emptyText = L"Không có mục nào đến hạn trong 60 ngày tới.";
        if (!svc_)
            return list;
        const Date today = Date::Today();
        struct Row {
            int64_t       serial;
            one::ListRow  row;
        };
        std::vector<Row> rows;
        for (const auto& p : svc_->ListPlans()) {
            if (p.archived)
                continue;
            PlanData d = svc_->LoadPlan(p.id);
            for (const auto& it : d.items) {
                if (!it.due.date)
                    continue;
                const StatusCategory cat = d.catalog.CategoryOf(it.statusId);
                if (cat == StatusCategory::Done || cat == StatusCategory::Cancelled)
                    continue;
                // Bỏ mục có con (giai đoạn/mục tiêu lớn) để danh sách tập trung vào việc cụ thể.
                const bool hasChildren = std::any_of(d.items.begin(), d.items.end(),
                                                     [&](const PlanItem& c) { return c.parentId == it.id; });
                if (hasChildren)
                    continue;
                const int64_t days = it.due.date->ToSerial() - today.ToSerial();
                if (days > 60)
                    continue;
                one::ListRow r;
                r.text = it.title;
                std::wstring when = FormatDate(it.due);
                if (days < 0)
                    when += L" · quá hạn " + std::to_wstring(-days) + L" ngày";
                else if (days == 0)
                    when += L" · hôm nay";
                else
                    when += L" · còn " + std::to_wstring(days) + L" ngày";
                r.detail = when;
                r.warn = days < 0;
                if (const Status* st = d.catalog.StatusById(it.statusId))
                    r.marker = one::RgbIntToColorRef(st->color);
                r.key = p.uid + L"|" + it.uid;
                rows.push_back({ it.due.date->ToSerial(), std::move(r) });
            }
        }
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.serial < b.serial; });
        for (auto& r : rows)
            list.rows.push_back(std::move(r.row));
        return list;
    }

    void OnClick(const std::wstring& key) override
    {
        const size_t bar = key.find(L'|');
        if (!svc_ || bar == std::wstring::npos)
            return;
        one::ViewRequest req;
        req.navKey = L"plan:" + key.substr(0, bar);
        req.args = one::Json{ { "select", one::ToUtf8(key.substr(bar + 1)) } };
        svc_->Core().Ui().OpenView(kModuleId, req);
    }

private:
    PlannerService*& svc_;
};

// Widget "Tiến độ kế hoạch": % hoàn thành của kế hoạch đang dùng đầu tiên.
class ProgressWidget final : public one::IDashboardWidget {
public:
    explicit ProgressWidget(PlannerService*& svc) : svc_(svc) {}
    std::wstring Id() const override { return L"progress"; }
    std::wstring Title() const override { return L"Tiến độ kế hoạch"; }
    std::vector<std::string> RefreshTopics() const override { return { "planner.*" }; }

    one::WidgetContent Build() override
    {
        one::StatCard card;
        card.value = L"—";
        card.caption = L"Chưa có kế hoạch đang dùng";
        if (!svc_)
            return card;
        for (const auto& p : svc_->ListPlans()) {
            if (p.archived)
                continue;
            PlanData d = svc_->LoadPlan(p.id);
            wchar_t buf[16];
            swprintf_s(buf, L"%.0f%%", d.progress);
            card.value = buf;
            card.caption = p.title;
            card.progress = d.progress / 100.0;
            card.delta = d.overdueCount > 0 ? std::to_wstring(d.overdueCount) + L" mục đang quá hạn"
                                            : std::wstring(L"Không có mục quá hạn");
            if (d.overdueCount > 0)
                card.accent = RGB(197, 34, 31);
            break;
        }
        return card;
    }

private:
    PlannerService*& svc_;
};

} // namespace

class PlannerModule final : public one::IModule {
public:
    PlannerModule() : provider_(svcRaw_) {}
    ~PlannerModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Kế hoạch"; }
    int GetDefaultOrder() const override { return 10; }
    int GetResourceBase() const override { return 2000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_PLANNER, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override { return Migrations(); }

    void Initialize(one::ICoreServices* core) override
    {
        core_ = core;
        service_ = std::make_unique<PlannerService>(*core);
        svcRaw_ = service_.get();
    }

    void Shutdown() override
    {
        svcRaw_ = nullptr;
        service_.reset();
        core_ = nullptr;
    }

    std::vector<one::NavNode> GetNavNodes() override
    {
        std::vector<one::NavNode> nodes;
        if (!service_)
            return nodes;
        for (const auto& p : service_->ListPlans()) {
            std::wstring text = p.title;
            if (p.archived)
                text += L" (v" + std::to_wstring(p.version) + L", lưu trữ)";
            else if (p.version > 1)
                text += L" (v" + std::to_wstring(p.version) + L")";
            nodes.push_back({ L"plan:" + p.uid, text, {} });
        }
        return nodes;
    }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest& request) override
    {
        if (!service_)
            throw one::Error(L"Module Kế hoạch chưa sẵn sàng");
        const std::wstring& key = request.navKey;
        if (key.empty()) {
            auto view = std::make_unique<CPlanListView>(*service_);
            if (!view->CreateView(parent))
                throw one::Error(L"Không tạo được danh sách kế hoạch");
            return view;
        }
        if (key.rfind(L"plan:", 0) == 0) {
            auto plan = service_->FindPlanByUid(key.substr(5));
            if (!plan)
                throw one::Error(L"Kế hoạch không còn tồn tại (có thể đã bị xóa)");
            auto view = std::make_unique<CPlannerView>(*service_, plan->id);
            if (!view->CreateView(parent, request))
                throw one::Error(L"Không tạo được màn hình kế hoạch");
            return view;
        }
        throw one::Error(L"Không có màn hình '" + key + L"' trong module Kế hoạch");
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<ProgressWidget>(svcRaw_));
        w.push_back(std::make_unique<UpcomingWidget>(svcRaw_));
        return w;
    }

    std::unique_ptr<CPropertyPage> GetSettingsPage() override
    {
        if (!service_)
            return nullptr;
        return std::make_unique<CPlannerSettingsPage>(*service_);
    }

    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!service_)
            throw one::Error(L"Module Kế hoạch chưa sẵn sàng");
        ImportPlannerJson(*service_, data, options, report);
    }

    one::Json ExportJson(const one::ExportOptions& options) override
    {
        if (!service_)
            throw one::Error(L"Module Kế hoạch chưa sẵn sàng");
        return ExportPlannerJson(*service_, options);
    }

    one::IEntityProvider* GetEntityProvider() override { return &provider_; }

    std::vector<std::string> GetSubscribedTopics() const override
    {
        return { "planner.plan.*", "core.app.started" };
    }

    void OnEvent(const one::Event& e) override
    {
        if (!core_ || !service_)
            return;
        if (e.topic.rfind("planner.plan.", 0) == 0) {
            core_->Ui().RefreshNav();   // tên/số kế hoạch trên cây điều hướng thay đổi
            return;
        }
        if (e.topic == "core.app.started")
            NotifyOverdueOncePerDay();
    }

private:
    void NotifyOverdueOncePerDay()
    {
        auto& s = core_->Settings();
        if (!s.GetBool("notify.overdueOnStart", true))
            return;
        const std::wstring today = one::Date::Today().ToIsoW();
        // Khóa "state.*" là trạng thái nội bộ: không xuất ra JSON.
        if (s.GetString("state.lastOverdueDay") == today)
            return;
        const int n = service_->CountOverdueActive();
        s.SetString("state.lastOverdueDay", today);
        if (n > 0) {
            core_->Notifier().Notify(L"Kế hoạch", std::to_wstring(n) + L" mục đã quá hạn — mở Kế hoạch để xem.",
                                     one::NotifyLevel::Warning, one::OpenTarget{ kModuleId, {} });
        }
    }

    one::ICoreServices*             core_ = nullptr;
    std::unique_ptr<PlannerService> service_;
    PlannerService*                 svcRaw_ = nullptr;
    PlannerEntityProvider           provider_;
    mutable std::map<int, HICON>    icons_;
};

} // namespace planner

ONE_REGISTER_MODULE(planner::PlannerModule)
