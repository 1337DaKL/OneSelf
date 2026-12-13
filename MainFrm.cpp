#include "pch.h"
#include "MainFrm.h"
#include "ModuleChildFrm.h"
#include "Resource.h"
#include "Core/Services/CoreHost.h"
#include "Core/UI/DashboardView.h"
#include "Core/UI/CornerBadge.h"
#include "Core/UI/PinDlg.h"
#include "Core/UI/TelegramDlg.h"
#include "Core/Services/PinLock.h"
#include "Core/UI/SettingsSheet.h"
#include "Core/UI/DataPortDlgs.h"
#include "Core/Services/JsonPortService.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/ITableSource.h"
#include "OneSelf.h"
#include <fstream>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace {
constexpr wchar_t kDashboardKey[] = L"dashboard";
constexpr UINT WM_FIRST_RUN = WM_APP + 101;
constexpr UINT WM_TRAYICON = WM_APP + 102;
constexpr UINT_PTR kTickTimer = 1;       // việc định kỳ của lõi (nhắc nhở, sao lưu)
constexpr UINT_PTR kFirstTickTimer = 2;  // chạy lần đầu ngay sau khi mở
constexpr UINT kTickMs = 30 * 1000;
const UINT WM_TASKBARCREATED = ::RegisterWindowMessageW(L"TaskbarCreated");

std::wstring CsvEscape(const std::wstring& v)
{
    if (v.find_first_of(L",\"\r\n;") == std::wstring::npos)
        return v;
    std::wstring r = L"\"";
    for (wchar_t c : v) {
        if (c == L'"')
            r += L'"';
        r += c;
    }
    return r + L"\"";
}

std::wstring SafeFileName(std::wstring s)
{
    for (wchar_t& c : s)
        if (wcschr(L"\\/:*?\"<>|", c))
            c = L'-';
    return s;
}

const UINT kIndicators[] = {
    ID_SEPARATOR,           // thông điệp
    ID_INDICATOR_MODULE,    // tab hiện tại
    ID_INDICATOR_DB,        // vị trí CSDL
};
} // namespace

BEGIN_MESSAGE_MAP(CHideButton, CButton)
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
END_MESSAGE_MAP()

void CHideButton::OnMouseMove(UINT, CPoint)
{
    if (!m_hot) {
        m_hot = true;
        TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, m_hWnd, 0 };
        ::TrackMouseEvent(&t);
        Invalidate(FALSE);
    }
}

void CHideButton::OnMouseLeave()
{
    m_hot = false;
    Invalidate(FALSE);
}

void CHideButton::DrawItem(LPDRAWITEMSTRUCT dis)
{
    CDC* dc = CDC::FromHandle(dis->hDC);
    CRect rc(dis->rcItem);
    const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    dc->FillSolidRect(rc, pressed ? RGB(214, 90, 40) : (m_hot ? RGB(255, 150, 90) : RGB(222, 224, 228)));
    CBrush frame(RGB(120, 124, 132));
    dc->FrameRect(rc, &frame);
    const int bw = (std::min)(26, rc.Width() - 16), bh = 5;
    CRect bar(rc.CenterPoint().x - bw / 2, rc.CenterPoint().y - bh / 2, rc.CenterPoint().x + bw / 2, rc.CenterPoint().y + bh / 2 + 1);
    dc->FillSolidRect(bar, RGB(0, 0, 0));   // thanh ngang đen đậm
}

IMPLEMENT_DYNAMIC(CMainFrame, CMDIFrameWndEx)

