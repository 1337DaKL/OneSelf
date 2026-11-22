#include "pch.h"
#include "Core/UI/StartupPanel.h"
#include "Core/Services/DailyQuote.h"

namespace one {

BEGIN_MESSAGE_MAP(CStartupPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEACTIVATE()
    ON_WM_SETCURSOR()
END_MESSAGE_MAP()

namespace {

const COLORREF kBg = RGB(32, 33, 36);
const COLORREF kText = RGB(241, 243, 244);
const COLORREF kMuted = RGB(170, 176, 183);
const COLORREF kAccent = RGB(232, 113, 60);

const wchar_t* WeekdayName(int wday)   // 0 = Chủ nhật
{
    static const wchar_t* n[] = { L"Chủ nhật", L"Thứ hai", L"Thứ ba", L"Thứ tư", L"Thứ năm", L"Thứ sáu", L"Thứ bảy" };
    return n[wday % 7];
}

} // namespace

BOOL CStartupPanel::CreatePanel()
{
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_small.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 12 / 10;
    m_normal.CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 16 / 10;
    m_title.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 12 / 10;
    m_btn.CreateFontIndirectW(&lf);

    SYSTEMTIME st;
    ::GetLocalTime(&st);
    m_greeting = st.wHour < 12 ? L"Chào buổi sáng" : (st.wHour < 18 ? L"Chào buổi chiều" : L"Chào buổi tối");
    wchar_t buf[64];
    swprintf_s(buf, L"%s, %02d/%02d/%04d", WeekdayName(st.wDayOfWeek), st.wDay, st.wMonth, st.wYear);
    m_date = buf;
    const Quote& q = DailyQuote(Date(st.wYear, st.wMonth, st.wDay));
    m_quote = q.text;
    m_author = q.author ? q.author : L"";

    RECT work{};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int w = 360, h = 232;
    const CRect rc(work.right - w - 16, work.top + 16, work.right - 16, work.top + 16 + h);
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW), nullptr);
    if (!CreateEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls, L"OneSelf", WS_POPUP, rc, nullptr, 0))
        return FALSE;
    ShowWindow(SW_SHOWNA);
    return TRUE;
}

CStartupPanel::Hit CStartupPanel::HitTestAt(CPoint pt) const
{
    if (m_openRc.PtInRect(pt))
        return HitOpen;
    if (m_hideRc.PtInRect(pt))
        return HitHide;
    if (m_closeRc.PtInRect(pt))
        return HitClose;
    return HitNone;
}

void CStartupPanel::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, kBg);
    dc.FillSolidRect(0, 0, rc.Width(), 4, kAccent);
    dc.SetBkMode(TRANSPARENT);
    const int pad = 18;

    CFont* old = dc.SelectObject(&m_small);
    m_closeRc.SetRect(rc.Width() - 34, 10, rc.Width() - 8, 34);
    dc.SetTextColor(m_hover == HitClose ? kText : kMuted);
    dc.DrawTextW(L"×", -1, &m_closeRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    int y = 14;
    dc.SelectObject(&m_title);
    dc.SetTextColor(kText);
    CRect r(pad, y, rc.Width() - 40, y + 34);
    dc.DrawTextW(m_greeting.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    y += 36;
    dc.SelectObject(&m_small);
    dc.SetTextColor(kAccent);
    r.SetRect(pad, y, rc.Width() - pad, y + 20);
    dc.DrawTextW(m_date.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    y += 30;

    dc.SelectObject(&m_normal);
    dc.SetTextColor(kText);
    std::wstring q = L"“" + m_quote + L"”";
    r.SetRect(pad, y, rc.Width() - pad, y + 72);
    dc.DrawTextW(q.c_str(), -1, &r, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (!m_author.empty()) {
        dc.SelectObject(&m_small);
        dc.SetTextColor(kMuted);
        r.SetRect(pad, y + 72, rc.Width() - pad, y + 92);
        const std::wstring a = L"— " + m_author;
        dc.DrawTextW(a.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    // Hai nút: chính (mở toàn màn hình) và phụ (ẩn xuống khay)
    const int btnH = 38;
    const int by = rc.Height() - pad - btnH;
    m_hideRc.SetRect(rc.Width() - pad - 112, by, rc.Width() - pad, by + btnH);
    m_openRc.SetRect(pad, by, m_hideRc.left - 10, by + btnH);
    dc.SelectObject(&m_btn);
    dc.FillSolidRect(m_openRc, m_hover == HitOpen ? RGB(245, 135, 80) : kAccent);
    dc.SetTextColor(RGB(255, 255, 255));
    dc.DrawTextW(L"Mở toàn màn hình", -1, &m_openRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    dc.FillSolidRect(m_hideRc, m_hover == HitHide ? RGB(80, 84, 90) : RGB(60, 64, 67));
    dc.SetTextColor(kText);
    dc.DrawTextW(L"Ẩn", -1, &m_hideRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    dc.SelectObject(old);
}

void CStartupPanel::OnMouseMove(UINT, CPoint pt)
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

void CStartupPanel::OnMouseLeave()
{
    m_tracking = false;
    if (m_hover != HitNone) {
        m_hover = HitNone;
        Invalidate(FALSE);
    }
}

BOOL CStartupPanel::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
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

void CStartupPanel::OnLButtonUp(UINT, CPoint pt)
{
    switch (HitTestAt(pt)) {
    case HitOpen:
        if (onOpen)
            onOpen();
        break;
    case HitHide:
    case HitClose:
        if (onHide)
            onHide();
        break;
    default: break;
    }
}

} // namespace one
