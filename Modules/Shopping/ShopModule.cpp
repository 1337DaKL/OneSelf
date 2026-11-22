// Module Mua sắm: ghi lại đồ cần mua, phân loại theo danh mục / ưu tiên / mức cần thiết.
// Toàn bộ module nằm trong thư mục này; lõi chỉ biết nó qua IModule + dòng ONE_REGISTER_MODULE cuối file.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include "Modules/Shopping/ShopRes.h"
#include "Modules/Shopping/ShopRepository.h"
#include "Modules/Shopping/ShopView.h"
#include <set>

namespace shopping {

namespace {

// Widget "Cần mua": số món chưa mua + tổng dự kiến.
class ShoppingWidget final : public one::IDashboardWidget {
public:
    explicit ShoppingWidget(ShopRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"todo"; }
    std::wstring Title() const override { return L"Cần mua"; }
    std::vector<std::string> RefreshTopics() const override { return { "shopping.*" }; }

    one::WidgetContent Build() override
    {
        one::StatCard c;
        c.caption = L"Cần mua";
        c.accent = RGB(236, 112, 60);
        if (!repo_) {
            c.value = L"—";
            return c;
        }
        const Summary s = repo_->Summarize();
        c.value = std::to_wstring(s.todoCount) + L" món";
        if (s.todoCount == 0) {
            c.delta = L"Danh sách trống";
        } else {
            c.delta = L"Dự kiến " + one::FormatMoney(s.todoTotal) + (s.wantCount ? L" · " + std::to_wstring(s.wantCount) + L" món chỉ là \"muốn\"" : L"");
        }
        return c;
    }

private:
    ShopRepository*& repo_;
};

} // namespace

class ShoppingModule final : public one::IModule {
public:
    ~ShoppingModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Mua sắm"; }
    int GetDefaultOrder() const override { return 22; }
    int GetResourceBase() const override { return 14000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_SHOPPING, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Danh mục và danh sách đồ cần mua", R"SQL(
                CREATE TABLE shop_categories (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    name TEXT NOT NULL,
                    auto_top INTEGER NOT NULL DEFAULT 0,
                    sort_order INTEGER NOT NULL
                );
                CREATE TABLE shop_items (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    name TEXT NOT NULL,
                    category_id INTEGER NOT NULL REFERENCES shop_categories(id),
                    qty TEXT NOT NULL DEFAULT '',
                    priority INTEGER NOT NULL DEFAULT 2 CHECK (priority BETWEEN 1 AND 3),
                    necessity TEXT NOT NULL DEFAULT 'should' CHECK (necessity IN ('need','should','want')),
                    est_price INTEGER CHECK (est_price IS NULL OR est_price >= 0),
                    note TEXT NOT NULL DEFAULT '',
                    bought INTEGER NOT NULL DEFAULT 0,
                    bought_at TEXT,
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL
                );
                CREATE INDEX ix_shop_items_bought ON shop_items(bought, category_id);
                INSERT INTO shop_categories(uid, name, auto_top, sort_order) VALUES
                    ('shop-cat-food',   'Thức ăn',                 1, 1),
                    ('shop-cat-home',   'Đồ dùng gia đình',        0, 2),
                    ('shop-cat-cloth',  'Quần áo, giày dép',       0, 3),
                    ('shop-cat-health', 'Sức khỏe, làm đẹp',       0, 4),
                    ('shop-cat-tech',   'Đồ điện tử',              0, 5),
                    ('shop-cat-study',  'Học tập, công việc',      0, 6),
                    ('shop-cat-other',  'Khác',                    0, 7);
            )SQL", nullptr },
        };
    }

    void Initialize(one::ICoreServices* core) override
    {
        repo_ = std::make_unique<ShopRepository>(*core);
        repoRaw_ = repo_.get();
    }