BEGIN_MESSAGE_MAP(CMainFrame, CMDIFrameWndEx)
    ON_WM_CREATE()
    ON_WM_CLOSE()
    ON_WM_SYSCOMMAND()
    ON_COMMAND(ID_APP_CHANGE_PIN, &CMainFrame::OnChangePin)
    ON_COMMAND(ID_APP_HIDE_BADGE, &CMainFrame::OnHideBadge)
    ON_WM_SIZE()
    ON_WM_SHOWWINDOW()
    ON_WM_DESTROY()
    ON_MESSAGE(one::WM_ONE_POSTED_EVENT, &CMainFrame::OnPostedEvent)
    ON_COMMAND(ID_VIEW_DASHBOARD, &CMainFrame::OnViewDashboard)
    ON_COMMAND(ID_VIEW_NAVPANE, &CMainFrame::OnViewNavPane)
    ON_UPDATE_COMMAND_UI(ID_VIEW_NAVPANE, &CMainFrame::OnUpdateViewNavPane)
    ON_COMMAND(ID_TOOLS_SETTINGS, &CMainFrame::OnToolsSettings)
    ON_COMMAND(ID_TOOLS_TELEGRAM, &CMainFrame::OnToolsTelegram)
    ON_MESSAGE(one::TelegramBot::kMessage, &CMainFrame::OnTelegramMessage)
    ON_COMMAND(ID_HELP_OPEN_DATA_DIR, &CMainFrame::OnHelpOpenDataDir)
    ON_COMMAND(ID_HELP_OPEN_LOG_DIR, &CMainFrame::OnHelpOpenLogDir)
    ON_COMMAND(ID_WINDOW_CLOSE_TAB, &CMainFrame::OnWindowCloseTab)
    ON_UPDATE_COMMAND_UI(ID_WINDOW_CLOSE_TAB, &CMainFrame::OnUpdateWindowCloseTab)
    ON_COMMAND(ID_WINDOW_CLOSE_ALL, &CMainFrame::OnWindowCloseAll)
    ON_UPDATE_COMMAND_UI(ID_WINDOW_CLOSE_ALL, &CMainFrame::OnUpdateWindowCloseTab)
    ON_COMMAND(ID_FILE_IMPORT_JSON, &CMainFrame::OnFileImportJson)
    ON_COMMAND(ID_FILE_EXPORT_JSON, &CMainFrame::OnFileExportJson)
    ON_COMMAND(ID_FILE_LOAD_SEED, &CMainFrame::OnFileLoadSeed)
    ON_MESSAGE(WM_FIRST_RUN, &CMainFrame::OnFirstRun)
    ON_WM_TIMER()
    ON_WM_QUERYENDSESSION()
    ON_MESSAGE(WM_TRAYICON, &CMainFrame::OnTrayIcon)
    ON_REGISTERED_MESSAGE(WM_TASKBARCREATED, &CMainFrame::OnTaskbarCreated)
    ON_COMMAND(ID_APP_EXIT, &CMainFrame::OnAppExit)
    ON_COMMAND(ID_TRAY_OPEN, &CMainFrame::OnTrayOpen)
    ON_COMMAND(ID_FILE_BACKUP, &CMainFrame::OnFileBackup)
    ON_COMMAND(ID_FILE_RESTORE, &CMainFrame::OnFileRestore)
    ON_COMMAND(ID_FILE_CLOUD_SYNC, &CMainFrame::OnFileCloudSync)
    ON_COMMAND(ID_FILE_CLOUD_RESTORE, &CMainFrame::OnFileCloudRestore)
    ON_MESSAGE(one::CloudSync::kDoneMessage, &CMainFrame::OnCloudDone)
    ON_COMMAND(ID_TOOLS_EXPORT_CSV, &CMainFrame::OnToolsExportCsv)
    ON_UPDATE_COMMAND_UI(ID_TOOLS_EXPORT_CSV, &CMainFrame::OnUpdateToolsExportCsv)
END_MESSAGE_MAP()

CMainFrame::CMainFrame(one::CoreHost& core) : m_core(core)
{
}

ULONG_PTR CMainFrame::InstanceKey(const std::wstring& dataDir)
{
    std::wstring d = dataDir;
    if (!d.empty())
        ::CharLowerBuffW(d.data(), static_cast<DWORD>(d.size()));
    ULONG_PTR h = 1469598103u;   // FNV-1a
    for (wchar_t c : d)
        h = (h ^ static_cast<ULONG_PTR>(c)) * 16777619u;
    return h | 1;   // khác 0
}

CMainFrame::~CMainFrame()
{
    if (m_appIcon16)
        ::DestroyIcon(m_appIcon16);
    if (m_trayIcon)
        ::DestroyIcon(m_trayIcon);
}

BOOL CMainFrame::PreCreateWindow(CREATESTRUCT& cs)
{
    if (!CMDIFrameWndEx::PreCreateWindow(cs))
        return FALSE;
    cs.style |= FWS_ADDTOTITLE;
    cs.style &= ~(WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);   // bỏ hẳn nút - □ X của thanh tiêu đề; chỉ dùng nút ẩn tự vẽ
    return TRUE;
}

