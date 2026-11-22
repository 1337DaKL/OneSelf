#pragma once
// Mọi thứ lõi cung cấp cho một module. Mỗi module nhận một instance riêng,
// đã gắn sẵn moduleId (Settings, History, Reminders, Log đều tự scope theo module).

#include <string>
#include "SdkVersion.h"
#include "IDatabase.h"
#include "IEventBus.h"
#include "ISettings.h"
#include "ILogger.h"
#include "IChangeLog.h"
#include "INotifier.h"
#include "IReminderService.h"
#include "IEntityResolver.h"
#include "IUiServices.h"

namespace one {

class ICoreServices {
public:
    virtual ~ICoreServices() = default;
    virtual int                 ApiVersion() const = 0;
    virtual const std::wstring& ModuleId() const = 0;
    virtual IDatabase&          Db() = 0;
    virtual IEventBus&          Events() = 0;
    virtual ISettings&          Settings() = 0;
    virtual INotifier&          Notifier() = 0;
    virtual IReminderService&   Reminders() = 0;
    virtual IChangeLog&         History() = 0;
    virtual ILogger&            Log() = 0;
    virtual IUiServices&        Ui() = 0;
    virtual IEntityResolver&    Entities() = 0;
};

} // namespace one
