// Module Ghi chú — ví dụ "thêm module không sửa lõi" (docs/ARCHITECTURE.md mục 10).
// Toàn bộ module nằm trong thư mục này; lõi chỉ biết nó qua IModule + dòng ONE_REGISTER_MODULE cuối file.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Color.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include "Modules/Notes/NotesRes.h"
#include "Modules/Notes/NotesRepository.h"
#include "Modules/Notes/NotesView.h"
#include <set>

namespace notes {

namespace {

// Widget "Ghi chú ghim".
class PinnedWidget final : public one::IDashboardWidget {
public:
    explicit PinnedWidget(NotesRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"pinned"; }
    std::wstring Title() const override { return L"Ghi chú ghim"; }
    std::vector<std::string> RefreshTopics() const override { return { "notes.*" }; }

    one::WidgetContent Build() override
    {
        one::ShortList list;
        list.emptyText = L"Chưa ghim ghi chú nào. Mở Ghi chú và chọn \"Ghim lên Tổng quan\".";
        if (!repo_)
            return list;
        for (const auto& n : repo_->List()) {
            if (!n.pinned)
                continue;
            one::ListRow r;
            r.text = n.title;
            std::wstring first = n.body.substr(0, n.body.find_first_of(L"\r\n"));
            r.detail = first.size() > 40 ? first.substr(0, 40) + L"…" : first;
            // Màu nền ghi chú là màu pastel -> làm đậm để chấm đánh dấu dễ thấy.
            if (n.color) {
                const COLORREF c = one::RgbIntToColorRef(*n.color);
                r.marker = RGB(GetRValue(c) * 3 / 5, GetGValue(c) * 3 / 5, GetBValue(c) * 3 / 5);
            } else {
                r.marker = RGB(242, 153, 0);
            }
            r.key = n.uid;
            list.rows.push_back(std::move(r));
        }
        return list;
    }

    void OnClick(const std::wstring& key) override
    {
        if (!repo_)
            return;
        one::ViewRequest req;
        req.args = one::Json{ { "select", one::ToUtf8(key) } };
        repo_->Core().Ui().OpenView(kModuleId, req);
    }

private:
    NotesRepository*& repo_;
};

} // namespace

class NotesModule final : public one::IModule {
public:
    ~NotesModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Ghi chú"; }
    int GetDefaultOrder() const override { return 50; }
    int GetResourceBase() const override { return 5000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_NOTES, cx);
        icons_[cx] = icon;
        return icon;
    }

    // Chỉ thêm migration mới; v2 minh họa nâng cấp schema khi dữ liệu v1 đã có.
    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Tạo bảng ghi chú", R"SQL(
                CREATE TABLE notes_notes (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    title TEXT NOT NULL, body TEXT NOT NULL DEFAULT '',
                    pinned INTEGER NOT NULL DEFAULT 0,
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL);
            )SQL", nullptr },
            { 2, L"Thêm màu cho ghi chú", "ALTER TABLE notes_notes ADD COLUMN color INTEGER;", nullptr },
        };
    }

    void Initialize(one::ICoreServices* core) override
    {
        repo_ = std::make_unique<NotesRepository>(*core);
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
            throw one::Error(L"Module Ghi chú chưa sẵn sàng");
        auto view = std::make_unique<CNotesView>(*repo_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Ghi chú");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<PinnedWidget>(repoRaw_));
        return w;
    }

    // data = { "notes": [ { "id", "title", "body"?, "pinned"?, "color"?: "#RRGGBB", "created"?, "updated"? } ] }
    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!repo_)
            throw one::Error(L"Module Ghi chú chưa sẵn sàng");
        one::JsonReader r(report);
        if (!data.is_object()) {
            r.Fail("data", L"phải là object");
            return;
        }
        r.CheckKeys(data, "data", { "notes" });
        if (options.mode == one::ImportMode::Replace) {
            report.removed += static_cast<int>(one::QueryInt(repo_->Core().Db(), "SELECT COUNT(*) FROM notes_notes"));
            repo_->ClearAll();
        }
        std::set<std::wstring> seen;
        if (const one::Json* arr = r.Array(data, "notes", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.notes[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "id", "title", "body", "pinned", "color", "created", "updated" });
                const int before = r.Errors();
                Note n;
                auto id = r.Str(o, "id", p, true);
                n.title = r.Str(o, "title", p, true).value_or(L"");
                n.body = r.Str(o, "body", p).value_or(L"");
                n.pinned = r.Bool(o, "pinned", p).value_or(false);
                n.color = r.Color(o, "color", p);
                n.createdAt = r.Str(o, "created", p).value_or(L"");
                n.updatedAt = r.Str(o, "updated", p).value_or(L"");
                if (!id || r.Errors() != before)
                    continue;
                if (!seen.insert(*id).second) {
                    r.Fail(p + ".id", L"trùng id \"" + *id + L"\"");
                    continue;
                }
                n.uid = *id;
                bool created = false;
                repo_->Upsert(n, created);
                created ? ++report.added : ++report.updated;
            }
        }
        if (!r.Errors()) {
            repo_->Core().History().Record(L"catalog", L"notes", one::ChangeAction::Import, L"Ghi chú", L"",
                                           L"nhập từ JSON");
            repo_->Core().Events().Publish({ "notes.imported", L"", one::Json::object() });
        }
    }

    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!repo_)
            throw one::Error(L"Module Ghi chú chưa sẵn sàng");
        one::Json arr = one::Json::array();
        for (const auto& n : repo_->List()) {
            one::Json o{ { "id", one::ToUtf8(n.uid) }, { "title", one::ToUtf8(n.title) } };
            if (!n.body.empty())
                o["body"] = one::ToUtf8(n.body);
            if (n.pinned)
                o["pinned"] = true;
            if (n.color)
                o["color"] = one::ToUtf8(one::HexColor(*n.color));
            o["created"] = one::ToUtf8(n.createdAt);
            o["updated"] = one::ToUtf8(n.updatedAt);
            arr.push_back(std::move(o));
        }
        return one::Json{ { "notes", std::move(arr) } };
    }

private:
    std::unique_ptr<NotesRepository> repo_;
    NotesRepository*                 repoRaw_ = nullptr;
    mutable std::map<int, HICON>     icons_;
};

} // namespace notes

ONE_REGISTER_MODULE(notes::NotesModule)   // ← dòng đăng ký duy nhất
