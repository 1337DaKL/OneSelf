#pragma once

#include <string>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Services/Logger.h"
#include "Core/Services/SettingsStore.h"
#include "Core/Services/ChangeLog.h"
#include "Core/Services/ReminderStore.h"
#include "Core/Services/EventBus.h"

namespace one {

class CoreHost;

// ICoreServices của một module: dịch vụ dùng chung + các bản "scoped" gắn moduleId.
class ModuleContext final : public ICoreServices {
public:
    ModuleContext(CoreHost& host, std::wstring moduleId);

    int                 ApiVersion() const override { return ONE_SDK_API_VERSION; }
    const std::wstring& ModuleId() const override { return id_; }
    IDatabase&          Db() override;
    IEventBus&          Events() override { return events_; }
    ISettings&          Settings() override { return settings_; }
    INotifier&          Notifier() override;
    IReminderService&   Reminders() override { return reminders_; }
    IChangeLog&         History() override { return history_; }
    ILogger&            Log() override { return log_; }
    IUiServices&        Ui() override;
    IEntityResolver&    Entities() override;

private:
    CoreHost&       host_;
    std::wstring    id_;
    ScopedLogger    log_;
    ScopedSettings  settings_;
    ScopedChangeLog history_;
    ScopedReminders reminders_;
    ScopedEventBus  events_;
};

} // namespace one
