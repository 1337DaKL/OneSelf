#pragma once
// CoreHost: sở hữu mọi dịch vụ lõi và điều phối vòng đời (khởi động, bật/tắt module, thoát).

#include <memory>
#include <string>
#include <vector>
#include "Core/Sdk/SdkVersion.h"
#include "Core/Services/AppPaths.h"
#include "Core/Services/Logger.h"
#include "Core/Data/SqliteDatabase.h"
#include "Core/Services/EventBus.h"
#include "Core/Services/SettingsStore.h"
#include "Core/Services/ChangeLog.h"
#include "Core/Services/ReminderStore.h"
#include "Core/Services/ReminderScheduler.h"
#include "Core/Services/CloudSync.h"
#include "Core/Services/TelegramBot.h"
#include "Core/Services/EntityResolver.h"
#include "Core/Services/IShell.h"
#include "Core/Registry/ModuleRegistry.h"

namespace one {

class MigrationRunner;

class CoreHost {
public:
    CoreHost();
    ~CoreHost();
    CoreHost(const CoreHost&) = delete;
    CoreHost& operator=(const CoreHost&) = delete;

    // Mở CSDL, chạy migration lõi, tạo và khởi tạo các module đang bật.
    bool Startup(std::wstring& error);
    void AttachShell(IShell* shell);       // nullptr khi cửa sổ chính bị hủy
    void NotifyStarted();
    void Shutdown();

    // Việc định kỳ (cửa sổ chính gọi mỗi 30 giây): bắn nhắc nhở, phát core.day.changed, tự sao lưu.
    void Tick();
    // Sao lưu thủ công / khôi phục (khôi phục có hiệu lực ở lần khởi động sau).
    void BackupNow(const std::wstring& destPath);
    void ScheduleRestore(const std::wstring& sourcePath);
    bool HasPendingRestore() const;

    // ---- Dịch vụ
    const AppPaths&  Paths() const { return paths_; }
    Logger&          Log() { return log_; }
    SqliteDatabase&  Db() { return db_; }
    EventBus&        Bus() { return bus_; }
    SettingsStore&   Settings() { return settings_; }
    ISettings&       CoreSettings() { return coreSettings_; }
    ChangeLog&       History() { return history_; }
    ReminderStore&   Reminders() { return reminders_; }
    IEntityResolver& Entities() { return entities_; }
    INotifier&       Notifier();
    IUiServices&     Ui();
    ModuleRegistry&  Modules() { return registry_; }
    IShell*          Shell() const { return shell_; }
    CloudSync&       Cloud() { return *cloud_; }
    TelegramBot&     Telegram() { return *telegram_; }

    // true nếu CSDL vừa được tạo mới ở lần chạy này (dùng để hỏi nạp dữ liệu mẫu).
    bool IsFirstRun() const { return firstRun_; }

    // ---- Quản lý module (từ trang Cài đặt)
    bool SetModuleEnabled(const std::wstring& id, bool enabled);
    void SetModuleOrder(const std::vector<std::wstring>& idsInOrder);

private:
    class UiServicesImpl;
    class NotifierImpl;

    void SyncModuleStates();
    void RunMigrations(const std::wstring& moduleId, const std::vector<Migration>& migrations);
    bool Activate(ModuleEntry& e);
    void ApplyPendingRestore();
    void AutoBackupIfDue(const Date& today);
    void Deactivate(ModuleEntry& e);

    AppPaths       paths_;
    Logger         log_;
    SqliteDatabase db_;
    EventBus       bus_;
    SettingsStore  settings_;
    ScopedSettings coreSettings_;
    ChangeLog      history_;
    ReminderStore  reminders_;
    ReminderScheduler scheduler_;
    std::unique_ptr<CloudSync> cloud_;
    std::unique_ptr<TelegramBot> telegram_;
    Date           lastTickDay_;
    ModuleRegistry registry_;
    EntityResolver entities_;
    std::unique_ptr<UiServicesImpl> ui_;
    std::unique_ptr<NotifierImpl>   notifier_;
    IShell*        shell_ = nullptr;
    bool           started_ = false;
    bool           shutDown_ = false;
    bool           firstRun_ = false;
    bool           backedUpForMigration_ = false;
};

} // namespace one
