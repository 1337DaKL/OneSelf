#pragma once
// Lõi gọi ngược ra vỏ giao diện (CMainFrame cài interface này) mà không phụ thuộc vào lớp cụ thể.

#include <optional>
#include <string>
#include <string_view>
#include "Core/Sdk/ViewTypes.h"
#include "Core/Sdk/INotifier.h"

class CWnd;

namespace one {

class IShell {
public:
    virtual ~IShell() = default;
    virtual void  OpenModuleView(const std::wstring& moduleId, const ViewRequest& request) = 0;
    virtual void  CloseModuleViews(const std::wstring& moduleId) = 0;
    virtual void  ReloadAllViews() = 0;
    virtual void  RefreshNavigation() = 0;
    virtual void  SetStatusText(std::wstring_view text) = 0;
    virtual void  ShowNotification(std::wstring_view title, std::wstring_view text, NotifyLevel level,
                                   const std::optional<OpenTarget>& onClick) = 0;
    virtual CWnd* MainWindow() = 0;
};

} // namespace one
