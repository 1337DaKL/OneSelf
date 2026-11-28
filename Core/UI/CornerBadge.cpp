#include "pch.h"
#include "CornerBadge.h"
#include "Resource.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace {
constexpr UINT kCmdOpen = 1;
constexpr UINT kCmdHide = 2;
}

BEGIN_MESSAGE_MAP(CCornerBadge, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_LBUTTONUP()
    ON_WM_RBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_MOUSEACTIVATE()
END_MESSAGE_MAP()

void CCornerBadge::ShowAtCorner()
{
    HDC screen = ::GetDC(nullptr);
    const int dpi = ::GetDeviceCaps(screen, LOGPIXELSX);
    ::ReleaseDC(nullptr, screen);
    const int size = ::MulDiv(60, dpi, 96);
    const int margin = ::MulDiv(16, dpi, 96);

    RECT work{};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int x = work.right - size - margin;
    const int y = work.bottom - size - margin;

    if (!GetSafeHwnd()) {
        const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursorW(nullptr, IDC_HAND), nullptr, nullptr);
        if (!CreateEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls, L"OneSelf", WS_POPUP,
                      CRect(x, y, x + size, y + size), nullptr, 0))
            return;
        m_icon = static_cast<HICON>(::LoadImageW(AfxGetResourceHandle(), MAKEINTRESOURCEW(IDR_MAINFRAME), IMAGE_ICON,
                                                 ::MulDiv(32, dpi, 96), ::MulDiv(32, dpi, 96), 0));
        SetWindowRgn(::CreateEllipticRgn(0, 0, size + 1, size + 1), TRUE);
    }
    SetWindowPos(&wndTopMost, x, y, size, size, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void CCornerBadge::HideBadge()
{
    if (GetSafeHwnd()) {
        ShowWindow(SW_HIDE);
        DestroyWindow();
    }
    if (m_icon) {
        ::DestroyIcon(m_icon);
        m_icon = nullptr;
    }
}

void CCornerBadge::OnPaint()
{
    CPaintDC dc(this);
    CRect rc;
    GetClientRect(rc);
    CMemDC mem(dc, rc);
    CDC& d = mem.GetDC();
    d.FillSolidRect(rc, m_hot ? RGB(238, 116, 63) : RGB(40, 42, 48));
    CRect ring = rc;
    ring.DeflateRect(2, 2);
    CPen pen(PS_SOLID, 2, RGB(238, 116, 63));
    CPen* old = d.SelectObject(&pen);
    d.SelectStockObject(NULL_BRUSH);
    d.Ellipse(ring);
    d.SelectObject(old);
    if (m_icon) {
        ICONINFO ii{};
        int iw = 32;
        if (::GetIconInfo(m_icon, &ii)) {
            BITMAP bm{};
            ::GetObject(ii.hbmColor ? ii.hbmColor : ii.hbmMask, sizeof(bm), &bm);
            iw = bm.bmWidth;
            if (ii.hbmColor) ::DeleteObject(ii.hbmColor);
            if (ii.hbmMask) ::DeleteObject(ii.hbmMask);
        }
        ::DrawIconEx(d.GetSafeHdc(), (rc.Width() - iw) / 2, (rc.Height() - iw) / 2, m_icon, iw, iw, 0, nullptr, DI_NORMAL);
    }
}

void CCornerBadge::OnMouseMove(UINT, CPoint)
{
    if (!m_tracking) {
        TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, m_hWnd, 0 };
        ::TrackMouseEvent(&t);
        m_tracking = true;
    }
    if (!m_hot) {
        m_hot = true;
        Invalidate(FALSE);
    }
}

void CCornerBadge::OnMouseLeave()
{
    m_tracking = false;
    m_hot = false;
    Invalidate(FALSE);
}

void CCornerBadge::OnLButtonUp(UINT, CPoint)
{
    if (m_open)
        m_open();
}

void CCornerBadge::OnRButtonUp(UINT, CPoint pt)
{
    CMenu menu;
    menu.CreatePopupMenu();
    menu.AppendMenuW(MF_STRING, kCmdOpen, L"Mở OneSelf");
    menu.AppendMenuW(MF_STRING, kCmdHide, L"Ẩn biểu tượng này");
    ClientToScreen(&pt);
    const UINT cmd = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_RIGHTALIGN, pt.x, pt.y, this);
    if (cmd == kCmdOpen && m_open)
        m_open();
    else if (cmd == kCmdHide)
        PostMessageW(WM_CLOSE);   // WM_CLOSE -> DestroyWindow mặc định
}
