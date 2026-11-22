// Module Thư gửi chính mình: thư niêm phong mở vào ngày định trước, câu hỏi mỗi ngày, nhìn lại một năm.
// Toàn bộ module nằm trong thư mục này; lõi chỉ biết nó qua IModule + dòng ONE_REGISTER_MODULE cuối file.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include "Modules/Letters/LettersRes.h"
#include "Modules/Letters/LettersRepository.h"
#include "Modules/Letters/LettersView.h"
#include <set>

namespace letters {

namespace {

// Widget "Thư gửi chính mình": thư đã đến ngày mở (nổi bật) và các thư đang chờ.
class LettersWidget final : public one::IDashboardWidget {
public:
    explicit LettersWidget(LettersRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"letters"; }
    std::wstring Title() const override { return L"Thư gửi chính mình"; }
    std::vector<std::string> RefreshTopics() const override { return { "letters.*" }; }

    one::WidgetContent Build() override
    {
        one::ShortList list;
        list.emptyText = L"Chưa có thư nào. Viết một lá thư cho bạn của tương lai.";
        if (!repo_)
            return list;
        const one::Date today = one::Date::Today();
        for (const auto& l : repo_->ListLetters()) {
            const LetterState s = l.State(today);
            if (s != LetterState::Ready && s != LetterState::Sealed)
                continue;
            one::ListRow r;
            r.text = l.title;
            if (s == LetterState::Ready) {
                r.detail = L"đã đến ngày mở — bấm để mở";
                r.marker = RGB(52, 168, 83);
            } else {
                auto d = one::Date::Parse(l.openDate);
                r.detail = d ? L"mở ngày " + d->ToDisplay() + L" (còn " + std::to_wstring(d->ToSerial() - today.ToSerial()) + L" ngày)"
                             : L"";
                r.marker = RGB(232, 113, 60);
            }
            r.key = l.uid;
            list.rows.push_back(std::move(r));
            if (list.rows.size() >= 6)
                break;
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
    LettersRepository*& repo_;
};

} // namespace

class LettersModule final : public one::IModule {
public:
    ~LettersModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Thư gửi chính mình"; }
    int GetDefaultOrder() const override { return 40; }
    int GetResourceBase() const override { return 11000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_LETTERS, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Tạo bảng thư (và bảng câu trả lời cũ)", R"SQL(
                CREATE TABLE letters_letters (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    title TEXT NOT NULL, body TEXT NOT NULL DEFAULT '',
                    open_date TEXT NOT NULL DEFAULT '',
                    sealed INTEGER NOT NULL DEFAULT 0,
                    opened_at TEXT NOT NULL DEFAULT '',
                    reflection TEXT NOT NULL DEFAULT '',
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL);
                -- letters_answers: bảng cũ, nay do module Câu hỏi mỗi ngày (dailyq_answers) thay thế; không còn dùng.
                CREATE TABLE letters_answers (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    day TEXT NOT NULL UNIQUE,
                    question TEXT NOT NULL, answer TEXT NOT NULL DEFAULT '',
                    starred INTEGER NOT NULL DEFAULT 0,
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL);
            )SQL", nullptr },
        };
    }

    void Initialize(one::ICoreServices* core) override
    {
        repo_ = std::make_unique<LettersRepository>(*core);
        repoRaw_ = repo_.get();
        try {
            repo_->SyncReminders();
        } catch (...) {
        }
    }

    void Shutdown() override
    {
        repoRaw_ = nullptr;
        repo_.reset();
    }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest& request) override
    {
        if (!repo_)
            throw one::Error(L"Module Thư gửi chính mình chưa sẵn sàng");
        auto view = std::make_unique<CLettersView>(*repo_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Thư gửi chính mình");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<LettersWidget>(repoRaw_));
        return w;
    }

    // data = { "letters": [ { "id", "title", "body"?, "openDate"?, "sealed"?, "openedAt"?, "reflection"?, "created"? } ] }
    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!repo_)
            throw one::Error(L"Module Thư gửi chính mình chưa sẵn sàng");
        one::JsonReader r(report);
        if (!data.is_object()) {
            r.Fail("data", L"phải là object");
            return;
        }
        r.CheckKeys(data, "data", { "letters" });
        if (options.mode == one::ImportMode::Replace) {
            report.removed += static_cast<int>(one::QueryInt(repo_->Core().Db(), "SELECT COUNT(*) FROM letters_letters"));
            repo_->ClearAll();
        }
        std::set<std::wstring> seen;
        if (const one::Json* arr = r.Array(data, "letters", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.letters[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "id", "title", "body", "openDate", "sealed", "openedAt", "reflection", "created" });
                const int before = r.Errors();
                Letter l;
                auto id = r.Str(o, "id", p, true);
                l.title = r.Str(o, "title", p, true).value_or(L"");
                l.body = r.Str(o, "body", p).value_or(L"");
                if (auto d = r.DateIso(o, "openDate", p))
                    l.openDate = d->ToIsoW();
                l.sealed = r.Bool(o, "sealed", p).value_or(false);
                l.openedAt = r.Str(o, "openedAt", p).value_or(L"");
                l.reflection = r.Str(o, "reflection", p).value_or(L"");
                l.createdAt = r.Str(o, "created", p).value_or(L"");
                if (!id || r.Errors() != before)
                    continue;
                if (!seen.insert(*id).second) {
                    r.Fail(p + ".id", L"trùng id \"" + *id + L"\"");
                    continue;
                }
                if (!l.openedAt.empty())
                    l.sealed = true;
                l.uid = *id;
                bool created = false;
                repo_->UpsertLetter(l, created);
                created ? ++report.added : ++report.updated;
            }
        }
        if (!r.Errors()) {
            repo_->Core().History().Record(L"catalog", L"letters", one::ChangeAction::Import, L"Thư gửi chính mình", L"",
                                           L"nhập từ JSON");
            repo_->SyncReminders();
            repo_->Core().Events().Publish({ "letters.imported", L"", one::Json::object() });
        }
    }

    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!repo_)
            throw one::Error(L"Module Thư gửi chính mình chưa sẵn sàng");
        one::Json letters = one::Json::array();
        for (const auto& l : repo_->ListLetters()) {
            one::Json o{ { "id", one::ToUtf8(l.uid) }, { "title", one::ToUtf8(l.title) } };
            if (!l.body.empty())
                o["body"] = one::ToUtf8(l.body);
            if (!l.openDate.empty())
                o["openDate"] = one::ToUtf8(l.openDate);
            if (l.sealed)
                o["sealed"] = true;
            if (!l.openedAt.empty())
                o["openedAt"] = one::ToUtf8(l.openedAt);
            if (!l.reflection.empty())
                o["reflection"] = one::ToUtf8(l.reflection);
            o["created"] = one::ToUtf8(l.createdAt);
            letters.push_back(std::move(o));
        }
        return one::Json{ { "letters", std::move(letters) } };
    }

private:
    std::unique_ptr<LettersRepository> repo_;
    LettersRepository*                 repoRaw_ = nullptr;
    mutable std::map<int, HICON>       icons_;
};

} // namespace letters

ONE_REGISTER_MODULE(letters::LettersModule)   // ← dòng đăng ký duy nhất
