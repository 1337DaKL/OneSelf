#include "pch.h"
#include "ModuleChildFrm.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

IMPLEMENT_DYNAMIC(CModuleChildFrame, CMDIChildWndEx)

BEGIN_MESSAGE_MAP(CModuleChildFrame, CMDIChildWndEx)
    ON_WM_CLOSE()
    ON_WM_DESTROY()
    ON_WM_SETFOCUS()
    ON_WM_MDIACTIVATE()
END_MESSAGE_MAP()

CModuleChildFrame::CModuleChildFrame(std::wstring moduleId, std::wstring navKey, HICON icon)
    : m_moduleId(std::move(moduleId)), m_navKey(std::move(navKey)), m_icon(icon)
{
}

CModuleChildFrame::~CModuleChildFrame() = default;

void CModuleChildFrame::AttachView(std::unique_ptr<one::IModuleView> view)
{
    m_view = std::move(view);
    CWnd* wnd = m_view->GetWnd();
    // RecalcLayout của CFrameWnd tự co giãn cửa sổ con có ID AFX_IDW_PANE_FIRST theo vùng client.
    wnd->SetDlgCtrlID(AFX_IDW_PANE_FIRST);
    RefreshTitle();
    RecalcLayout();
}

void CModuleChildFrame::RefreshTitle()
{
    if (!m_view)
        return;
    const std::wstring title = m_view->GetTitle();
    SetTitle(title.c_str());          // m_strTitle, để OnUpdateFrameTitle của MFC không xóa tiêu đề
    SetWindowTextW(title.c_str());    // OnSetText -> MFC cập nhật thanh tab
}

bool CModuleChildFrame::QueryClose()
{
    return !m_view || m_view->CanClose();
}

BOOL CModuleChildFrame::OnCmdMsg(UINT nID, int nCode, void* pExtra, AFX_CMDHANDLERINFO* pHandlerInfo)
{
    if (m_view) {
        CWnd* wnd = m_view->GetWnd();
        if (wnd && wnd->GetSafeHwnd() && wnd->OnCmdMsg(nID, nCode, pExtra, pHandlerInfo))
            return TRUE;
    }
    return CMDIChildWndEx::OnCmdMsg(nID, nCode, pExtra, pHandlerInfo);
}

void CModuleChildFrame::OnClose()
{
    if (!QueryClose())
        return;
    CMDIChildWndEx::OnClose();
}

void CModuleChildFrame::OnDestroy()
{
    if (onDestroyed)
        onDestroyed(this);
    CMDIChildWndEx::OnDestroy();
}

void CModuleChildFrame::OnSetFocus(CWnd* pOldWnd)
{
    CMDIChildWndEx::OnSetFocus(pOldWnd);
    if (m_view && m_view->GetWnd() && m_view->GetWnd()->GetSafeHwnd())
        m_view->GetWnd()->SetFocus();
}

void CModuleChildFrame::OnMDIActivate(BOOL bActivate, CWnd* pActivateWnd, CWnd* pDeactivateWnd)
{
    CMDIChildWndEx::OnMDIActivate(bActivate, pActivateWnd, pDeactivateWnd);
    if (bActivate && pActivateWnd == this) {
        if (onActivated)
            onActivated(this);
        if (m_view)
            m_view->OnActivated();
    }
}
