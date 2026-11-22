#pragma once
#include <memory>
#include "Core/UI/StartupPanel.h"
// Cửa sổ chính: MDI dạng tab + thanh điều hướng + menu + thanh trạng thái.
// Cài IShell để lõi có thể mở/đóng tab, làm mới điều hướng... mà không biết lớp này.

#include <string>
#include <vector>
#include <memory>
#include <optional>
#include "NavPane.h"
#include "Core/Services/IShell.h"
#include "Core/Sdk/IModuleView.h"

namespace one { class CoreHost; }
class CModuleChildFrame;

class CMainFrame : public CMDIFrameWndEx, public one::IShell {
    DECLARE_DYNAMIC(CMainFrame)
public:
    // Thuộc tính gắn vào cửa sổ chính để bản chạy thứ hai tìm thấy và kích hoạt bản đang chạy.
    static constexpr wchar_t kInstanceProp[] = L"OneSelf.MainFrame";
    // Giá trị thuộc tính = khóa của thư mục dữ liệu (bản portable khác bản chính).
    static ULONG_PTR InstanceKey(const std::wstring& dataDir);

    explicit CMainFrame(one::CoreHost& core);
    ~CMainFrame() override;

    // Gọi sau khi lõi đã gắn shell: dựng cây điều hướng, mở lại các tab của phiên trước.
    void OnCoreReady();

    // IShell
    void  OpenModuleView(const std::wstring& moduleId, const one::ViewRequest& request) override;
    void  CloseModuleViews(const std::wstring& moduleId) override;
    void  ReloadAllViews() override;
    void  RefreshNavigation() override;
    void  SetStatusText(std::wstring_view text) override;
    void  ShowNotification(std::wstring_view title, std::wstring_view text, one::NotifyLevel level,
                           const std::optional<one::OpenTarget>& onClick) override;
    CWnd* MainWindow() override { return this; }

    // Khay hệ thống / chạy ngầm
    void ShowFromTray();
    void ShowStartupPanel();   // bảng nhỏ ở góc màn hình khi khởi động cùng Windows (/tray)
    void ExitApp();

protected:
    BOOL PreCreateWindow(CREATESTRUCT& cs) override;
    BOOL OnCommand(WPARAM wParam, LPARAM lParam) override;

    afx_msg int  OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnClose();
    afx_msg void OnShowWindow(BOOL bShow, UINT nStatus);
    afx_msg void OnHideStartupPanel();
    afx_msg void OnDestroy();
    afx_msg LRESULT OnPostedEvent(WPARAM, LPARAM);
    afx_msg void OnViewDashboard();
    afx_msg void OnViewNavPane();
    afx_msg void OnUpdateViewNavPane(CCmdUI* pCmdUI);
    afx_msg void OnToolsSettings();
    afx_msg void OnHelpOpenDataDir();
    afx_msg void OnHelpOpenLogDir();
    afx_msg void OnWindowCloseTab();
    afx_msg void OnUpdateWindowCloseTab(CCmdUI* pCmdUI);
    afx_msg void OnWindowCloseAll();
    afx_msg void OnFileImportJson();
    afx_msg void OnFileExportJson();
    afx_msg void OnFileLoadSeed();
    afx_msg LRESULT OnFirstRun(WPARAM, LPARAM);
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    afx_msg LRESULT OnTrayIcon(WPARAM, LPARAM);
    afx_msg LRESULT OnTaskbarCreated(WPARAM, LPARAM);
    afx_msg BOOL OnQueryEndSession();
    afx_msg void OnAppExit();
    afx_msg void OnTrayOpen();
    afx_msg void OnFileBackup();
    afx_msg void OnFileRestore();
    afx_msg void OnFileCloudSync();
    afx_msg void OnFileCloudRestore();
    afx_msg LRESULT OnCloudDone(WPARAM, LPARAM);
    afx_msg void OnToolsExportCsv();
    afx_msg void OnUpdateToolsExportCsv(CCmdUI* pCmdUI);
    DECLARE_MESSAGE_MAP()

private:
    std::unique_ptr<one::IModuleView> CreateCoreView(const one::ViewRequest& request, CWnd* parent);
    void OnChildActivated(CModuleChildFrame* child);
    void OnChildDestroyed(CModuleChildFrame* child);
    void SaveSession();
    void RestoreSession();
    void AddTrayIcon();
    void RemoveTrayIcon();
    one::IModuleView* ActiveView() const;

    one::CoreHost&                  m_core;
    CMFCMenuBar                     m_wndMenuBar;
    CMFCStatusBar                   m_wndStatusBar;
    CNavPane                        m_wndNav;
    std::vector<CModuleChildFrame*> m_children;
    HICON                           m_appIcon16 = nullptr;
    HICON                           m_trayIcon = nullptr;
    NOTIFYICONDATAW                 m_nid{};
    bool                            m_trayAdded = false;
    bool                            m_exiting = false;
    std::unique_ptr<one::CStartupPanel> m_startupPanel;
    std::optional<one::OpenTarget>  m_balloonTarget;
};
