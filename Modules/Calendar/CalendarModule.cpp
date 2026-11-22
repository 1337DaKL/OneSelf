// Module Lịch: ngày đặc biệt (dương/âm lịch), nhắc trước khi tới ngày.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Color.h"
#include "Core/Sdk/Errors.h"
#include "Modules/Calendar/CalendarRes.h"
#include "Modules/Calendar/CalendarService.h"
#include "Modules/Calendar/CalendarView.h"

namespace calendar {

namespace {
class UpcomingWidget final : public one::IDashboardWidget {
public:
    explicit UpcomingWidget(CalendarService*& s) : s_(s) {}
    std::wstring Id() const override { return L"upcoming"; }
    std::wstring Title() const override { return L"Ngày đặc biệt sắp tới"; }
    std::vector<std::string> RefreshTopics() const override { return { "calendar.*", "core.day.changed" }; }
    one::WidgetContent Build() override
    {
        one::ShortList l;
        l.emptyText = L"Chưa có ngày đặc biệt nào trong 60 ngày tới.";
        if (!s_)
            return l;
        const Date today = Date::Today();
        for (const auto& o : s_->Between(today, today.AddDays(60))) {
            one::ListRow r;
            r.text = o.ev.title;
            const int64_t left = o.date.ToSerial() - today.ToSerial();
            r.detail = o.date.ToDisplay() + (left == 0 ? L" · hôm nay" : L" · còn " + std::to_wstring(left) + L" ngày");
            r.marker = one::RgbIntToColorRef(o.ev.color);
            r.warn = left <= 1;
            r.key = L"open";
            l.rows.push_back(std::move(r));
        }
        return l;
    }
    void OnClick(const std::wstring&) override
    {
        if (s_)
            s_->Core().Ui().OpenView(kModuleId, {});
    }

private:
    CalendarService*& s_;
};
} // namespace

class CalendarModule final : public one::IModule {
public:
    ~CalendarModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }
    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Lịch"; }
    int GetDefaultOrder() const override { return 7; }
    int GetResourceBase() const override { return 9000; }
    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_CALENDAR, cx);
        icons_[cx] = icon;
        return icon;
    }
    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Ngày đặc biệt", R"SQL(
                CREATE TABLE cal_events (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    title TEXT NOT NULL, category TEXT, note TEXT,
                    kind TEXT NOT NULL DEFAULT 'yearly' CHECK (kind IN ('once','yearly','lunar')),
                    event_date TEXT, lunar_day INTEGER NOT NULL DEFAULT 0, lunar_month INTEGER NOT NULL DEFAULT 0,
                    remind_days INTEGER NOT NULL DEFAULT 3, color INTEGER NOT NULL DEFAULT 14274597,
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL);
            )SQL", nullptr },
        };
    }
    void Initialize(one::ICoreServices* core) override
    {
        svc_ = std::make_unique<CalendarService>(*core);
        raw_ = svc_.get();
        svc_->SyncReminders();
    }
    void Shutdown() override
    {
        raw_ = nullptr;
        svc_.reset();
    }
    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest&) override
    {
        if (!svc_)
            throw one::Error(L"Module Lịch chưa sẵn sàng");
        auto v = std::make_unique<CCalendarView>(*svc_);
        if (!v->CreateView(parent))
            throw one::Error(L"Không tạo được màn hình Lịch");
        return v;
    }
    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<UpcomingWidget>(raw_));
        return w;
    }
    void ImportJson(const one::Json& d, const one::ImportOptions& o, one::ImportReport& r) override
    {
        if (!svc_)
            throw one::Error(L"Module Lịch chưa sẵn sàng");
        svc_->ImportJson(d, o, r);
    }
    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!svc_)
            throw one::Error(L"Module Lịch chưa sẵn sàng");
        return svc_->ExportJson();
    }
    std::vector<std::string> GetSubscribedTopics() const override { return { "core.day.changed" }; }
    void OnEvent(const one::Event& e) override
    {
        if (svc_ && e.topic == "core.day.changed")
            svc_->SyncReminders();   // sự kiện hằng năm: chuyển sang lần kế tiếp
    }

private:
    std::unique_ptr<CalendarService> svc_;
    CalendarService*                 raw_ = nullptr;
    mutable std::map<int, HICON>     icons_;
};

} // namespace calendar

ONE_REGISTER_MODULE(calendar::CalendarModule)
