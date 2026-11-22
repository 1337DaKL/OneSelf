#include "pch.h"
#include "Modules/Focus/FocusAlert.h"

namespace focus {

BEGIN_MESSAGE_MAP(CFocusAlert, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEACTIVATE()
    ON_WM_SETCURSOR()
END_MESSAGE_MAP()

namespace {
const COLORREF kBg = RGB(255, 255, 255);
const COLORREF kBand = RGB(232, 90, 40);
const COLORREF kHead = RGB(176, 52, 14);
const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
} // namespace

BOOL CFocusAlert::CreateAlert(const std::wstring& heading, const std::wstring& body, const std::wstring& detail)
{
    m_headText = heading;
    m_bodyText = body;
    m_detailText = detail;

    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_small.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 17 / 10;
    m_body.CreateFontIndirectW(&lf);
    lf.lfWeight = FW_BOLD;
    m_btn.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 24 / 10;
    lf.lfWeight = FW_BOLD;
    m_head.CreateFontIndirectW(&lf);

    // Kích thước theo màn hình chính; đặt giữa vùng làm việc.
    RECT work{};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int w = (std::min)(640, static_cast<int>(work.right - work.left) - 40);
    const int h = 360;
    const int cx = (work.left + work.right) / 2, cy = (work.top + work.bottom) / 2;
    const CRect rc(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2);
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW), nullptr);
    if (!CreateEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls, L"OneSelf", WS_POPUP | WS_BORDER, rc, nullptr, 0))
        return FALSE;
    ShowWindow(SW_SHOWNA);
    ::MessageBeep(MB_ICONEXCLAMATION);
    return TRUE;
}

CFocusAlert::Hit CFocusAlert::HitTestAt(CPoint pt) const
{
    if (m_studyRc.PtInRect(pt))
        return HitStudy;
    if (m_dismissRc.PtInRect(pt))
        return HitDismiss;
    return HitNone;
}

void CFocusAlert::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, kBg);
    dc.FillSolidRect(0, 0, rc.Width(), 10, kBand);
    dc.SetBkMode(TRANSPARENT);
    const int pad = 30;
    int y = 30;

    CFont* old = dc.SelectObject(&m_head);
    dc.SetTextColor(kHead);
    CRect r(pad, y, rc.Width() - pad, y + 50);
    dc.DrawTextW(m_headText.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    y += 62;

    dc.SelectObject(&m_body);
    dc.SetTextColor(kText);
    r.SetRect(pad, y, rc.Width() - pad, y + 120);
    dc.DrawTextW(m_bodyText.c_str(), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
    y += 120;

    dc.SelectObject(&m_small);
    dc.SetTextColor(kMuted);
    r.SetRect(pad, y, rc.Width() - pad, y + 24);
    dc.DrawTextW(m_detailText.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

    const int btnH = 50, by = rc.Height() - 26 - btnH;
    const int gap = 12;
    const int half = (rc.Width() - 2 * pad - gap) / 2;
    m_dismissRc.SetRect(pad, by, pad + half, by + btnH);
    m_studyRc.SetRect(m_dismissRc.right + gap, by, rc.Width() - pad, by + btnH);
    dc.SelectObject(&m_btn);
    dc.FillSolidRect(m_dismissRc, m_hover == HitDismiss ? RGB(236, 238, 241) : RGB(243, 244, 246));
    dc.SetTextColor(kText);
    dc.DrawTextW(L"Đã hiểu, quay lại việc chính", -1, &m_dismissRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    dc.FillSolidRect(m_studyRc, m_hover == HitStudy ? RGB(245, 115, 70) : kBand);
    dc.SetTextColor(RGB(255, 255, 255));
    dc.DrawTextW(L"Mở trang Học tập", -1, &m_studyRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    dc.SelectObject(old);
}

void CFocusAlert::OnMouseMove(UINT, CPoint pt)
{
    if (!m_tracking) {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, GetSafeHwnd(), 0 };
        ::TrackMouseEvent(&tme);
        m_tracking = true;
    }
    const Hit h = HitTestAt(pt);
    if (h != m_hover) {
        m_hover = h;
        Invalidate(FALSE);
    }
}

void CFocusAlert::OnMouseLeave()
{
    m_tracking = false;
    if (m_hover != HitNone) {
        m_hover = HitNone;
        Invalidate(FALSE);
    }
}

BOOL CFocusAlert::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
    CPoint pt;
    ::GetCursorPos(&pt);
    ScreenToClient(&pt);
    if (HitTestAt(pt) != HitNone) {
        ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
        return TRUE;
    }
    return CWnd::OnSetCursor(pWnd, nHitTest, message);
}

void CFocusAlert::OnLButtonUp(UINT, CPoint pt)
{
    switch (HitTestAt(pt)) {
    case HitDismiss:
        if (onDismiss)
            onDismiss();
        break;
    case HitStudy:
        if (onStudy)
            onStudy();
        break;
    default: break;
    }
}

} // namespace focus
