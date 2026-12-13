#include "pch.h"
#include "CornerBadge.h"
#include "Resource.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace {
constexpr BYTE kIdleAlpha = 150;   // hơi mờ khi không dùng
constexpr UINT kCmdOpen = 1;
constexpr UINT kCmdHide = 2;
constexpr UINT kCmdExit = 3;
constexpr UINT kCmdPin = 4;
}

BEGIN_MESSAGE_MAP(CCornerBadge, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_LBUTTONDOWN()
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

    const bool existed = GetSafeHwnd() != nullptr;
    RECT work{};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = work.right - size - margin;
    int y = work.bottom - size - margin;
    if (!GetSafeHwnd()) {   // vị trí đã kéo tới lần trước (nếu còn nằm trong màn hình)
        if (FILE* f = nullptr; _wfopen_s(&f, PosFile().c_str(), L"r") == 0 && f) {
            int sx = 0, sy = 0;
            if (fwscanf_s(f, L"%d %d", &sx, &sy) == 2) {
                const int vl = ::GetSystemMetrics(SM_XVIRTUALSCREEN), vt = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
                const int vr = vl + ::GetSystemMetrics(SM_CXVIRTUALSCREEN), vb = vt + ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
                if (sx >= vl && sy >= vt && sx + size <= vr && sy + size <= vb) {
                    x = sx;
                    y = sy;
                }
            }
            fclose(f);
        }
    }

    if (!GetSafeHwnd()) {
        const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursorW(nullptr, IDC_HAND), nullptr, nullptr);
        if (!CreateEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, cls, L"OneSelf", WS_POPUP,
                      CRect(x, y, x + size, y + size), nullptr, 0))
            return;
        m_icon = static_cast<HICON>(::LoadImageW(AfxGetResourceHandle(), MAKEINTRESOURCEW(IDR_MAINFRAME), IMAGE_ICON,
                                                 ::MulDiv(32, dpi, 96), ::MulDiv(32, dpi, 96), 0));
        SetWindowRgn(::CreateEllipticRgn(0, 0, size + 1, size + 1), TRUE);
        ApplyAlpha();
    }
    if (existed)   // đã có sẵn: giữ nguyên chỗ người dùng đã kéo tới, chỉ đảm bảo đang hiện
        SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    else
        SetWindowPos(&wndTopMost, x, y, size, size, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

bool CCornerBadge::WasHidden()
{
    bool hidden = false;
    if (FILE* f = nullptr; _wfopen_s(&f, (PosFile() + L".state").c_str(), L"r") == 0 && f) {
        int v = 0;
        if (fwscanf_s(f, L"%d", &v) == 1)
            hidden = v != 0;
        fclose(f);
    }
    return hidden;
}

void CCornerBadge::SetHiddenState(bool hidden)
{
    if (FILE* f = nullptr; _wfopen_s(&f, (PosFile() + L".state").c_str(), L"w") == 0 && f) {
        fwprintf(f, L"%d\n", hidden ? 1 : 0);
        fclose(f);
    }
}

std::wstring CCornerBadge::PosFile()
{
    wchar_t dir[MAX_PATH]{};
    if (::GetEnvironmentVariableW(L"APPDATA", dir, MAX_PATH) == 0)
        return L"badge.pos";
    return std::wstring(dir) + L"\\OneSelf\\badge.pos";
}

void CCornerBadge::SavePos()
{
    CRect r;
    GetWindowRect(r);
    if (FILE* f = nullptr; _wfopen_s(&f, PosFile().c_str(), L"w") == 0 && f) {
        fwprintf(f, L"%d %d\n", r.left, r.top);
        fclose(f);
    }
}

void CCornerBadge::ApplyAlpha()
{
    if (GetSafeHwnd())
        ::SetLayeredWindowAttributes(m_hWnd, 0, (m_hot || m_dragging) ? 255 : kIdleAlpha, LWA_ALPHA);
}

void CCornerBadge::HideBadge()
{
    if (GetSafeHwnd()) {
        SavePos();   // mở app thì ẩn biểu tượng: nhớ chỗ đang đứng để lần ẩn sau hiện đúng chỗ đó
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
    if (m_down) {
        CPoint cur;
        ::GetCursorPos(&cur);
        if (!m_dragging && (abs(cur.x - m_downScreen.x) > 4 || abs(cur.y - m_downScreen.y) > 4))
            m_dragging = true;
        if (m_dragging) {
            CRect r;
            GetWindowRect(r);
            SetWindowPos(&wndTopMost, m_downOrigin.x + cur.x - m_downScreen.x, m_downOrigin.y + cur.y - m_downScreen.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
    if (!m_tracking) {
        TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, m_hWnd, 0 };
        ::TrackMouseEvent(&t);
        m_tracking = true;
    }
    if (!m_hot) {
        m_hot = true;
        ApplyAlpha();
        Invalidate(FALSE);
    }
}

void CCornerBadge::OnMouseLeave()
{
    m_tracking = false;
    m_hot = false;
    ApplyAlpha();
    Invalidate(FALSE);
}

void CCornerBadge::OnLButtonDown(UINT, CPoint)
{
    m_down = true;
    m_dragging = false;
    ::GetCursorPos(&m_downScreen);
    CRect r;
    GetWindowRect(r);
    m_downOrigin = r.TopLeft();
    SetCapture();
}

void CCornerBadge::OnLButtonUp(UINT, CPoint)
{
    if (!m_down)
        return;
    const bool dragged = m_dragging;
    m_down = false;
    m_dragging = false;
    ::ReleaseCapture();
    if (dragged) {
        SavePos();   // chỉ kéo: nhớ vị trí, không mở ứng dụng
        ApplyAlpha();
    } else if (m_open) {
        m_open();
    }
}

void CCornerBadge::OnRButtonUp(UINT, CPoint pt)
{
    CMenu menu;
    menu.CreatePopupMenu();
    menu.AppendMenuW(MF_STRING, kCmdOpen, L"Mở OneSelf");
    menu.AppendMenuW(MF_STRING, kCmdHide, L"Ẩn biểu tượng này");
    menu.AppendMenuW(MF_STRING, kCmdPin, L"Đổi mã PIN...");
    menu.AppendMenuW(MF_SEPARATOR, 0, L"");
    menu.AppendMenuW(MF_STRING, kCmdExit, L"Thoát OneSelf");
    ClientToScreen(&pt);
    const UINT cmd = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_RIGHTALIGN, pt.x, pt.y, this);
    if (cmd == kCmdOpen && m_open)
        m_open();
    else if (cmd == kCmdHide)
        PostMessageW(WM_CLOSE);   // WM_CLOSE -> DestroyWindow mặc định
    else if (cmd == kCmdPin && m_changePin)
        m_changePin();
    else if (cmd == kCmdExit && m_exit)
        m_exit();
}
