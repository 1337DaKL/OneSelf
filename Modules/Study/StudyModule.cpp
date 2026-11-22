// Module Học tập: môn học, nhật ký học, chuỗi ngày, kỳ thi + điểm + biểu đồ, nhắc học hằng ngày.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include "Modules/Study/StudyRes.h"
#include "Modules/Study/StudyMigrations.h"
#include "Modules/Study/Service/StudyService.h"
#include "Modules/Study/Json/StudyJson.h"
#include "Modules/Study/Views/StudyView.h"
#include "Modules/Study/Views/StudyTimer.h"
#include "Modules/Study/Views/StudyDialogs.h"

namespace study {

namespace {

// "study:exam:<uid>" — module Kế hoạch liên kết mục tiêu điểm tới kỳ thi.
class StudyEntityProvider final : public one::IEntityProvider {
public:
    explicit StudyEntityProvider(StudyService*& svc) : svc_(svc) {}

    std::optional<one::EntityInfo> Describe(std::wstring_view type, std::wstring_view uid) override
    {
        if (!svc_ || type != L"exam")
            return std::nullopt;
        auto e = svc_->FindExamByUid(std::wstring(uid));
        if (!e)
            return std::nullopt;
        one::EntityInfo info;
        info.title = e->name;
        info.subtitle = e->target ? L"mục tiêu " + FormatScore(*e->target) : L"chưa đặt mục tiêu";
        std::optional<double> latest, bestOfficial;
        for (const auto& a : svc_->Attempts(e->id)) {
            if (auto t = ComputeTotal(*e, a)) {
                latest = t;
                if (a.kind == AttemptKind::Official)
                    bestOfficial = bestOfficial ? (std::max)(*bestOfficial, *t) : *t;
            }
        }
        info.statusText = latest ? L"gần nhất " + FormatScore(*latest) : L"chưa có điểm";
        info.done = e->target && bestOfficial && *bestOfficial >= *e->target;
        info.archived = e->archived;
        return info;
    }

    std::optional<std::wstring> PickEntity(CWnd*, std::wstring_view) override { return std::nullopt; }

    void Open(std::wstring_view type, std::wstring_view uid) override
    {
        if (!svc_ || type != L"exam")
            return;
        one::ViewRequest req;
        req.args = one::Json{ { "page", "exams" }, { "select", one::ToUtf8(uid) } };
        svc_->Core().Ui().OpenView(kModuleId, req);
    }

private:
    StudyService*& svc_;
};

} // namespace

namespace {

// Widget "Chuỗi ngày học".
class StreakWidget final : public one::IDashboardWidget {
public:
    explicit StreakWidget(StudyService*& svc) : svc_(svc) {}
    std::wstring Id() const override { return L"streak"; }
    std::wstring Title() const override { return L"Chuỗi ngày học"; }
    std::vector<std::string> RefreshTopics() const override { return { "study.*" }; }

    one::WidgetContent Build() override
    {
        one::StatCard card;
        card.accent = RGB(227, 116, 0);
        if (!svc_)
            return card;
        const StreakInfo s = svc_->Streak();
        card.value = std::to_wstring(s.current) + L" ngày";
        card.caption = s.studiedToday ? L"Hôm nay đã học " + FormatDuration(s.todaySeconds)
                                      : std::wstring(L"Hôm nay chưa ghi buổi học nào");
        card.delta = L"Dài nhất: " + std::to_wstring(s.best) + L" ngày";
        if (!s.studiedToday)
            card.accent = RGB(197, 34, 31);
        return card;
    }

private:
    StudyService*& svc_;
};

// Widget "Thời gian học 14 ngày": biểu đồ cột nhỏ.
class MinutesWidget final : public one::IDashboardWidget {
public:
    explicit MinutesWidget(StudyService*& svc) : svc_(svc) {}
    std::wstring    Id() const override { return L"minutes"; }
    std::wstring    Title() const override { return L"Thời gian học 14 ngày qua"; }
    one::WidgetSize Size() const override { return one::WidgetSize::Wide; }
    std::vector<std::string> RefreshTopics() const override { return { "study.*" }; }