void CMainFrame::PlaceHideButton()
{
    if (!m_btnHide.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(rc);
    int h = 26;
    if (m_wndMenuBar.GetSafeHwnd()) {
        CRect mb;
        m_wndMenuBar.GetWindowRect(mb);
        if (mb.Height() > 8)
            h = mb.Height();
    }
    const int w = 52;
    m_btnHide.SetWindowPos(&wndTop, rc.right - w, 0, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void CMainFrame::OnSize(UINT nType, int cx, int cy)
{
    CMDIFrameWndEx::OnSize(nType, cx, cy);
    PlaceHideButton();
    // Cửa sổ chính đang hiện (bất kể mở bằng đường nào) thì biểu tượng ở góc phải ẩn đi.
    if (nType != SIZE_MINIMIZED && IsWindowVisible())
        m_badge.HideBadge();
}

void CMainFrame::OnShowWindow(BOOL bShow, UINT nStatus)
{
    CMDIFrameWndEx::OnShowWindow(bShow, nStatus);
    if (bShow && !IsIconic())
        m_badge.HideBadge();
}

int CMainFrame::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CMDIFrameWndEx::OnCreate(lpCreateStruct) == -1)
        return -1;

    // ---- MDI dạng tab
    CMDITabInfo tabs;
    tabs.m_style = CMFCTabCtrl::STYLE_3D_ONENOTE;
    tabs.m_bActiveTabCloseButton = TRUE;
    tabs.m_bTabIcons = TRUE;
    tabs.m_bAutoColor = FALSE;
    tabs.m_bDocumentMenu = TRUE;
    tabs.m_bEnableTabSwap = TRUE;
    tabs.m_bTabCloseButton = FALSE;
    EnableMDITabbedGroups(TRUE, tabs);

    // ---- Menu
    if (!m_wndMenuBar.Create(this))
        return -1;
    m_wndMenuBar.SetPaneStyle(m_wndMenuBar.GetPaneStyle() | CBRS_SIZE_DYNAMIC | CBRS_TOOLTIPS | CBRS_FLYBY);
    CMFCPopupMenu::SetForceMenuFocus(FALSE);

    // ---- Thanh trạng thái
    if (!m_wndStatusBar.Create(this))
        return -1;
    m_wndStatusBar.SetIndicators(kIndicators, _countof(kIndicators));
    m_wndStatusBar.SetPaneInfo(1, ID_INDICATOR_MODULE, SBPS_NORMAL, 160);
    m_wndStatusBar.SetPaneInfo(2, ID_INDICATOR_DB, SBPS_NORMAL, 360);

    // ---- Docking
    m_wndMenuBar.EnableDocking(CBRS_ALIGN_ANY);
    EnableDocking(CBRS_ALIGN_ANY);
    DockPane(&m_wndMenuBar);

    CDockingManager::SetDockingMode(DT_SMART);
    EnableAutoHidePanes(CBRS_ALIGN_ANY);

    // ---- Thanh điều hướng
    if (!m_wndNav.Create(L"Điều hướng", this, CRect(0, 0, 250, 400), TRUE, ID_VIEW_NAVPANE,
                         WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | CBRS_LEFT | CBRS_FLOAT_MULTI)) {
        return -1;
    }
    m_wndNav.EnableDocking(CBRS_ALIGN_ANY);
    DockPane(&m_wndNav);
    m_wndNav.SetOpenHandler([this](const std::wstring& moduleId, const std::wstring& navKey) {
        one::ViewRequest req;
        req.navKey = navKey;
        OpenModuleView(moduleId, req);
    });

    m_appIcon16 = static_cast<HICON>(::LoadImageW(AfxGetResourceHandle(), MAKEINTRESOURCEW(IDR_MAINFRAME),
                                                  IMAGE_ICON, 16, 16, 0));
    ::SetPropW(m_hWnd, kInstanceProp, reinterpret_cast<HANDLE>(InstanceKey(m_core.Paths().dataDir)));
    AddTrayIcon();
    DisableCloseButton();

    m_btnHide.Create(L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, CRect(0, 0, 40, 24), this, ID_APP_HIDE_BADGE);
    PlaceHideButton();
    return 0;
}

void CMainFrame::OnCoreReady()
{
    m_wndStatusBar.SetPaneText(2, m_core.Paths().dbPath.c_str());
    RefreshNavigation();
    RestoreSession();
    SetTimer(kTickTimer, kTickMs, nullptr);
    SetTimer(kFirstTickTimer, 2000, nullptr);
    // CSDL vừa tạo mới -> sau khi cửa sổ hiện, hỏi nạp dữ liệu mẫu.
    if (m_core.IsFirstRun())
        PostMessage(WM_FIRST_RUN);
}

LRESULT CMainFrame::OnFirstRun(WPARAM, LPARAM)
{
    one::JsonPortService port(m_core);
    if (port.ListSeeds().empty())
        return 0;
    CSeedDlg dlg(m_core, true, this);
    dlg.DoModal();
    return 0;
}

void CMainFrame::OnFileLoadSeed()
{
    CSeedDlg dlg(m_core, false, this);
    dlg.DoModal();
}

void CMainFrame::OnFileImportJson()
{
    CFileDialog fd(TRUE, L"json", nullptr, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
                   L"Dữ liệu OneSelf (*.json)|*.json|Mọi file (*.*)|*.*||", this);
    if (fd.DoModal() != IDOK)
        return;
    one::JsonPortService port(m_core);
    one::ImportFile file;
    if (!m_core.Ui().RunGuarded(L"đọc file JSON", [&] { file = port.Load(fd.GetPathName().GetString()); }))
        return;
    CImportDlg dlg(m_core, std::move(file), this);
    dlg.DoModal();
}

void CMainFrame::OnFileExportJson()
{
    CExportDlg opts(m_core, this);
    if (m_core.Modules().Active().empty()) {
        AfxMessageBox(L"Chưa có module nào đang bật để xuất.", MB_ICONINFORMATION);
        return;
    }
    if (opts.DoModal() != IDOK)
        return;
    const one::Date today = one::Date::Today();
    const std::wstring defName = L"oneself-" + today.ToIsoW() + L".json";
    CFileDialog fd(FALSE, L"json", defName.c_str(), OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY,
                   L"Dữ liệu OneSelf (*.json)|*.json||", this);
    if (fd.DoModal() != IDOK)
        return;
    const std::wstring path = fd.GetPathName().GetString();
    m_core.Ui().RunGuarded(L"xuất JSON", [&] {
        one::JsonPortService port(m_core);
        one::JsonPortService::WriteJsonFile(path, port.Export(opts.modules, opts.options));
        m_core.Log().Info(L"Đã xuất JSON: " + path);
        SetStatusText(L"Đã xuất dữ liệu ra " + path);
    });
}

// ---------------------------------------------------------------------------
// Mở / đóng tab
// ---------------------------------------------------------------------------

std::unique_ptr<one::IModuleView> CMainFrame::CreateCoreView(const one::ViewRequest& request, CWnd* parent)
{
    if (request.navKey.empty() || request.navKey == kDashboardKey) {
        auto view = std::make_unique<CDashboardView>(m_core);
        if (!view->CreateView(parent))
            throw one::Error(L"Không tạo được trang Tổng quan");
        return view;
    }
    throw one::Error(L"Không có màn hình lõi '" + request.navKey + L"'");
}

void CMainFrame::OpenModuleView(const std::wstring& moduleId, const one::ViewRequest& request)
{
    const bool isCore = moduleId == one::kCoreModuleId;
    std::wstring navKey = request.navKey;
    if (isCore && navKey.empty())
        navKey = kDashboardKey;

    const std::wstring key = CModuleChildFrame::MakeKey(moduleId, navKey);
    for (CModuleChildFrame* c : m_children) {
        if (c->Key() == key) {
            MDIActivate(c);
            if (!request.args.is_null() && c->View())
                c->View()->Navigate(request);
            return;
        }
    }

    one::IModule* module = nullptr;
    HICON icon = m_appIcon16;
    if (!isCore) {
        one::ModuleEntry* e = m_core.Modules().FindActive(moduleId);
        if (!e) {
            SetStatusText(L"Module '" + moduleId + L"' không khả dụng (đã tắt hoặc bị lỗi).");
            return;
        }
        module = e->module.get();
        if (e->icon16)
            icon = e->icon16;
    }

    m_core.Ui().RunGuarded(L"mở màn hình", [&] {
        auto* frame = new CModuleChildFrame(moduleId, navKey, icon);
        // Khung MDI tự hủy (delete this) trong PostNcDestroy, kể cả khi Create thất bại.
        // Ở chế độ MDI tab, khung con không có caption/viền: MFC đặt nó lấp đầy vùng của nhóm tab.
        if (!frame->Create(nullptr, L"", WS_CHILD | WS_OVERLAPPED | WS_CLIPCHILDREN, rectDefault, this))
            throw one::Error(L"Không tạo được tab mới");

        try {
            one::ViewRequest req = request;
            req.navKey = navKey;
            std::unique_ptr<one::IModuleView> view =
                module ? module->CreateView(frame, req) : CreateCoreView(req, frame);
            if (!view || !view->GetWnd() || !view->GetWnd()->GetSafeHwnd())
                throw one::Error(L"Module không tạo được giao diện");
            frame->AttachView(std::move(view));
        } catch (...) {
            frame->DestroyWindow();
            throw;
        }

        frame->onActivated = [this](CModuleChildFrame* c) { OnChildActivated(c); };
        frame->onDestroyed = [this](CModuleChildFrame* c) { OnChildDestroyed(c); };
        m_children.push_back(frame);
        frame->ActivateFrame(SW_SHOWNORMAL);
        frame->SetWindowPos(nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        MDIActivate(frame);
        frame->RefreshTitle();   // lúc này khung đã hiện -> MFC thêm tab và co giãn khung theo nhóm tab
        OnChildActivated(frame);
    });
}

void CMainFrame::CloseModuleViews(const std::wstring& moduleId)
{
    const auto children = m_children;
    for (CModuleChildFrame* c : children)
        if (c->ModuleId() == moduleId)
            c->MDIDestroy();
}

void CMainFrame::ReloadAllViews()
{
    for (CModuleChildFrame* c : m_children)
        if (c->View())
            c->View()->Reload();
}

void CMainFrame::OnChildActivated(CModuleChildFrame* child)
{
    if (m_wndStatusBar.GetSafeHwnd() && child->View())
        m_wndStatusBar.SetPaneText(1, child->View()->GetTitle().c_str());
}

void CMainFrame::OnChildDestroyed(CModuleChildFrame* child)
{
    m_children.erase(std::remove(m_children.begin(), m_children.end(), child), m_children.end());
    if (m_children.empty() && m_wndStatusBar.GetSafeHwnd())
        m_wndStatusBar.SetPaneText(1, L"");
}

// ---------------------------------------------------------------------------
// IShell còn lại
// ---------------------------------------------------------------------------

void CMainFrame::RefreshNavigation()
{
    if (m_wndNav.GetSafeHwnd())
        m_wndNav.Rebuild(m_core);
}

void CMainFrame::SetStatusText(std::wstring_view text)
{
    if (m_wndStatusBar.GetSafeHwnd())
        m_wndStatusBar.SetPaneText(0, std::wstring(text).c_str());
}

void CMainFrame::ShowNotification(std::wstring_view title, std::wstring_view text, one::NotifyLevel level,
                                  const std::optional<one::OpenTarget>& onClick)
{
    SetStatusText(std::wstring(title) + L": " + std::wstring(text));
    bool enabled = true;
    try {
        enabled = m_core.CoreSettings().GetBool("general.notifications", true);
    } catch (...) {
    }
    if (!enabled)
        return;
    if (!m_trayAdded) {
        if (level != one::NotifyLevel::Info)
            ::MessageBeep(level == one::NotifyLevel::Error ? MB_ICONERROR : MB_ICONWARNING);
        return;
    }
    m_balloonTarget = onClick;
    NOTIFYICONDATAW nid = m_nid;
    nid.uFlags = NIF_INFO;
    wcsncpy_s(nid.szInfoTitle, std::wstring(title).c_str(), _TRUNCATE);
    wcsncpy_s(nid.szInfo, std::wstring(text).c_str(), _TRUNCATE);
    nid.dwInfoFlags = level == one::NotifyLevel::Error   ? NIIF_ERROR
                    : level == one::NotifyLevel::Warning ? NIIF_WARNING
                                                         : NIIF_INFO;
    ::Shell_NotifyIconW(NIM_MODIFY, &nid);
}

LRESULT CMainFrame::OnPostedEvent(WPARAM, LPARAM)
{
    m_core.Bus().DispatchPosted();
    return 0;
}

// ---------------------------------------------------------------------------
// Phiên làm việc: nhớ các tab đang mở
// ---------------------------------------------------------------------------

// Không còn khôi phục các tab đã mở: mỗi lần chạy chỉ mở "Tổng quan" cho nhẹ (mở hết các module lúc khởi động rất nặng).
// SaveSession xóa danh sách tab cũ (nếu có) để thanh tab biến mất khi thoát.
void CMainFrame::SaveSession()
{
    try {
        m_core.CoreSettings().SetJson("session.openTabs", one::Json::array());
        m_core.CoreSettings().SetString("session.activeTab", L"");
    } catch (const std::exception& e) {
        m_core.Log().Warn(L"Không xóa được danh sách tab: " + one::WhatW(e));
    }
}

void CMainFrame::RestoreSession()
{
    OpenModuleView(one::kCoreModuleId, { kDashboardKey, {} });
}

// ---------------------------------------------------------------------------
// Đóng ứng dụng
// ---------------------------------------------------------------------------

void CMainFrame::OnClose()
{
    // Đóng cửa sổ = thu xuống khay (nếu bật); thoát thật qua Tệp > Thoát hoặc menu khay.
    bool toTray = false;
    try {
        toTray = !m_exiting;   // đóng cửa sổ = thu xuống biểu tượng ở góc; thoát thật qua Tệp > Thoát
    } catch (...) {
    }
    if (toTray) {
        SaveSession();
        ShowWindow(SW_HIDE);
        ShowCornerBadge();
        bool hinted = true;
        try {
            hinted = m_core.CoreSettings().GetBool("state.trayHintShown", false);
            if (!hinted)
                m_core.CoreSettings().SetBool("state.trayHintShown", true);
        } catch (...) {
        }
        if (!hinted)
            ShowNotification(L"OneSelf vẫn đang chạy ngầm",
                             L"Nhắc nhở vẫn sẽ hiện đúng giờ. Nhấp đúp biểu tượng ở khay để mở lại; "
                             L"chuột phải > Thoát để tắt hẳn.",
                             one::NotifyLevel::Info, std::nullopt);
        return;
    }

    const auto children = m_children;
    for (CModuleChildFrame* c : children) {
        if (!c->QueryClose()) {
            MDIActivate(c);
            return;
        }
    }
    m_badge.HideBadge();
    SaveSession();
    m_core.Bus().Publish({ "core.app.closing", one::kCoreModuleId, one::Json::object() });
    KillTimer(kTickTimer);
    RemoveTrayIcon();
    CMDIFrameWndEx::OnClose();
}

void CMainFrame::OnDestroy()
{
    ::RemovePropW(m_hWnd, kInstanceProp);
    RemoveTrayIcon();
    m_core.AttachShell(nullptr);
    CMDIFrameWndEx::OnDestroy();
}

// ---------------------------------------------------------------------------
// Lệnh menu
// ---------------------------------------------------------------------------

void CMainFrame::OnViewDashboard()
{
    OpenModuleView(one::kCoreModuleId, { kDashboardKey, {} });
}

void CMainFrame::OnViewNavPane()
{
    ShowPane(&m_wndNav, !m_wndNav.IsVisible(), FALSE, TRUE);
    RecalcLayout();
}

void CMainFrame::OnUpdateViewNavPane(CCmdUI* pCmdUI)
{
    pCmdUI->SetCheck(m_wndNav.IsVisible());
}

void CMainFrame::OnToolsSettings()
{
    CSettingsSheet sheet(m_core, this);
    sheet.DoModal();
}

void CMainFrame::OnToolsTelegram()
{
    CTelegramDlg dlg(this, m_core);
    dlg.Run();
}

LRESULT CMainFrame::OnTelegramMessage(WPARAM, LPARAM)
{
    m_core.Ui().RunGuarded(L"xử lý tin nhắn Telegram", [&] { m_core.Telegram().Drain(); });
    return 0;
}

void CMainFrame::OnHelpOpenDataDir()
{
    ::ShellExecuteW(m_hWnd, L"open", m_core.Paths().dataDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void CMainFrame::OnHelpOpenLogDir()
{
    ::ShellExecuteW(m_hWnd, L"open", m_core.Paths().logDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void CMainFrame::OnWindowCloseTab()
{
    if (CMDIChildWnd* active = MDIGetActive())
        active->SendMessage(WM_CLOSE);
}

void CMainFrame::OnUpdateWindowCloseTab(CCmdUI* pCmdUI)
{
    pCmdUI->Enable(!m_children.empty());
}

// ---------------------------------------------------------------------------
// Khay hệ thống, việc định kỳ
// ---------------------------------------------------------------------------

void CMainFrame::AddTrayIcon()
{
    if (!m_trayIcon)
        m_trayIcon = static_cast<HICON>(::LoadImageW(AfxGetResourceHandle(), MAKEINTRESOURCEW(IDR_MAINFRAME),
                                                     IMAGE_ICON, ::GetSystemMetrics(SM_CXSMICON),
                                                     ::GetSystemMetrics(SM_CYSMICON), 0));
    m_nid = NOTIFYICONDATAW{};
    m_nid.cbSize = sizeof(m_nid);
    m_nid.hWnd = m_hWnd;
    m_nid.uID = 1;
    m_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    m_nid.uCallbackMessage = WM_TRAYICON;
    m_nid.hIcon = m_trayIcon;
    wcscpy_s(m_nid.szTip, L"OneSelf");
    m_trayAdded = ::Shell_NotifyIconW(NIM_ADD, &m_nid) != FALSE;
    if (m_trayAdded) {
        m_nid.uVersion = NOTIFYICON_VERSION_4;
        ::Shell_NotifyIconW(NIM_SETVERSION, &m_nid);
    }
}

void CMainFrame::RemoveTrayIcon()
{
    if (!m_trayAdded)
        return;
    ::Shell_NotifyIconW(NIM_DELETE, &m_nid);
    m_trayAdded = false;
}

LRESULT CMainFrame::OnTaskbarCreated(WPARAM, LPARAM)
{
    // Explorer khởi động lại -> biểu tượng khay bị mất, thêm lại.
    m_trayAdded = false;
    AddTrayIcon();
    return 0;
}

void CMainFrame::ShowFromTray()
{
    // Mở lại từ biểu tượng / khay cần mã PIN (lần đầu: đặt PIN). Sai hoặc hủy thì cửa sổ vẫn ẩn, biểu tượng ở lại.
    const bool hidden = !IsWindowVisible() || IsIconic();
    if (hidden && !RequirePin())
        return;
    m_badge.HideBadge();   // mở ứng dụng thì ẩn biểu tượng (vị trí được nhớ lại khi ẩn)
    CCornerBadge::SetHiddenState(false);
    DisableCloseButton();
    if (hidden)
        ShowWindow(SW_SHOWMAXIMIZED);   // mở lại: phóng to toàn màn hình
    SetForegroundWindow();
}

// Khởi động cùng Windows: không hiện cửa sổ nào, chỉ một biểu tượng nhỏ ở góc màn hình (và biểu tượng khay).
// Bấm vào biểu tượng mới mở ứng dụng.
void CMainFrame::ShowCornerBadge()
{
    m_badge.SetOpenHandler([this] { ShowFromTray(); });
    m_badge.SetExitHandler([this] { ExitApp(); });
    m_badge.SetChangePinHandler([this] { ChangePin(); });
    m_badge.ShowAtCorner();
}

void CMainFrame::OnTrayOpen()
{
    ShowFromTray();
}

LRESULT CMainFrame::OnTrayIcon(WPARAM, LPARAM lParam)
{
    switch (LOWORD(lParam)) {
    case NIN_SELECT:
    case NIN_KEYSELECT:
    case WM_LBUTTONDBLCLK:
        ShowFromTray();
        break;
    case NIN_BALLOONUSERCLICK: {
        ShowFromTray();
        auto target = m_balloonTarget;
        m_balloonTarget.reset();
        if (target)
            OpenModuleView(target->moduleId, target->request);
        break;
    }
    case WM_CONTEXTMENU: {
        CMenu menu;
        menu.CreatePopupMenu();
        menu.AppendMenuW(MF_STRING, ID_TRAY_OPEN, L"Mở OneSelf");
        menu.SetDefaultItem(ID_TRAY_OPEN);
        menu.AppendMenuW(MF_STRING, ID_APP_CHANGE_PIN, L"Đổi mã PIN...");
        menu.AppendMenuW(MF_SEPARATOR);
        menu.AppendMenuW(MF_STRING, ID_APP_EXIT, L"Thoát OneSelf");
        CPoint pt;
        ::GetCursorPos(&pt);
        SetForegroundWindow();
        const UINT cmd = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, this);
        PostMessage(WM_NULL);
        if (cmd)
            PostMessage(WM_COMMAND, cmd);
        break;
    }
    default:
        break;
    }
    return 0;
}

void CMainFrame::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == kTickTimer || nIDEvent == kFirstTickTimer) {
        if (nIDEvent == kFirstTickTimer)
            KillTimer(kFirstTickTimer);
        m_core.Tick();
        if (IsWindowVisible() && !IsIconic())
            m_badge.HideBadge();
        return;
    }
    CMDIFrameWndEx::OnTimer(nIDEvent);
}

BOOL CMainFrame::OnQueryEndSession()
{
    m_exiting = true;   // Windows tắt máy/đăng xuất: thoát thật, không thu xuống khay
    return CMDIFrameWndEx::OnQueryEndSession();
}

BOOL CMainFrame::OnCommand(WPARAM wParam, LPARAM lParam)
{
    // Thoát thật (menu Tệp/khay) phải đi qua ExitApp trước khi CWinApp tự gửi WM_CLOSE (sẽ chỉ thu xuống khay).
    if (LOWORD(wParam) == ID_APP_EXIT) {
        ExitApp();
        return TRUE;
    }
    return CMDIFrameWndEx::OnCommand(wParam, lParam);
}

// Nút "-" (thu nhỏ) và nút đóng đều thu cửa sổ xuống biểu tượng nhỏ ở góc màn hình; bấm biểu tượng thì mở lại toàn màn hình.
void CMainFrame::OnSysCommand(UINT nID, LPARAM lParam)
{
    const UINT cmd = nID & 0xFFF0;
    if (!m_exiting && (cmd == SC_MINIMIZE || cmd == SC_CLOSE)) {
        HideToBadge();
        return;
    }
    CMDIFrameWndEx::OnSysCommand(nID, lParam);
}

bool CMainFrame::RequirePin()
{
    return CPinDlg::Gate(m_core.CoreSettings());
}

void CMainFrame::ChangePin()
{
    static bool busy = false;
    if (busy)
        return;
    busy = true;
    try {
        one::PinLock pin(m_core.CoreSettings());
        bool proceed = true;
        if (pin.HasPin()) {
            CPinDlg oldDlg(nullptr, CPinDlg::Mode::Enter, [&](const std::wstring& p) { return pin.Verify(p); }, L"Nhập mã PIN hiện tại để đổi.");
            proceed = oldDlg.Run() == IDOK;
        }
        if (proceed) {
            CPinDlg dlg(nullptr, CPinDlg::Mode::Create, {}, L"Đặt mã PIN mới (chỉ gồm 4 đến 8 chữ số).");
            if (dlg.Run() == IDOK) {
                pin.SetPin(dlg.Pin());
                AfxMessageBox(L"Đã đổi mã PIN.", MB_ICONINFORMATION);
            }
        }
    } catch (const std::exception& ex) {
        AfxMessageBox(one::WhatW(ex).c_str(), MB_ICONWARNING);
    }
    busy = false;
}

void CMainFrame::HideToBadge()
{
    try {
        SaveSession();
    } catch (...) {
    }
    ShowWindow(SW_HIDE);
    ShowCornerBadge();
    CCornerBadge::SetHiddenState(true);
}

void CMainFrame::DisableCloseButton()
{
    if (CMenu* sys = GetSystemMenu(FALSE))
        sys->EnableMenuItem(SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
}

void CMainFrame::ExitApp()
{
    m_exiting = true;
    // Lưu HWND trước: nếu đóng thành công, khung tự hủy (delete this) trong lúc xử lý WM_CLOSE.
    const HWND self = m_hWnd;
    ::SendMessageW(self, WM_CLOSE, 0, 0);
    if (::IsWindow(self))
        m_exiting = false;   // người dùng hủy (tab còn dữ liệu chưa lưu) -> đối tượng vẫn còn
}

void CMainFrame::OnAppExit()
{
    ExitApp();
}

// ---------------------------------------------------------------------------
// Sao lưu / khôi phục / CSV
// ---------------------------------------------------------------------------

void CMainFrame::OnFileBackup()
{
    const std::wstring defName = L"oneself-backup-" + one::NowStamp() + L".db";
    CFileDialog fd(FALSE, L"db", defName.c_str(), OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY,
                   L"CSDL OneSelf (*.db)|*.db||", this);
    if (fd.DoModal() != IDOK)
        return;
    const std::wstring path = fd.GetPathName().GetString();
    m_core.Ui().RunGuarded(L"sao lưu CSDL", [&] {
        m_core.BackupNow(path);
        SetStatusText(L"Đã sao lưu CSDL ra " + path);
    });
}

void CMainFrame::OnFileRestore()
{
    CFileDialog fd(TRUE, L"db", nullptr, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
                   L"CSDL OneSelf (*.db)|*.db|Mọi file (*.*)|*.*||", this);
    fd.m_ofn.lpstrInitialDir = m_core.Paths().backupDir.c_str();
    if (fd.DoModal() != IDOK)
        return;
    const std::wstring path = fd.GetPathName().GetString();
    const std::wstring msg =
        L"Khôi phục sẽ THAY TOÀN BỘ dữ liệu hiện tại bằng bản sao lưu:\n" + path +
        L"\n\nDữ liệu hiện tại vẫn được giữ lại trong thư mục backups (before-restore-...).\n"
        L"OneSelf sẽ khởi động lại ngay sau khi xác nhận.\n\nTiếp tục khôi phục?";
    if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    if (!m_core.Ui().RunGuarded(L"khôi phục CSDL", [&] { m_core.ScheduleRestore(path); }))
        return;
    theApp.RequestRestart();
    ExitApp();
}

// ---------------------------------------------------------------------------
// Đồng bộ đám mây
// ---------------------------------------------------------------------------

LRESULT CMainFrame::OnCloudDone(WPARAM, LPARAM)
{
    m_core.Ui().RunGuarded(L"ghi kết quả đồng bộ", [&] { m_core.Cloud().OnWorkerDone(); });
    return 0;
}

void CMainFrame::OnFileCloudSync()
{
    if (m_core.Cloud().LoadConfig().uri.empty()) {
        AfxMessageBox(L"Chưa cấu hình đồng bộ đám mây.\nVào Công cụ > Cài đặt > Đồng bộ đám mây, bấm \"Nạp từ file .env...\".",
                      MB_ICONINFORMATION);
        return;
    }
    m_core.Ui().RunGuarded(L"đồng bộ đám mây", [&] {
        if (!m_core.Cloud().StartSync(true))
            throw one::Error(L"Đang có một lần đồng bộ chạy dở, đợi xong rồi thử lại.");
        SetStatusText(L"Đang đồng bộ lên đám mây...");
    });
}

namespace {
class CCloudPickDlg : public CDialogEx {
public:
    CCloudPickDlg(std::vector<one::CloudBackupInfo> items, CWnd* parent)
        : CDialogEx(IDD_CLOUD_PICK, parent), m_items(std::move(items)) {}
    std::wstring selected;

protected:
    BOOL OnInitDialog() override
    {
        CDialogEx::OnInitDialog();
        auto* l = static_cast<CListCtrl*>(GetDlgItem(IDC_CLOUD_LIST));
        l->SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        l->InsertColumn(0, L"Bản", LVCFMT_LEFT, 120);
        l->InsertColumn(1, L"Lưu lúc", LVCFMT_LEFT, 120);
        l->InsertColumn(2, L"Máy", LVCFMT_LEFT, 110);
        l->InsertColumn(3, L"Dung lượng", LVCFMT_RIGHT, 70);
        for (int i = 0; i < static_cast<int>(m_items.size()); ++i) {
            const auto& b = m_items[static_cast<size_t>(i)];
            l->InsertItem(i, b.id == L"latest" ? L"Mới nhất" : b.id.c_str());
            std::wstring at = b.savedAt.size() >= 16 ? b.savedAt.substr(0, 10) + L" " + b.savedAt.substr(11, 5) : b.savedAt;
            l->SetItemText(i, 1, at.c_str());
            l->SetItemText(i, 2, b.device.c_str());
            wchar_t kb[32];
            swprintf_s(kb, L"%.1f KB", b.bytes / 1024.0);
            l->SetItemText(i, 3, kb);
        }
        if (!m_items.empty())
            l->SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        return TRUE;
    }
    void OnOK() override
    {
        auto* l = static_cast<CListCtrl*>(GetDlgItem(IDC_CLOUD_LIST));
        const int sel = l->GetNextItem(-1, LVNI_SELECTED);
        if (sel < 0)
            return;
        selected = m_items[static_cast<size_t>(sel)].id;
        CDialogEx::OnOK();
    }

private:
    std::vector<one::CloudBackupInfo> m_items;
};
} // namespace

void CMainFrame::OnFileCloudRestore()
{
    if (m_core.Cloud().LoadConfig().uri.empty()) {
        AfxMessageBox(L"Chưa cấu hình đồng bộ đám mây.\nVào Công cụ > Cài đặt > Đồng bộ đám mây.", MB_ICONINFORMATION);
        return;
    }
    std::vector<one::CloudBackupInfo> items;
    {
        CWaitCursor wait;
        if (!m_core.Ui().RunGuarded(L"lấy danh sách bản sao lưu trên đám mây", [&] { items = m_core.Cloud().ListBackups(60); }))
            return;
    }
    if (items.empty()) {
        AfxMessageBox(L"Trên đám mây chưa có bản sao lưu nào.", MB_ICONINFORMATION);
        return;
    }
    CCloudPickDlg pick(std::move(items), this);
    if (pick.DoModal() != IDOK)
        return;
    one::ImportFile file;
    {
        CWaitCursor wait;
        if (!m_core.Ui().RunGuarded(L"tải dữ liệu từ đám mây", [&] {
                const one::Json data = m_core.Cloud().Download(pick.selected);
                const std::wstring tmp = m_core.Paths().backupDir + L"\\cloud-" + pick.selected + L".json";
                one::JsonPortService::WriteJsonFile(tmp, data);
                one::JsonPortService port(m_core);
                file = port.Load(tmp);
            }))
            return;
    }
    CImportDlg dlg(m_core, std::move(file), this);
    dlg.DoModal();
}

one::IModuleView* CMainFrame::ActiveView() const
{
    auto* child = dynamic_cast<CModuleChildFrame*>(const_cast<CMainFrame*>(this)->MDIGetActive());
    return child ? child->View() : nullptr;
}

void CMainFrame::OnUpdateToolsExportCsv(CCmdUI* pCmdUI)
{
    one::IModuleView* v = ActiveView();
    pCmdUI->Enable(v && v->GetExportTable() != nullptr);
}

void CMainFrame::OnToolsExportCsv()
{
    one::IModuleView* v = ActiveView();
    one::ITableSource* src = v ? v->GetExportTable() : nullptr;
    if (!src) {
        AfxMessageBox(L"Màn hình hiện tại không có bảng để xuất CSV.", MB_ICONINFORMATION);
        return;
    }
    one::TableData table;
    if (!m_core.Ui().RunGuarded(L"lấy dữ liệu bảng", [&] { table = src->GetTable(); }))
        return;
    if (table.headers.empty()) {
        AfxMessageBox(L"Bảng hiện tại không có cột nào để xuất.", MB_ICONINFORMATION);
        return;
    }
    const std::wstring defName =
        SafeFileName((table.name.empty() ? std::wstring(L"bang") : table.name) + L"-" + one::Date::Today().ToIsoW()) + L".csv";
    CFileDialog fd(FALSE, L"csv", defName.c_str(), OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY,
                   L"CSV (*.csv)|*.csv||", this);
    if (fd.DoModal() != IDOK)
        return;
    const std::wstring path = fd.GetPathName().GetString();
    m_core.Ui().RunGuarded(L"ghi file CSV", [&] {
        std::wstring text;
        auto line = [&](const std::vector<std::wstring>& cells) {
            for (size_t i = 0; i < cells.size(); ++i) {
                if (i)
                    text += L',';
                text += CsvEscape(cells[i]);
            }
            text += L"\r\n";
        };
        line(table.headers);
        for (const auto& r : table.rows)
            line(r);
        const std::string utf8 = one::ToUtf8(text);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out)
            throw one::Error(L"Không mở được file để ghi: " + path);
        out.write("\xEF\xBB\xBF", 3);   // BOM để Excel đọc đúng tiếng Việt
        out.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
        if (!out)
            throw one::Error(L"Ghi file thất bại: " + path);
        SetStatusText(L"Đã xuất " + std::to_wstring(table.rows.size()) + L" dòng ra " + path);
    });
}

void CMainFrame::OnWindowCloseAll()
{
    const auto children = m_children;
    for (CModuleChildFrame* c : children)
        c->SendMessage(WM_CLOSE);
}
