// Module Tập trung: theo dõi ứng dụng/trang web đang dùng, nhắc khi lướt mạng xã hội quá hạn mức.
// Toàn bộ module nằm trong thư mục này; lõi chỉ biết nó qua IModule + dòng ONE_REGISTER_MODULE cuối file.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include "Modules/Focus/FocusRes.h"
#include "Modules/Focus/FocusRepository.h"
#include "Modules/Focus/FocusTracker.h"
#include "Modules/Focus/FocusView.h"

namespace focus {

namespace {

std::wstring Minutes(int seconds)
{
    const int m = seconds / 60;
    if (m < 60)
        return std::to_wstring(m) + L"p";
    wchar_t b[32];
    swprintf_s(b, L"%dh%02dp", m / 60, m % 60);
    return b;
}

// Widget "Mạng xã hội hôm nay": đã dùng bao nhiêu so với hạn mức.
class SocialWidget final : public one::IDashboardWidget {
public:
    SocialWidget(FocusRepository*& repo, FocusTracker*& tracker) : repo_(repo), tracker_(tracker) {}
    std::wstring Id() const override { return L"social-today"; }
    std::wstring Title() const override { return L"Mạng xã hội hôm nay"; }
    std::vector<std::string> RefreshTopics() const override { return { "focus.*" }; }

    one::WidgetContent Build() override
    {
        one::StatCard c;
        c.caption = L"Mạng xã hội hôm nay";
        c.accent = RGB(94, 160, 150);
        if (!repo_) {
            c.value = L"—";
            return c;
        }
        const Settings cfg = repo_->Load();
        const int used = tracker_ ? tracker_->SocialSecondsToday() : repo_->SocialSeconds(one::Date::Today());
        const int limit = cfg.limitMinutes * 60;
        c.value = Minutes(used) + L" / " + Minutes(limit);
        c.progress = limit > 0 ? (std::min)(1.0, static_cast<double>(used) / limit) : 0.0;
        if (!cfg.enabled) {
            c.delta = L"Đang tắt theo dõi";
        } else if (used >= limit) {
            c.accent = RGB(217, 48, 37);
            c.delta = L"Đã quá hạn mức — quay lại việc chính!";
        } else {
            c.delta = L"Còn " + Minutes(limit - used);
        }
        return c;
    }

private:
    FocusRepository*& repo_;
    FocusTracker*&    tracker_;
};

} // namespace

class FocusModule final : public one::IModule {
public:
    ~FocusModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Tập trung"; }
    int GetDefaultOrder() const override { return 42; }
    int GetResourceBase() const override { return 13000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_FOCUS, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Bảng thống kê thời gian dùng ứng dụng / trang web theo ngày", R"SQL(
                CREATE TABLE focus_usage (
                    day TEXT NOT NULL,
                    kind TEXT NOT NULL CHECK (kind IN ('app','site')),
                    name TEXT NOT NULL,
                    seconds INTEGER NOT NULL CHECK (seconds >= 0),
                    social INTEGER NOT NULL DEFAULT 0,
                    PRIMARY KEY (day, kind, name)
                );
                CREATE INDEX ix_focus_usage_day ON focus_usage(day);
            )SQL", nullptr },
        };
    }

    void Initialize(one::ICoreServices* core) override
    {
        repo_ = std::make_unique<FocusRepository>(*core);
        repoRaw_ = repo_.get();
        tracker_ = std::make_unique<FocusTracker>(*repo_);
        trackerRaw_ = tracker_.get();
        if (!tracker_->Start())
            core->Log().Warn(L"Không khởi động được bộ theo dõi dùng máy");
    }

    void Shutdown() override
    {
        trackerRaw_ = nullptr;
        if (tracker_)
            tracker_->Stop();
        tracker_.reset();
        repoRaw_ = nullptr;
        repo_.reset();
    }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest& request) override
    {
        if (!repo_ || !tracker_)
            throw one::Error(L"Module Tập trung chưa sẵn sàng");
        auto view = std::make_unique<CFocusView>(*repo_, *tracker_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Tập trung");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<SocialWidget>(repoRaw_, trackerRaw_));
        return w;
    }

    // data = { "usage": [ { "date", "kind": "app"|"site", "name", "seconds", "social"? } ] }
    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!repo_)
            throw one::Error(L"Module Tập trung chưa sẵn sàng");
        one::JsonReader r(report);
        if (!data.is_object()) {
            r.Fail("data", L"phải là object");
            return;
        }
        r.CheckKeys(data, "data", { "usage" });
        if (options.mode == one::ImportMode::Replace) {
            report.removed += static_cast<int>(one::QueryInt(repo_->Core().Db(), "SELECT COUNT(*) FROM focus_usage"));
            repo_->ClearAll();
        }
        if (const one::Json* arr = r.Array(data, "usage", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.usage[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "date", "kind", "name", "seconds", "social" });
                const int before = r.Errors();
                auto day = r.DateIso(o, "date", p, true);
                auto kind = r.Str(o, "kind", p, true);
                auto name = r.Str(o, "name", p, true);
                auto secs = r.Int(o, "seconds", p, 0, 24 * 3600, true);
                const bool social = r.Bool(o, "social", p).value_or(false);
                if (!day || !kind || !name || !secs || r.Errors() != before)
                    continue;
                if (*kind != L"app" && *kind != L"site") {
                    r.Fail(p + ".kind", L"phải là \"app\" hoặc \"site\"");
                    continue;
                }
                // Nhập là đặt lại giá trị của (ngày, loại, tên) chứ không cộng dồn.
                auto del = repo_->Core().Db().Prepare("DELETE FROM focus_usage WHERE day = ?1 AND kind = ?2 AND name = ?3");
                del->Bind(1, day->ToIsoW()).Bind(2, *kind).Bind(3, *name);
                del->Step();
                repo_->AddUsage(day->ToIsoW(), *kind == L"site" ? Kind::Site : Kind::App, *name, static_cast<int>(*secs), social);
                ++report.added;
            }
        }
        if (!r.Errors()) {
            repo_->Core().History().Record(L"catalog", L"focus", one::ChangeAction::Import, L"Tập trung", L"", L"nhập từ JSON");
            repo_->Publish("focus.updated");
        }
    }

    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!repo_)
            throw one::Error(L"Module Tập trung chưa sẵn sàng");
        if (tracker_)
            tracker_->Flush();
        one::Json usage = one::Json::array();
        auto st = repo_->Core().Db().Prepare("SELECT day, kind, name, seconds, social FROM focus_usage ORDER BY day, kind, name");
        while (st->Step()) {
            one::Json o{ { "date", one::ToUtf8(st->GetText(0)) },
                         { "kind", one::ToUtf8(st->GetText(1)) },
                         { "name", one::ToUtf8(st->GetText(2)) },
                         { "seconds", st->GetInt(3) } };
            if (st->GetBool(4))
                o["social"] = true;
            usage.push_back(std::move(o));
        }
        return one::Json{ { "usage", std::move(usage) } };
    }

private:
    std::unique_ptr<FocusRepository> repo_;
    std::unique_ptr<FocusTracker>    tracker_;
    FocusRepository*                 repoRaw_ = nullptr;
    FocusTracker*                    trackerRaw_ = nullptr;
    mutable std::map<int, HICON>     icons_;
};

} // namespace focus

ONE_REGISTER_MODULE(focus::FocusModule)   // ← dòng đăng ký duy nhất
