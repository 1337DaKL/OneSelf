// Module Ăn uống: thực đơn 3 bữa theo ngân sách, món ăn gợi ý an toàn cho người có một thận.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Modules/Meals/MealsRes.h"
#include "Modules/Meals/MealsService.h"
#include "Modules/Meals/MealsView.h"

namespace meals {

namespace {
class TodayMealsWidget final : public one::IDashboardWidget {
public:
    explicit TodayMealsWidget(MealsService*& s) : s_(s) {}
    std::wstring Id() const override { return L"today"; }
    std::wstring Title() const override { return L"Thực đơn hôm nay"; }
    std::vector<std::string> RefreshTopics() const override { return { "meals.*", "core.day.changed" }; }
    one::WidgetContent Build() override
    {
        one::ShortList l;
        l.emptyText = L"Chưa có thực đơn hôm nay. Mở \"Ăn uống\" > Sinh thực đơn.";
        if (!s_)
            return l;
        const Date today = Date::Today();
        for (const auto& m : s_->Plan(today, today)) {
            one::ListRow r;
            r.text = std::wstring(SlotName(m.slot)) + L": " + m.dishName;
            r.detail = m.eaten ? L"đã ăn ✓" : one::FormatMoneyShort(m.cost);
            r.marker = m.eaten ? RGB(24, 128, 56) : RGB(227, 116, 0);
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
    MealsService*& s_;
};
} // namespace

class MealsModule final : public one::IModule {
public:
    ~MealsModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }
    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Ăn uống"; }
    int GetDefaultOrder() const override { return 25; }
    int GetResourceBase() const override { return 8000; }
    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_MEALS, cx);
        icons_[cx] = icon;
        return icon;
    }
    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Món ăn + thực đơn theo ngày", R"SQL(
                CREATE TABLE meals_dishes (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    name TEXT NOT NULL, note TEXT,
                    for_breakfast INTEGER NOT NULL DEFAULT 0, for_lunch INTEGER NOT NULL DEFAULT 1,
                    for_dinner INTEGER NOT NULL DEFAULT 1,
                    est_cost INTEGER NOT NULL DEFAULT 30000,
                    active INTEGER NOT NULL DEFAULT 1, sort_order INTEGER NOT NULL DEFAULT 0);
                CREATE TABLE meals_plan (
                    id INTEGER PRIMARY KEY,
                    plan_date TEXT NOT NULL, slot INTEGER NOT NULL CHECK (slot BETWEEN 0 AND 2),
                    dish_id INTEGER NOT NULL REFERENCES meals_dishes(id) ON DELETE CASCADE,
                    cost INTEGER NOT NULL DEFAULT 0, eaten INTEGER NOT NULL DEFAULT 0,
                    UNIQUE (plan_date, slot));
            )SQL", nullptr },
        };
    }
    void Initialize(one::ICoreServices* core) override
    {
        svc_ = std::make_unique<MealsService>(*core);
        raw_ = svc_.get();
    }
    void Shutdown() override
    {
        raw_ = nullptr;
        svc_.reset();
    }
    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest&) override
    {
        if (!svc_)
            throw one::Error(L"Module Ăn uống chưa sẵn sàng");
        auto v = std::make_unique<CMealsView>(*svc_);
        if (!v->CreateView(parent))
            throw one::Error(L"Không tạo được màn hình Ăn uống");
        return v;
    }
    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<TodayMealsWidget>(raw_));
        return w;
    }
    void ImportJson(const one::Json& data, const one::ImportOptions& o, one::ImportReport& r) override
    {
        if (!svc_)
            throw one::Error(L"Module Ăn uống chưa sẵn sàng");
        svc_->ImportJson(data, o, r);
    }
    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!svc_)
            throw one::Error(L"Module Ăn uống chưa sẵn sàng");
        return svc_->ExportJson();
    }

private:
    std::unique_ptr<MealsService> svc_;
    MealsService*                 raw_ = nullptr;
    mutable std::map<int, HICON>  icons_;
};

} // namespace meals

ONE_REGISTER_MODULE(meals::MealsModule)