    void Shutdown() override
    {
        repoRaw_ = nullptr;
        repo_.reset();
    }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest& request) override
    {
        if (!repo_)
            throw one::Error(L"Module Mua sắm chưa sẵn sàng");
        auto view = std::make_unique<CShopView>(*repo_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Mua sắm");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<ShoppingWidget>(repoRaw_));
        return w;
    }

    // data = { "categories": [ { "name", "autoTop"? } ],
    //          "items": [ { "id", "name", "category", "qty"?, "priority"? (1..3), "necessity"? (need|should|want),
    //                       "price"?, "note"?, "bought"?, "boughtAt"? } ] }
    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!repo_)
            throw one::Error(L"Module Mua sắm chưa sẵn sàng");
        one::JsonReader r(report);
        if (!data.is_object()) {
            r.Fail("data", L"phải là object");
            return;
        }
        r.CheckKeys(data, "data", { "categories", "items" });
        auto& db = repo_->Core().Db();
        if (options.mode == one::ImportMode::Replace) {
            report.removed += static_cast<int>(one::QueryInt(db, "SELECT COUNT(*) FROM shop_items"));
            repo_->ClearAll();
        }
        if (const one::Json* arr = r.Array(data, "categories", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.categories[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "name", "autoTop" });
                auto name = r.Str(o, "name", p, true);
                const bool autoTop = r.Bool(o, "autoTop", p).value_or(false);
                if (!name || repo_->FindCategoryByName(*name))
                    continue;
                auto st = db.Prepare("INSERT INTO shop_categories(uid, name, auto_top, sort_order) "
                                     "VALUES(?1, ?2, ?3, (SELECT COALESCE(MAX(sort_order), 0) + 1 FROM shop_categories))");
                st->Bind(1, one::NewUid()).Bind(2, *name).BindBool(3, autoTop);
                st->Step();
            }
        }
        std::set<std::wstring> ids;
        if (const one::Json* arr = r.Array(data, "items", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.items[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "id", "name", "category", "qty", "priority", "necessity", "price", "note", "bought", "boughtAt" });
                const int before = r.Errors();
                Item it;
                auto id = r.Str(o, "id", p, true);
                auto name = r.Str(o, "name", p, true);
                auto cat = r.Str(o, "category", p, true);
                it.qty = r.Str(o, "qty", p).value_or(L"");
                it.note = r.Str(o, "note", p).value_or(L"");
                it.priority = static_cast<int>(r.Int(o, "priority", p, 1, 3).value_or(2));
                if (auto nec = r.Str(o, "necessity", p)) {
                    auto n = NecessityFromCode(one::ToUtf8(*nec));
                    if (!n)
                        r.Fail(p + ".necessity", L"phải là need, should hoặc want");
                    else
                        it.necessity = *n;
                }
                it.estPrice = r.Int(o, "price", p, 0, 100000000000LL);
                it.bought = r.Bool(o, "bought", p).value_or(false);
                if (auto d = r.DateIso(o, "boughtAt", p))
                    it.boughtAt = d->ToIsoW();
                if (!id || !name || !cat || r.Errors() != before)
                    continue;
                if (!ids.insert(*id).second) {
                    r.Fail(p + ".id", L"trùng id \"" + *id + L"\"");
                    continue;
                }
                auto c = repo_->FindCategoryByName(*cat);
                if (!c) {
                    r.Fail(p + ".category", L"chưa có danh mục \"" + *cat + L"\" (khai báo trong \"categories\")");
                    continue;
                }
                it.name = *name;
                it.categoryId = c->id;
                it.uid = *id;
                auto existing = repo_->FindByUid(it.uid);
                if (existing)
                    it.id = existing->item.id;
                try {
                    repo_->SaveItem(it);
                } catch (const std::exception& ex) {
                    r.Fail(p, one::WhatW(ex));
                    continue;
                }
                existing ? ++report.updated : ++report.added;
            }
        }
        if (!r.Errors()) {
            repo_->Core().History().Record(L"catalog", L"shopping", one::ChangeAction::Import, L"Mua sắm", L"", L"nhập từ JSON");
            repo_->Publish();
        }
    }

    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!repo_)
            throw one::Error(L"Module Mua sắm chưa sẵn sàng");
        one::Json cats = one::Json::array();
        for (const auto& c : repo_->Categories()) {
            one::Json o{ { "name", one::ToUtf8(c.name) } };
            if (c.autoTop)
                o["autoTop"] = true;
            cats.push_back(std::move(o));
        }
        one::Json items = one::Json::array();
        Filter f;
        f.status = Filter::Status::All;
        for (const auto& r : repo_->Items(f)) {
            const Item& it = r.item;
            one::Json o{ { "id", one::ToUtf8(it.uid) }, { "name", one::ToUtf8(it.name) }, { "category", one::ToUtf8(r.categoryName) },
                         { "priority", it.priority }, { "necessity", NecessityCode(it.necessity) } };
            if (!it.qty.empty())
                o["qty"] = one::ToUtf8(it.qty);
            if (it.estPrice)
                o["price"] = *it.estPrice;
            if (!it.note.empty())
                o["note"] = one::ToUtf8(it.note);
            if (it.bought) {
                o["bought"] = true;
                if (!it.boughtAt.empty())
                    o["boughtAt"] = one::ToUtf8(it.boughtAt);
            }
            items.push_back(std::move(o));
        }
        return one::Json{ { "categories", std::move(cats) }, { "items", std::move(items) } };
    }

private:
    std::unique_ptr<ShopRepository> repo_;
    ShopRepository*                 repoRaw_ = nullptr;
    mutable std::map<int, HICON>    icons_;
};

} // namespace shopping

ONE_REGISTER_MODULE(shopping::ShoppingModule)   // ← dòng đăng ký duy nhất
