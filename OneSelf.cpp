// OneSelf.cpp : khởi tạo ứng dụng.

#include "pch.h"
#include "Core/UI/PinDlg.h"
#include "framework.h"
#include "OneSelf.h"
#include "Core/UI/MessageDlg.h"
#include "MainFrm.h"
#include "Core/Services/Cloud/MongoClient.h"
#include "Core/Services/CrashHandler.h"
#include "Core/Sdk/Errors.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace {
// Tăng số này khi đổi menu / bố cục pane để MFC bỏ trạng thái giao diện cũ lưu trong registry.
constexpr int64_t kUiLayoutVersion = 1;
constexpr wchar_t kMutexName[] = L"Local\\OneSelf.SingleInstance";
}

// ---------------------------------------------------------------------------
// Hộp thoại Giới thiệu
// ---------------------------------------------------------------------------
class CAboutDlg : public CDialogEx {
public:
    CAboutDlg() : CDialogEx(IDD_ABOUTBOX) {}
protected:
    BOOL OnInitDialog() override
    {
        CDialogEx::OnInitDialog();
        SetDlgItemTextW(IDC_ABOUT_VERSION, L"OneSelf 0.1 — nền tảng quản lý cá nhân theo module");
        SetDlgItemTextW(IDC_ABOUT_DATADIR, (L"Dữ liệu: " + theApp.Core().Paths().dataDir).c_str());
        return TRUE;
    }
};

// ---------------------------------------------------------------------------
BEGIN_MESSAGE_MAP(COneSelfApp, CWinAppEx)
    ON_COMMAND(ID_APP_ABOUT, &COneSelfApp::OnAppAbout)
END_MESSAGE_MAP()

// Windows hiện mã AppID thô ("OneSelf.App.1") ở đầu thông báo nếu app chưa có tên hiển thị -> đăng ký tên "OneSelf" cho người dùng hiện tại.
static void RegisterToastIdentity()
{
    HKEY key = nullptr;
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\AppUserModelId\\OneSelf.App.1", 0, nullptr, 0, KEY_SET_VALUE,
                          nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    const wchar_t name[] = L"OneSelf - Quản lý bản thân";
    ::RegSetValueExW(key, L"DisplayName", 0, REG_SZ, reinterpret_cast<const BYTE*>(name), sizeof(name));
    wchar_t exe[MAX_PATH] = {};
    if (::GetModuleFileNameW(nullptr, exe, MAX_PATH)) {
        const std::wstring icon = std::wstring(exe) + L",0";
        ::RegSetValueExW(key, L"IconUri", 0, REG_SZ, reinterpret_cast<const BYTE*>(icon.c_str()),
                         static_cast<DWORD>((icon.size() + 1) * sizeof(wchar_t)));
    }
    ::RegCloseKey(key);
}

COneSelfApp::COneSelfApp()
{
    m_dwRestartManagerSupportFlags = AFX_RESTART_MANAGER_SUPPORT_RESTART;
    SetAppID(L"OneSelf.App.1");
    RegisterToastIdentity();
}

COneSelfApp theApp;

