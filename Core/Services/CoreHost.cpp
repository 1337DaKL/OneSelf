#include "pch.h"
#include "Core/Services/CoreHost.h"
#include "Core/Services/ModuleContext.h"
#include "Core/Data/MigrationRunner.h"
#include "Core/UI/LookupEditorDlg.h"
#include "Core/UI/HistoryDlg.h"
#include "Core/UI/ChartCtrl.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace one {

namespace {

// Schema của lõi. CHỈ THÊM migration mới, không sửa migration đã phát hành.
std::vector<Migration> CoreMigrations()
{
    return {
        { 1, L"Bảng lõi: module, cài đặt, nhắc nhở, lịch sử thay đổi", R"SQL(
            CREATE TABLE core_modules (
                module_id   TEXT PRIMARY KEY,
                enabled     INTEGER NOT NULL DEFAULT 1,
                sort_order  INTEGER NOT NULL,
                source      TEXT NOT NULL DEFAULT 'builtin'
            );

            CREATE TABLE core_settings (
                module_id   TEXT NOT NULL,
                key         TEXT NOT NULL,
                value       TEXT,
                PRIMARY KEY (module_id, key)
            );

            CREATE TABLE core_reminders (
                id            INTEGER PRIMARY KEY,
                module_id     TEXT NOT NULL,
                ref_key       TEXT NOT NULL,
                title         TEXT NOT NULL,
                message       TEXT,
                kind          TEXT NOT NULL CHECK (kind IN ('once','daily','weekly','monthly','before_due')),
                target_date   TEXT,
                minute_of_day INTEGER NOT NULL DEFAULT 540,
                weekdays      INTEGER NOT NULL DEFAULT 0,
                lead_days     INTEGER NOT NULL DEFAULT 0,
                open_target   TEXT,
                enabled       INTEGER NOT NULL DEFAULT 1,
                next_fire_at  TEXT,
                last_fired_at TEXT,
                UNIQUE (module_id, ref_key)
            );
            CREATE INDEX ix_core_reminders_next ON core_reminders(enabled, next_fire_at);

            CREATE TABLE core_change_log (
                id           INTEGER PRIMARY KEY,
                batch_id     TEXT,
                batch_desc   TEXT,
                module_id    TEXT NOT NULL,
                entity_type  TEXT NOT NULL,
                entity_uid   TEXT NOT NULL,
                action       TEXT NOT NULL CHECK (action IN ('create','update','delete','archive','restore','import','move')),
                field        TEXT,
                old_value    TEXT,
                new_value    TEXT,
                changed_at   TEXT NOT NULL,
                changed_by   TEXT NOT NULL
            );
            CREATE INDEX ix_core_change_entity ON core_change_log(module_id, entity_type, entity_uid, changed_at);
        )SQL", nullptr },
    };
}

// Chạy fn, chuyển mọi loại ngoại lệ thành thông điệp lỗi.
template <class F>
bool TryRun(F&& fn, std::wstring& error)
{
    try {
        fn();
        return true;
    } catch (const std::exception& e) {
        error = WhatW(e);
    } catch (CException* e) {
        wchar_t buf[512] = {};
        e->GetErrorMessage(buf, _countof(buf));
        e->Delete();
        error = buf;
    } catch (...) {
        error = L"Lỗi không xác định";
    }
    return false;
}

} // namespace

// ---------------------------------------------------------------------------
class CoreHost::UiServicesImpl final : public IUiServices {
public:
    explicit UiServicesImpl(CoreHost& host) : host_(host) {}

    void OpenView(std::wstring_view moduleId, const ViewRequest& request) override
    {
        if (host_.shell_)
            host_.shell_->OpenModuleView(std::wstring(moduleId), request);
    }
    void RefreshNav() override
    {
        if (host_.shell_)
            host_.shell_->RefreshNavigation();
    }
    void SetStatusText(std::wstring_view text) override
    {
        if (host_.shell_)
            host_.shell_->SetStatusText(text);
    }
    bool RunGuarded(std::wstring_view actionName, const std::function<void()>& fn) override
    {
        std::wstring error;
        if (TryRun(fn, error))
            return true;
        ShowError(actionName, error);
        return false;
    }
    void ShowError(std::wstring_view actionName, std::wstring_view message) override
    {
        std::wstring text = L"Không thể " + std::wstring(actionName) + L".\n\n" + std::wstring(message);
        host_.log_.Error(text);
        CWnd* owner = MainWindow();
        ::MessageBoxW(owner ? owner->GetSafeHwnd() : nullptr, text.c_str(), L"OneSelf", MB_OK | MB_ICONERROR);
    }
    CWnd* MainWindow() override { return host_.shell_ ? host_.shell_->MainWindow() : nullptr; }

