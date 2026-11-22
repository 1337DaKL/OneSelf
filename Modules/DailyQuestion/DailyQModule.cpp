// Module Câu hỏi mỗi ngày: tách riêng khỏi module Thư gửi chính mình.
// Toàn bộ module nằm trong thư mục này; lõi chỉ biết nó qua IModule + dòng ONE_REGISTER_MODULE cuối file.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include "Modules/DailyQuestion/DailyQRes.h"
#include "Modules/DailyQuestion/DailyQRepository.h"
#include "Modules/DailyQuestion/DailyQView.h"
#include <set>

namespace dailyq {

namespace {

// Widget "Câu hỏi hôm nay": đã trả lời chưa + chuỗi ngày.
class QuestionWidget final : public one::IDashboardWidget {
public:
    explicit QuestionWidget(DailyQRepository*& repo) : repo_(repo) {}
    std::wstring Id() const override { return L"today"; }
    std::wstring Title() const override { return L"Câu hỏi hôm nay"; }
    std::vector<std::string> RefreshTopics() const override { return { "dailyq.*" }; }

    one::WidgetContent Build() override
    {
        one::StatCard c;
        c.accent = RGB(52, 120, 220);
        c.caption = L"Câu hỏi hôm nay";
        if (!repo_) {
            c.value = L"—";
            return c;
        }
        const bool done = repo_->AnsweredToday();
        const int streak = repo_->Streak();
        c.value = done ? L"Đã trả lời ✓" : L"Chưa trả lời";
        c.delta = streak > 0 ? L"Chuỗi " + std::to_wstring(streak) + L" ngày" : L"Bắt đầu chuỗi hôm nay";
        c.progress = done ? 1.0 : 0.0;
        return c;
    }

private:
    DailyQRepository*& repo_;
};

} // namespace

class DailyQModule final : public one::IModule {
public:
    ~DailyQModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Câu hỏi mỗi ngày"; }
    int GetDefaultOrder() const override { return 41; }
    int GetResourceBase() const override { return 12000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_DAILYQ, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Tạo bảng câu trả lời", R"SQL(
                CREATE TABLE dailyq_answers (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    day TEXT NOT NULL UNIQUE,
                    question TEXT NOT NULL, answer TEXT NOT NULL DEFAULT '',
                    starred INTEGER NOT NULL DEFAULT 0,
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL);
            )SQL",
              [](one::IDatabase& db) {
                  // Phiên bản đầu của module Thư gửi chính mình từng chứa bảng letters_answers (cùng cấu trúc):
                  // nếu đã có dữ liệu thì chép sang để không mất câu trả lời. Bảng cũ để nguyên, không còn dùng.
                  if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='letters_answers'") > 0)
                      db.Exec("INSERT OR IGNORE INTO dailyq_answers(uid, day, question, answer, starred, created_at, updated_at) "
                              "SELECT uid, day, question, answer, starred, created_at, updated_at FROM letters_answers;");
              } },
        };
    }

    void Initialize(one::ICoreServices* core) override
    {
        repo_ = std::make_unique<DailyQRepository>(*core);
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
            throw one::Error(L"Module Câu hỏi mỗi ngày chưa sẵn sàng");
        auto view = std::make_unique<CDailyQView>(*repo_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Câu hỏi mỗi ngày");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<QuestionWidget>(repoRaw_));
        return w;
    }

    // Không nhắc nếu hôm nay đã trả lời rồi.
    bool OnReminderDue(const one::ReminderInfo& reminder, std::wstring& messageInOut) override
    {
        if (reminder.refKey == L"daily-question" && repo_) {
            if (repo_->AnsweredToday())
                return false;
            const int streak = repo_->Streak();
            if (streak > 0)
                messageInOut = L"Chuỗi " + std::to_wstring(streak) + L" ngày đang chờ bạn — trả lời câu hỏi hôm nay nhé.";
        }
        return true;
    }

    // data = { "answers": [ { "date", "question", "answer"?, "starred"? } ] }
    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!repo_)
            throw one::Error(L"Module Câu hỏi mỗi ngày chưa sẵn sàng");
        one::JsonReader r(report);
        if (!data.is_object()) {
            r.Fail("data", L"phải là object");
            return;
        }
        r.CheckKeys(data, "data", { "answers" });
        if (options.mode == one::ImportMode::Replace) {
            report.removed += static_cast<int>(one::QueryInt(repo_->Core().Db(), "SELECT COUNT(*) FROM dailyq_answers"));
            repo_->ClearAll();
        }
        std::set<std::wstring> days;
        if (const one::Json* arr = r.Array(data, "answers", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.answers[" + std::to_string(i) + "]";
                if (!o.is_object()) {
                    r.Fail(p, L"phải là object");
                    continue;
                }
                r.CheckKeys(o, p, { "date", "question", "answer", "starred" });
                const int before = r.Errors();
                Answer a;
                auto day = r.DateIso(o, "date", p, true);
                a.question = r.Str(o, "question", p, true).value_or(L"");
                a.answer = r.Str(o, "answer", p).value_or(L"");
                a.starred = r.Bool(o, "starred", p).value_or(false);
                if (!day || r.Errors() != before)
                    continue;
                a.day = day->ToIsoW();
                if (!days.insert(a.day).second) {
                    r.Fail(p + ".date", L"trùng ngày \"" + a.day + L"\"");
                    continue;
                }
                bool created = false;
                repo_->UpsertAnswer(a, created);
                created ? ++report.added : ++report.updated;
            }
        }
        if (!r.Errors()) {
            repo_->Core().History().Record(L"catalog", L"dailyq", one::ChangeAction::Import, L"Câu hỏi mỗi ngày", L"",
                                           L"nhập từ JSON");
            repo_->Core().Events().Publish({ "dailyq.imported", L"", one::Json::object() });
        }
    }

    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!repo_)
            throw one::Error(L"Module Câu hỏi mỗi ngày chưa sẵn sàng");
        one::Json answers = one::Json::array();
        for (const auto& a : repo_->ListAnswers()) {
            one::Json o{ { "date", one::ToUtf8(a.day) }, { "question", one::ToUtf8(a.question) } };
            if (!a.answer.empty())
                o["answer"] = one::ToUtf8(a.answer);
            if (a.starred)
                o["starred"] = true;
            answers.push_back(std::move(o));
        }
        return one::Json{ { "answers", std::move(answers) } };
    }

private:
    std::unique_ptr<DailyQRepository> repo_;
    DailyQRepository*                 repoRaw_ = nullptr;
    mutable std::map<int, HICON>      icons_;
};

} // namespace dailyq

ONE_REGISTER_MODULE(dailyq::DailyQModule)   // ← dòng đăng ký duy nhất
