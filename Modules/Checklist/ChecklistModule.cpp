// Module Checklist: việc lặp lại theo ngày, tích để đánh dấu xong, nhắc buổi sáng + cảnh báo buổi tối.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include "Modules/Checklist/ChecklistRes.h"
#include "Modules/Checklist/ChecklistMigrations.h"
#include "Modules/Checklist/Service/ChecklistService.h"
#include "Modules/Checklist/Json/ChecklistJson.h"
#include "Modules/Checklist/Views/ChecklistView.h"
#include "Modules/Checklist/Views/ChecklistDialogs.h"

namespace checklist {

namespace {

// Widget "Checklist hôm nay": việc chưa xong trước, kèm giờ hạn; việc quá giờ tô đỏ.
class TodayWidget final : public one::IDashboardWidget {
public:
    explicit TodayWidget(ChecklistService*& svc) : svc_(svc) {}
    std::wstring    Id() const override { return L"today"; }
    std::wstring    Title() const override { return L"Checklist hôm nay"; }
    one::WidgetSize Size() const override { return one::WidgetSize::Wide; }
    std::vector<std::string> RefreshTopics() const override { return { "checklist.*", "core.day.changed" }; }

    one::WidgetContent Build() override
    {
        one::ShortList list;
        list.emptyText = L"Hôm nay không có việc nào. Mở Checklist để thêm việc hằng ngày.";
        if (!svc_)
            return list;
        SYSTEMTIME st;
        ::GetLocalTime(&st);
        const int now = st.wHour * 60 + st.wMinute;
        std::vector<one::ListRow> todo, done;
        int total = 0;
        for (const auto& e : svc_->Day(Date::Today())) {
            if (!e.scheduled)
                continue;
            ++total;
            one::ListRow r;
            r.key = L"open";
            if (e.checked) {
                r.text = L"✓ " + e.item.title;
                r.detail = L"đã xong";
                r.marker = RGB(24, 128, 56);
                done.push_back(std::move(r));
            } else {
                r.text = e.item.title;
                r.marker = RGB(18, 133, 120);
                if (e.item.dueMinute) {
                    r.detail = L"hạn " + FormatHm(*e.item.dueMinute);
                    r.warn = *e.item.dueMinute < now;
                    if (r.warn)
                        r.detail += L" · quá giờ";
                } else {
                    r.detail = L"chưa xong";
                }
                todo.push_back(std::move(r));
            }
        }
        if (total > 0) {
            one::ListRow head;
            head.text = L"Đã xong " + std::to_wstring(done.size()) + L"/" + std::to_wstring(total) + L" việc";
            head.detail = done.size() == static_cast<size_t>(total) ? L"tuyệt vời!" : L"";
            head.marker = RGB(32, 33, 36);
            head.key = L"open";
            list.rows.push_back(std::move(head));
        }
        for (auto& r : todo)
            list.rows.push_back(std::move(r));
        for (auto& r : done)
            list.rows.push_back(std::move(r));
        return list;
    }

    void OnClick(const std::wstring&) override
    {
        if (svc_)
            svc_->Core().Ui().OpenView(kModuleId, {});
    }

private:
    ChecklistService*& svc_;
};

} // namespace

class ChecklistModule final : public one::IModule {
public:
    ~ChecklistModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Checklist"; }
    int GetDefaultOrder() const override { return 5; }
    int GetResourceBase() const override { return 6000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_CHECKLIST, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override { return Migrations(); }

    void Initialize(one::ICoreServices* core) override
    {
        core_ = core;
        service_ = std::make_unique<ChecklistService>(*core);
        svcRaw_ = service_.get();
        service_->SyncReminders();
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
            throw one::Error(L"Module Checklist chưa sẵn sàng");
        auto view = std::make_unique<CChecklistView>(*service_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Checklist");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<TodayWidget>(svcRaw_));
        return w;
    }

    std::unique_ptr<CPropertyPage> GetSettingsPage() override
    {
        return service_ ? std::make_unique<CChecklistSettingsPage>(*service_) : nullptr;
    }

    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!service_)
            throw one::Error(L"Module Checklist chưa sẵn sàng");
        ImportChecklistJson(*service_, data, options, report);
    }

    one::Json ExportJson(const one::ExportOptions& options) override
    {
        if (!service_)
            throw one::Error(L"Module Checklist chưa sẵn sàng");
        return ExportChecklistJson(*service_, options);
    }

    std::vector<std::string> GetSubscribedTopics() const override { return { "core.day.changed" }; }
    void OnEvent(const one::Event& e) override
    {
        // Việc "một lần" đã qua ngày không cần nhắc nữa -> đồng bộ lại mỗi ngày.
        if (service_ && e.topic == "core.day.changed")
            service_->SyncReminders();
    }

    // Nội dung nhắc tính lúc bắn: sáng = việc hôm nay; tối = việc còn dở (xong hết thì không báo).
    bool OnReminderDue(const one::ReminderInfo& reminder, std::wstring& message) override
    {
        if (!service_)
            return false;
        std::wstring title, text;
        if (!service_->BuildReminder(reminder.refKey, reminder.fireDate, title, text))
            return false;
        message = title + L"\n" + text;
        return true;
    }

private:
    one::ICoreServices*                core_ = nullptr;
    std::unique_ptr<ChecklistService>  service_;
    ChecklistService*                  svcRaw_ = nullptr;
    mutable std::map<int, HICON>       icons_;
};

} // namespace checklist

ONE_REGISTER_MODULE(checklist::ChecklistModule)