    bool EditLookup(const LookupDescriptor& descriptor) override
    {
        bool changed = false;
        RunGuarded(L"mở danh mục", [&] {
            CLookupEditorDlg dlg(host_, descriptor, MainWindow());
            dlg.DoModal();
            changed = dlg.Changed();
        });
        return changed;
    }

    void ShowHistory(const std::wstring& title, const ChangeQuery& query,
                     std::function<std::wstring(const ChangeEntry&)> describeEntity) override
    {
        RunGuarded(L"xem lịch sử", [&] {
            CHistoryDlg dlg(title, host_.history_.Query(query), std::move(describeEntity), MainWindow());
            dlg.DoModal();
        });
    }

    std::unique_ptr<IChartView> CreateChart(CWnd* parent, UINT id) override
    {
        auto chart = std::make_unique<CChartCtrl>();
        if (!chart->Create(parent, id))
            throw Error(L"Không tạo được biểu đồ");
        return chart;
    }

private:
    CoreHost& host_;
};

// Thông báo: ghi log + chuyển cho vỏ giao diện (balloon ở khay hệ thống).
class CoreHost::NotifierImpl final : public INotifier {
public:
    explicit NotifierImpl(CoreHost& host) : host_(host) {}
    void Notify(std::wstring_view title, std::wstring_view text, NotifyLevel level,
                const std::optional<OpenTarget>& onClick) override
    {
        host_.log_.Info(L"Thông báo: " + std::wstring(title) + L" — " + std::wstring(text));
        if (host_.shell_)
            host_.shell_->ShowNotification(title, text, level, onClick);
    }
private:
    CoreHost& host_;
};

// ---------------------------------------------------------------------------
CoreHost::CoreHost()
    : bus_(log_),
      settings_(db_),
      coreSettings_(settings_, kCoreModuleId),
      history_(db_),
      reminders_(db_),
      scheduler_(*this),
      cloud_(std::make_unique<CloudSync>(*this)),
      telegram_(std::make_unique<TelegramBot>(*this)),
      entities_(registry_),
      ui_(std::make_unique<UiServicesImpl>(*this)),
      notifier_(std::make_unique<NotifierImpl>(*this))
{
}

CoreHost::~CoreHost()
{
    Shutdown();
}

INotifier& CoreHost::Notifier() { return *notifier_; }
IUiServices& CoreHost::Ui() { return *ui_; }

bool CoreHost::Startup(std::wstring& error)
{
    const bool ok = TryRun([&] {
        paths_ = AppPaths::Resolve();
        paths_.EnsureDirectories();
        log_.Open(paths_.logDir);
        log_.Info(L"Khởi động OneSelf (SDK v" + std::to_wstring(ONE_SDK_API_VERSION) + L"), dữ liệu: " +
                  paths_.dataDir);

        ApplyPendingRestore();
        db_.Open(paths_.dbPath);
        db_.SetTransactionListener(&bus_);
        firstRun_ = !db_.TableExists("_schema_versions");

        MigrationRunner runner(db_, log_);
        runner.EnsureSystemTables();
        RunMigrations(kCoreModuleId, CoreMigrations());

        registry_.CreateBuiltins(log_);
        SyncModuleStates();
        for (ModuleEntry* e : registry_.All())
            if (e->enabled && !e->failed)
                Activate(*e);
        started_ = true;
    }, error);

    if (!ok)
        log_.Error(L"Khởi động thất bại: " + error);
    return ok;
}

void CoreHost::AttachShell(IShell* shell)
{
    shell_ = shell;
    CWnd* wnd = shell ? shell->MainWindow() : nullptr;
    bus_.SetPostWindow(wnd ? wnd->GetSafeHwnd() : nullptr);
}

void CoreHost::NotifyStarted()
{
    bus_.Publish({ "core.app.started", kCoreModuleId, Json::object() });
    std::wstring tgError;
    if (!TryRun([&] { telegram_->Start(); }, tgError))
        log_.Error(L"Bot Telegram: " + tgError);
}

void CoreHost::Shutdown()
{
    if (shutDown_)
        return;
    shutDown_ = true;
    if (telegram_)
        telegram_->Stop();   // dừng luồng nền trước khi cửa sổ chính và CSDL đóng
    shell_ = nullptr;

    auto all = registry_.All();
    for (auto it = all.rbegin(); it != all.rend(); ++it)
        Deactivate(**it);
    registry_.DestroyAll();

    db_.SetTransactionListener(nullptr);
    db_.Close();
    if (started_)
        log_.Info(L"Đã thoát OneSelf");
    log_.Close();
}