    one::WidgetContent Build() override
    {
        one::MiniChart chart;
        chart.model.xAxis = one::AxisKind::Date;
        chart.model.yFormat = one::ValueFmt::Seconds;
        chart.model.yMin = 0;
        if (!svc_)
            return chart;
        const Date today = Date::Today();
        const Date from = today.AddDays(-13);
        const auto byDay = svc_->SecondsByDay(from, today);
        one::ChartSeries s;
        s.name = L"Thời gian học";
        s.kind = one::SeriesKind::Bar;
        s.color = RGB(227, 116, 0);
        for (int i = 0; i < 14; ++i) {
            const int64_t serial = from.AddDays(i).ToSerial();
            auto f = byDay.find(serial);
            s.points.push_back({ static_cast<double>(serial), f != byDay.end() ? static_cast<double>(f->second) : 0.0,
                                 {}, false });
        }
        chart.model.series.push_back(std::move(s));
        return chart;
    }

private:
    StudyService*& svc_;
};

} // namespace

class StudyModule final : public one::IModule {
public:
    StudyModule() : provider_(svcRaw_) {}
    ~StudyModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Học tập"; }
    int GetDefaultOrder() const override { return 30; }
    int GetResourceBase() const override { return 4000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_STUDY, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override { return Migrations(); }

    void Initialize(one::ICoreServices* core) override
    {
        core_ = core;
        service_ = std::make_unique<StudyService>(*core);
        svcRaw_ = service_.get();
        service_->SyncReminder();
        timer_ = std::make_unique<StudyTimer>(*service_);
        timer_->RecoverNotifications();   // bật lại thông báo Windows nếu lần trước thoát đột ngột khi đang học
    }

    void Shutdown() override
    {
        timer_.reset();   // gỡ đồng hồ + bật lại thông báo trước khi hủy service
        svcRaw_ = nullptr;
        service_.reset();
        core_ = nullptr;
    }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest& request) override
    {
        if (!service_ || !timer_)
            throw one::Error(L"Module Học tập chưa sẵn sàng");
        auto view = std::make_unique<CStudyView>(*service_, *timer_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Học tập");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<StreakWidget>(svcRaw_));
        w.push_back(std::make_unique<MinutesWidget>(svcRaw_));
        return w;
    }

    std::unique_ptr<CPropertyPage> GetSettingsPage() override
    {
        return service_ ? std::make_unique<CStudySettingsPage>(*service_) : nullptr;
    }

    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!service_)
            throw one::Error(L"Module Học tập chưa sẵn sàng");
        ImportStudyJson(*service_, data, options, report);
    }

    one::Json ExportJson(const one::ExportOptions& options) override
    {
        if (!service_)
            throw one::Error(L"Module Học tập chưa sẵn sàng");
        return ExportStudyJson(*service_, options);
    }

    one::IEntityProvider* GetEntityProvider() override { return &provider_; }

    // Nhắc học: bỏ qua nếu hôm nay đã học đủ (theo cài đặt); kèm chuỗi ngày hiện tại.
    bool OnReminderDue(const one::ReminderInfo& reminder, std::wstring& message) override
    {
        if (!service_ || reminder.refKey != L"daily")
            return true;
        const StreakInfo s = service_->Streak();
        if (service_->SkipIfStudied() && s.studiedToday)
            return false;
        message = s.current > 0 ? L"Hôm nay chưa học. Chuỗi hiện tại " + std::to_wstring(s.current) +
                                      L" ngày — học một chút để giữ chuỗi nhé."
                                : L"Hôm nay chưa ghi buổi học nào.";
        return true;
    }

private:
    one::ICoreServices*           core_ = nullptr;
    std::unique_ptr<StudyService> service_;
    std::unique_ptr<StudyTimer>   timer_;
    StudyService*                 svcRaw_ = nullptr;
    StudyEntityProvider           provider_;
    mutable std::map<int, HICON>  icons_;
};

} // namespace study

ONE_REGISTER_MODULE(study::StudyModule)