bool COneSelfApp::ActivateRunningInstance(ULONG_PTR instanceKey)
{
    struct Ctx {
        ULONG_PTR key;
        HWND      found;
    } ctx{ instanceKey, nullptr };
    ::EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        if (reinterpret_cast<ULONG_PTR>(::GetPropW(hwnd, CMainFrame::kInstanceProp)) == c->key) {
            c->found = hwnd;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    const HWND found = ctx.found;

    if (!found)
        return false;
    // Đang ẩn ở khay / thu nhỏ -> mở lại phóng to toàn màn hình.
    if (::IsIconic(found) || !::IsWindowVisible(found))
        ::ShowWindow(found, SW_SHOWMAXIMIZED);
    ::SetForegroundWindow(found);
    return true;
}

BOOL COneSelfApp::InitInstance()
{
    INITCOMMONCONTROLSEX initCtrls{ sizeof(initCtrls), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&initCtrls);

    CWinAppEx::InitInstance();

#ifdef _DEBUG
    // Tự kiểm thử thuật toán (dùng khi phát triển): OneSelf.exe /selftest -> %TEMP%\oneself-selftest.txt
    if (m_lpCmdLine && wcsstr(m_lpCmdLine, L"/selftest")) {
        std::wstring r;
        try {
            r = one::cloud::MongoClient::SelfTest();
        } catch (const std::exception& e) {
            r = one::WhatW(e);
        }
        wchar_t tmp[MAX_PATH];
        ::GetTempPathW(MAX_PATH, tmp);
        FILE* f = nullptr;
        if (_wfopen_s(&f, (std::wstring(tmp) + L"oneself-selftest.txt").c_str(), L"w, ccs=UTF-8") == 0 && f) {
            fputws(r.empty() ? L"OK" : r.c_str(), f);
            fclose(f);
        }
        return FALSE;
    }
#endif

    // ---- Chỉ chạy một bản
    // Mỗi thư mục dữ liệu chỉ một bản chạy (bản portable có thư mục riêng nên chạy song song được).
    const ULONG_PTR instanceKey = CMainFrame::InstanceKey(one::AppPaths::Resolve().dataDir);
    const std::wstring mutexName = std::wstring(kMutexName) + L"." + std::to_wstring(instanceKey);
    m_hInstanceMutex = ::CreateMutexW(nullptr, TRUE, mutexName.c_str());
    if (m_hInstanceMutex && ::GetLastError() == ERROR_ALREADY_EXISTS) {
        ActivateRunningInstance(instanceKey);
        return FALSE;
    }

    if (FAILED(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return FALSE;
    m_comInitialized = true;

    Gdiplus::GdiplusStartupInput gdiInput;
    if (Gdiplus::GdiplusStartup(&m_gdiplusToken, &gdiInput, nullptr) != Gdiplus::Ok)
        m_gdiplusToken = 0;

    EnableTaskbarInteraction(FALSE);
    // Registry chỉ dùng cho trạng thái giao diện MFC (vị trí pane...). Dữ liệu người dùng nằm trong SQLite.
    SetRegistryKey(L"OneSelf");
    InitContextMenuManager();
    InitKeyboardManager();
    InitTooltipManager();
    CMFCToolTipInfo ttParams;
    ttParams.m_bVislManagerTheme = TRUE;
    GetTooltipManager()->SetTooltipParams(AFX_TOOLTIP_TYPE_ALL, RUNTIME_CLASS(CMFCToolTipCtrl), &ttParams);
    CMFCVisualManager::SetDefaultManager(RUNTIME_CLASS(CMFCVisualManagerWindows7));

    // ---- Lõi: CSDL, migration, module
    std::wstring error;
    if (!m_core.Startup(error)) {
        const std::wstring msg = L"OneSelf không khởi động được.\n\n" + error;
        ::MessageBoxW(nullptr, msg.c_str(), L"OneSelf", MB_OK | MB_ICONERROR);
        return FALSE;
    }
    one::InstallCrashHandler(m_core.Paths().logDir);

    if (m_core.CoreSettings().GetInt("ui.layoutVersion", 0) != kUiLayoutVersion) {
        CleanState();
        m_core.CoreSettings().SetInt("ui.layoutVersion", kUiLayoutVersion);
    }

    // ---- Mở ứng dụng bằng tay: hỏi mã PIN ngay, trước khi dựng bất cứ cửa sổ nào. Khởi động cùng Windows (/tray) cũng hỏi PIN ngay; nhập đúng mới vào ứng dụng.
    const bool unlocked = CPinDlg::Gate(m_core.CoreSettings());

    // ---- Cửa sổ chính
    auto* frame = new CMainFrame(m_core);
    if (!frame->LoadFrame(IDR_MAINFRAME)) {
        delete frame;
        return FALSE;
    }
    m_pMainWnd = frame;
    m_core.AttachShell(frame);
    frame->OnCoreReady();

    if (!unlocked || CCornerBadge::WasHidden()) {   // chưa nhập đúng PIN, hoặc lần trước thoát khi đang ẩn: chỉ hiện biểu tượng nhỏ ở góc (đúng vị trí đã kéo tới)
        frame->ShowCornerBadge();
    } else {
        // Luôn mở phóng to toàn màn hình (trừ khi shortcut yêu cầu chạy thu nhỏ).
        const bool minimized = m_nCmdShow == SW_SHOWMINIMIZED || m_nCmdShow == SW_MINIMIZE ||
                               m_nCmdShow == SW_SHOWMINNOACTIVE || m_nCmdShow == SW_FORCEMINIMIZE;
        frame->ShowWindow(minimized ? m_nCmdShow : SW_SHOWMAXIMIZED);
        frame->UpdateWindow();
        CCornerBadge::SetHiddenState(false);
    }

    m_core.NotifyStarted();
    return TRUE;
}

int COneSelfApp::ExitInstance()
{
    m_core.Shutdown();
    if (m_gdiplusToken) {
        Gdiplus::GdiplusShutdown(m_gdiplusToken);
        m_gdiplusToken = 0;
    }
    if (m_hInstanceMutex) {
        ::ReleaseMutex(m_hInstanceMutex);
        ::CloseHandle(m_hInstanceMutex);
        m_hInstanceMutex = nullptr;
    }
    if (m_comInitialized) {
        ::CoUninitialize();
        m_comInitialized = false;
    }
    if (m_restartOnExit) {
        // Khôi phục CSDL: chạy lại chính mình (mutex đã nhả ở trên).
        wchar_t exe[MAX_PATH] = {};
        ::GetModuleFileNameW(nullptr, exe, MAX_PATH);
        ::ShellExecuteW(nullptr, L"open", exe, nullptr, nullptr, SW_SHOWNORMAL);
    }
    return CWinAppEx::ExitInstance();
}

void COneSelfApp::OnAppAbout()
{
    CAboutDlg dlg;
    dlg.DoModal();
}

int COneSelfApp::DoMessageBox(LPCTSTR lpszPrompt, UINT nType, UINT nIDPrompt)
{
    CWnd* owner = CWnd::GetActiveWindow();
    if (!owner)
        owner = AfxGetMainWnd();
    const int r = one::ShowBigMessage(owner, lpszPrompt, nType);
    return r != -1 ? r : CWinAppEx::DoMessageBox(lpszPrompt, nType, nIDPrompt);
}