void CoreHost::RunMigrations(const std::wstring& moduleId, const std::vector<Migration>& migrations)
{
    MigrationRunner runner(db_, log_);
    if (runner.Pending(moduleId, migrations) == 0)
        return;

    // DB đã có dữ liệu -> sao lưu một lần trước khi đổi schema.
    if (!firstRun_ && !backedUpForMigration_) {
        const std::wstring path = paths_.backupDir + L"\\pre-migrate-" + NowStamp() + L".db";
        db_.BackupTo(path);
        backedUpForMigration_ = true;
        log_.Info(L"Đã sao lưu trước khi nâng cấp schema: " + path);
    }
    runner.Run(moduleId, migrations);
}

void CoreHost::SyncModuleStates()
{
    for (ModuleEntry* e : registry_.All()) {
        auto st = db_.Prepare("SELECT enabled, sort_order FROM core_modules WHERE module_id = ?1");
        st->Bind(1, e->id);
        if (st->Step()) {
            e->enabled = st->GetBool(0);
            e->order = st->GetInt(1);
        } else if (!e->failed) {
            auto ins = db_.Prepare(
                "INSERT INTO core_modules(module_id, enabled, sort_order, source) VALUES(?1, 1, ?2, ?3)");
            ins->Bind(1, e->id).Bind(2, e->order).Bind(3, e->source);
            ins->Step();
            log_.Info(L"Phát hiện module mới: " + e->id);
        }
    }
    registry_.Sort();
}

bool CoreHost::Activate(ModuleEntry& e)
{
    if (e.active)
        return true;
    std::wstring error;
    const bool ok = TryRun([&] {
        RunMigrations(e.id, e.module->GetMigrations());
        if (!e.context)
            e.context = std::make_unique<ModuleContext>(*this, e.id);

        // Đăng ký trước Initialize để module nhận được cả event phát ra trong lúc khởi tạo.
        e.subscriptions.clear();
        IModule* m = e.module.get();
        for (auto& topic : m->GetSubscribedTopics())
            e.subscriptions.push_back(bus_.Subscribe(topic, [m](const Event& ev) { m->OnEvent(ev); }));

        e.module->Initialize(e.context.get());
    }, error);

    if (!ok) {
        e.failed = true;
        e.error = error;
        e.subscriptions.clear();
        log_.Error(L"Không bật được module '" + e.id + L"': " + error);
        return false;
    }
    e.active = true;
    e.failed = false;
    e.error.clear();
    log_.Info(L"Đã bật module " + e.id);
    return true;
}

void CoreHost::Deactivate(ModuleEntry& e)
{
    if (!e.active)
        return;
    if (shell_)
        shell_->CloseModuleViews(e.id);
    e.subscriptions.clear();
    std::wstring error;
    if (!TryRun([&] { e.module->Shutdown(); }, error))
        log_.Error(L"Module '" + e.id + L"' lỗi khi tắt: " + error);
    e.active = false;
    log_.Info(L"Đã tắt module " + e.id);
}

bool CoreHost::SetModuleEnabled(const std::wstring& id, bool enabled)
{
    ModuleEntry* e = registry_.Find(id);
    if (!e)
        return false;

    auto st = db_.Prepare("UPDATE core_modules SET enabled = ?2 WHERE module_id = ?1");
    st->Bind(1, id).BindBool(2, enabled);
    st->Step();
    e->enabled = enabled;

    bool ok = true;
    if (enabled) {
        e->failed = false;   // cho phép thử lại module từng lỗi
        ok = Activate(*e);
        if (ok)
            bus_.Publish({ "core.module.enabled", kCoreModuleId, Json{ { "module", ToUtf8(id) } } });
    } else {
        Deactivate(*e);
        bus_.Publish({ "core.module.disabled", kCoreModuleId, Json{ { "module", ToUtf8(id) } } });
    }
    if (shell_)
        shell_->RefreshNavigation();
    return ok;
}

void CoreHost::SetModuleOrder(const std::vector<std::wstring>& idsInOrder)
{
    Transaction tx(db_);
    auto st = db_.Prepare("UPDATE core_modules SET sort_order = ?2 WHERE module_id = ?1");
    int order = 10;
    for (const auto& id : idsInOrder) {
        if (ModuleEntry* e = registry_.Find(id)) {
            e->order = order;
            st->Reset();
            st->Bind(1, id).Bind(2, order);
            st->Step();
        }
        order += 10;
    }
    tx.Commit();
    registry_.Sort();
    if (shell_)
        shell_->RefreshNavigation();
}


// ---------------------------------------------------------------------------
// Việc định kỳ, sao lưu, khôi phục
// ---------------------------------------------------------------------------

