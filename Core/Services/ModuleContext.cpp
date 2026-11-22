#include "pch.h"
#include "Core/Services/ModuleContext.h"
#include "Core/Services/CoreHost.h"

namespace one {

ModuleContext::ModuleContext(CoreHost& host, std::wstring moduleId)
    : host_(host),
      id_(std::move(moduleId)),
      log_(host.Log(), id_),
      settings_(host.Settings(), id_),
      history_(host.History(), id_),
      reminders_(host.Reminders(), id_),
      events_(host.Bus(), id_)
{
}

IDatabase& ModuleContext::Db() { return host_.Db(); }
INotifier& ModuleContext::Notifier() { return host_.Notifier(); }
IUiServices& ModuleContext::Ui() { return host_.Ui(); }
IEntityResolver& ModuleContext::Entities() { return host_.Entities(); }

} // namespace one