void CoreHost::Tick()
{
    if (!started_ || shutDown_)
        return;
    const LocalTime now = LocalTime::Now();
    if (lastTickDay_.IsValid() && lastTickDay_ != now.date) {
        log_.Info(L"Sang ngày mới: " + now.date.ToIsoW());
        bus_.Publish({ "core.day.changed", kCoreModuleId, Json{ { "date", now.date.ToIso() } } });
    }
    lastTickDay_ = now.date;

    std::wstring error;
    if (!TryRun([&] { scheduler_.Tick(now); }, error))
        log_.Error(L"Lỗi khi xử lý nhắc nhở: " + error);
    if (!TryRun([&] { AutoBackupIfDue(now.date); }, error))
        log_.Error(L"Tự sao lưu thất bại: " + error);
    if (!TryRun([&] { cloud_->Tick(now); }, error))
        log_.Error(L"Đồng bộ đám mây: " + error);
    if (!TryRun([&] { telegram_->Tick(now); }, error))
        log_.Error(L"Bot Telegram: " + error);
}

void CoreHost::AutoBackupIfDue(const Date& today)
{
    if (!coreSettings_.GetBool("backup.auto", true))
        return;
    if (coreSettings_.GetString("state.backup.lastAuto") == today.ToIsoW())
        return;
    std::wstring stamp = today.ToIsoW();
    stamp.erase(std::remove(stamp.begin(), stamp.end(), L'-'), stamp.end());
    const std::wstring path = paths_.backupDir + L"\\auto-" + stamp + L".db";
    ::DeleteFileW(path.c_str());
    db_.BackupTo(path);
    coreSettings_.SetString("state.backup.lastAuto", today.ToIsoW());
    log_.Info(L"Đã tự sao lưu: " + path);

    // Giữ N bản tự động mới nhất (tên file sắp xếp theo ngày).
    const size_t keep = static_cast<size_t>((std::max<int64_t>)(1, coreSettings_.GetInt("backup.keep", 7)));
    std::vector<std::wstring> files;
    WIN32_FIND_DATAW fd{};
    HANDLE h = ::FindFirstFileW((paths_.backupDir + L"\\auto-*.db").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            files.push_back(fd.cFileName);
        } while (::FindNextFileW(h, &fd));
        ::FindClose(h);
    }
    std::sort(files.begin(), files.end());
    for (size_t i = 0; i + keep < files.size(); ++i) {
        ::DeleteFileW((paths_.backupDir + L"\\" + files[i]).c_str());
        log_.Info(L"Xóa bản tự sao lưu cũ: " + files[i]);
    }
}

void CoreHost::BackupNow(const std::wstring& destPath)
{
    ::DeleteFileW(destPath.c_str());
    db_.BackupTo(destPath);
    log_.Info(L"Đã sao lưu CSDL ra " + destPath);
}

void CoreHost::ScheduleRestore(const std::wstring& sourcePath)
{
    // Kiểm tra file là CSDL OneSelf trước khi chấp nhận.
    {
        SqliteDatabase probe;
        probe.Open(sourcePath);
        const bool ok = probe.TableExists("_schema_versions") && probe.TableExists("core_settings");
        probe.Close();
        if (!ok)
            throw Error(L"File không phải bản sao lưu CSDL của OneSelf.");
    }
    const std::wstring pending = paths_.dbPath + L".restore";
    if (!::CopyFileW(sourcePath.c_str(), pending.c_str(), FALSE))
        throw Error(L"Không sao chép được file sao lưu (mã lỗi " + std::to_wstring(::GetLastError()) + L").");
    log_.Info(L"Đã lên lịch khôi phục từ " + sourcePath);
}

bool CoreHost::HasPendingRestore() const
{
    return ::GetFileAttributesW((paths_.dbPath + L".restore").c_str()) != INVALID_FILE_ATTRIBUTES;
}

void CoreHost::ApplyPendingRestore()
{
    const std::wstring pending = paths_.dbPath + L".restore";
    if (::GetFileAttributesW(pending.c_str()) == INVALID_FILE_ATTRIBUTES)
        return;
    if (::GetFileAttributesW(paths_.dbPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::wstring keep = paths_.backupDir + L"\\before-restore-" + NowStamp() + L".db";
        if (!::MoveFileExW(paths_.dbPath.c_str(), keep.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING))
            throw Error(L"Không cất được CSDL hiện tại trước khi khôi phục.");
        log_.Info(L"CSDL cũ được giữ ở " + keep);
    }
    ::DeleteFileW((paths_.dbPath + L"-wal").c_str());
    ::DeleteFileW((paths_.dbPath + L"-shm").c_str());
    if (!::MoveFileExW(pending.c_str(), paths_.dbPath.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING))
        throw Error(L"Không áp dụng được bản khôi phục.");
    log_.Info(L"Đã khôi phục CSDL từ bản sao lưu");
}

} // namespace one
