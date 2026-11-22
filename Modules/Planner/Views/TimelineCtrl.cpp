#include "pch.h"
#include "Modules/Planner/Views/PlannerControls.h"

// CTimelineCtrl: Gantt đơn giản cho view Kế hoạch.

namespace planner {

BEGIN_MESSAGE_MAP(CTimelineCtrl, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_HSCROLL()
    ON_WM_VSCROLL()
    ON_WM_MOUSEWHEEL()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONDBLCLK()
END_MESSAGE_MAP()

BOOL CTimelineCtrl::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    return CWnd::CreateEx(WS_EX_CLIENTEDGE, cls, L"", WS_CHILD | WS_HSCROLL | WS_VSCROLL | WS_TABSTOP, CRect(), parent, id);
}

void CTimelineCtrl::SetRows(std::vector<Row> rows, std::optional<Date> rangeStart, std::optional<Date> rangeEnd)
{
    m_rows = std::move(rows);
    std::optional<Date> lo = rangeStart, hi = rangeEnd;
    for (const auto& r : m_rows) {
        for (const auto* d : { &r.start, &r.due }) {
            if (!*d)
                continue;
            if (!lo || **d < *lo) lo = **d;
            if (!hi || *hi < **d) hi = **d;
        }
    }
    const Date today = Date::Today();
    if (!lo) lo = today.AddMonths(-1);
    if (!hi) hi = today.AddMonths(6);
    m_first = lo->FirstOfMonth();
    if (m_scale == Scale::Quarter)
        m_first = Date(m_first.y, ((m_first.m - 1) / 3) * 3 + 1, 1);
    m_last = hi->LastOfMonth();
    UpdateScroll();
    Invalidate();
}

void CTimelineCtrl::SetScale(Scale s)
{
    m_scale = s;
    m_scrollX = 0;
    std::vector<Row> rows = std::move(m_rows);
    SetRows(std::move(rows), m_first, m_last);
}

void CTimelineCtrl::Select(int64_t id)
{
    m_selected = id;
    if (GetSafeHwnd()) {
        for (size_t i = 0; i < m_rows.size(); ++i) {
            if (m_rows[i].id != id)
                continue;
            CRect rc;
            GetClientRect(&rc);
            const int top = static_cast<int>(i) * kRowH;
            const int visible = rc.Height() - kHeaderH;
            if (visible <= kRowH)
                break;   // chưa có kích thước thật -> không cuộn
            if (top < m_scrollY || top + kRowH > m_scrollY + visible) {
                m_scrollY = (std::max)(0, top - visible / 2);
                UpdateScroll();
            }
            break;
        }
        Invalidate();
    }
}

int CTimelineCtrl::Months() const
{
    return (m_last.y - m_first.y) * 12 + (m_last.m - m_first.m) + 1;
}

int CTimelineCtrl::XOf(const Date& d) const
{
    const int monthIndex = (d.y - m_first.y) * 12 + (d.m - m_first.m);
    const double frac = (d.d - 1) / static_cast<double>(Date::DaysInMonth(d.y, d.m));
    return static_cast<int>((monthIndex + frac) * MonthWidth());
}

void CTimelineCtrl::UpdateScroll()
{
    if (!GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    const int gridW = (std::max)(1, static_cast<int>(rc.Width()) - kLabelW);
    const int contentW = Months() * MonthWidth();
    const int contentH = static_cast<int>(m_rows.size()) * kRowH;
    const int pageH = (std::max)(1, static_cast<int>(rc.Height()) - kHeaderH);
    m_scrollX = (std::max)(0, (std::min)(m_scrollX, contentW - gridW));
    m_scrollY = (std::max)(0, (std::min)(m_scrollY, contentH - pageH));
    SCROLLINFO h{ sizeof(h), SIF_RANGE | SIF_PAGE | SIF_POS, 0, contentW, static_cast<UINT>(gridW), m_scrollX, 0 };
    SetScrollInfo(SB_HORZ, &h, TRUE);
    SCROLLINFO v{ sizeof(v), SIF_RANGE | SIF_PAGE | SIF_POS, 0, contentH, static_cast<UINT>(pageH), m_scrollY, 0 };
    SetScrollInfo(SB_VERT, &v, TRUE);
}

void CTimelineCtrl::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    UpdateScroll();
    Invalidate();
}

void CTimelineCtrl::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);
    CFont* old = dc.SelectObject(&UiFont());
    const int gx = kLabelW - m_scrollX;   // x của đầu lưới trên màn hình
    const int months = Months();
    const int mw = MonthWidth();

    // ---- lưới dọc + tiêu đề năm / tháng / quý
    CRgn clip;
    clip.CreateRectRgn(kLabelW, 0, rc.right, rc.bottom);
    dc.SelectClipRgn(&clip);
    dc.FillSolidRect(kLabelW, 0, rc.Width(), kHeaderH, RGB(248, 249, 250));
    for (int i = 0; i <= months; ++i) {
        const Date d = m_first.AddMonths(i);
        const int x = gx + i * mw;
        const bool yearStart = d.m == 1;
        const bool quarterStart = (d.m - 1) % 3 == 0;
        if (m_scale == Scale::Month || quarterStart || yearStart)
            dc.FillSolidRect(x, yearStart ? 0 : kHeaderH / 2, 1, rc.Height(),
                             yearStart ? RGB(189, 193, 198) : RGB(232, 234, 237));
        if (i == months)
            break;
        if (yearStart || i == 0) {
            const std::wstring y = std::to_wstring(d.y);
            dc.SetTextColor(RGB(32, 33, 36));
            dc.SelectObject(&UiBoldFont());
            dc.TextOutW(x + 5, 4, y.c_str(), static_cast<int>(y.size()));
            dc.SelectObject(&UiFont());
        }
        dc.SetTextColor(RGB(95, 99, 104));
        wchar_t b[8] = {};
        CRect cell;
        if (m_scale == Scale::Month) {
            swprintf_s(b, L"T%d", d.m);
            cell.SetRect(x, kHeaderH / 2, x + mw, kHeaderH);
        } else if (quarterStart) {
            swprintf_s(b, L"Q%d", (d.m - 1) / 3 + 1);
            cell.SetRect(x, kHeaderH / 2, x + mw * 3, kHeaderH);
        }
        if (b[0])
            dc.DrawTextW(b, -1, &cell, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    dc.SelectClipRgn(nullptr);
    dc.FillSolidRect(0, kHeaderH - 1, rc.Width(), 1, RGB(218, 220, 224));
    {
        dc.SetTextColor(RGB(95, 99, 104));
        CRect h(8, 0, kLabelW - 8, kHeaderH);
        dc.DrawTextW(L"Mục", -1, &h, DT_VCENTER | DT_SINGLELINE);
    }

    // ---- các hàng
    for (size_t i = 0; i < m_rows.size(); ++i) {
        const Row& r = m_rows[i];
        const int y = kHeaderH + static_cast<int>(i) * kRowH - m_scrollY;
        if (y + kRowH <= kHeaderH || y >= rc.bottom)
            continue;
        CRgn rowClip;
        rowClip.CreateRectRgn(0, (std::max)(y, kHeaderH), rc.right, y + kRowH);
        dc.SelectClipRgn(&rowClip);
        if (r.id == m_selected)
            dc.FillSolidRect(0, y, rc.Width(), kRowH, RGB(232, 240, 254));
        else if (i % 2 == 1)
            dc.FillSolidRect(0, y, rc.Width(), kRowH, RGB(251, 251, 252));

        // tên (cột trái, không cuộn ngang)
        dc.SetTextColor(r.textColor == CLR_NONE ? RGB(32, 33, 36) : r.textColor);
        CRect label(8 + r.depth * 14, y, kLabelW - 6, y + kRowH);
        const std::wstring t = (r.point ? std::wstring(L"◆ ") : std::wstring()) + r.title;
        dc.DrawTextW(t.c_str(), static_cast<int>(t.size()), &label,
                     DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        // thanh / mốc trong vùng lưới
        CRgn grid;
        grid.CreateRectRgn(kLabelW, (std::max)(y, kHeaderH), rc.right, y + kRowH);
        dc.SelectClipRgn(&grid);
        if (r.point || (r.due && !r.start)) {
            if (r.due) {
                const int cx = gx + XOf(*r.due);
                const int cy = y + kRowH / 2, s = 6;
                POINT pts[] = { { cx, cy - s }, { cx + s, cy }, { cx, cy + s }, { cx - s, cy } };
                CBrush b(r.color);
                CPen p(PS_SOLID, 1, r.color);
                CBrush* ob = dc.SelectObject(&b);
                CPen* op = dc.SelectObject(&p);
                dc.Polygon(pts, 4);
                dc.SelectObject(ob);
                dc.SelectObject(op);
            }
        } else if (r.start) {
            const Date end = r.due ? *r.due : m_last;
            const int x1 = gx + XOf(*r.start);
            const int x2 = (std::max)(x1 + 3, gx + XOf(end.AddDays(1)));
            const int top = y + 6, h = kRowH - 12;
            const COLORREF light = RGB((GetRValue(r.color) + 255 * 2) / 3, (GetGValue(r.color) + 255 * 2) / 3,
                                       (GetBValue(r.color) + 255 * 2) / 3);
            dc.FillSolidRect(x1, top, x2 - x1, h, r.due ? light : RGB(241, 243, 244));
            const double p = (std::max)(0.0, (std::min)(100.0, r.progress));
            dc.FillSolidRect(x1, top, static_cast<int>((x2 - x1) * p / 100.0), h, r.color);
            CBrush frame(r.color);
            CRect fr(x1, top, x2, top + h);
            dc.FrameRect(&fr, &frame);
        }
        dc.SelectClipRgn(nullptr);
    }

    // ---- vạch hôm nay
    const Date today = Date::Today();
    if (!(today < m_first) && !(m_last < today)) {
        dc.SelectClipRgn(&clip);
        dc.FillSolidRect(gx + XOf(today), kHeaderH / 2, 2, rc.Height(), RGB(217, 48, 37));
        dc.SelectClipRgn(nullptr);
    }
    dc.FillSolidRect(kLabelW - 1, 0, 1, rc.Height(), RGB(218, 220, 224));
    if (m_rows.empty()) {
        dc.SetTextColor(RGB(95, 99, 104));
        CRect r(0, kHeaderH + 12, rc.right, kHeaderH + 40);
        dc.DrawTextW(L"Chưa có mục nào có ngày bắt đầu / hạn.", -1, &r, DT_CENTER | DT_SINGLELINE);
    }
    dc.SelectObject(old);
}

void CTimelineCtrl::OnHScroll(UINT nSBCode, UINT, CScrollBar*)
{
    CRect rc;
    GetClientRect(&rc);
    SCROLLINFO si{ sizeof(si), SIF_TRACKPOS };
    GetScrollInfo(SB_HORZ, &si);
    int pos = m_scrollX;
    switch (nSBCode) {
    case SB_LINELEFT: pos -= MonthWidth(); break;
    case SB_LINERIGHT: pos += MonthWidth(); break;
    case SB_PAGELEFT: pos -= rc.Width() - kLabelW; break;
    case SB_PAGERIGHT: pos += rc.Width() - kLabelW; break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: pos = si.nTrackPos; break;
    default: return;
    }
    m_scrollX = pos;
    UpdateScroll();
    Invalidate();
}

void CTimelineCtrl::OnVScroll(UINT nSBCode, UINT, CScrollBar*)
{
    CRect rc;
    GetClientRect(&rc);
    SCROLLINFO si{ sizeof(si), SIF_TRACKPOS };
    GetScrollInfo(SB_VERT, &si);
    int pos = m_scrollY;
    switch (nSBCode) {
    case SB_LINEUP: pos -= kRowH; break;
    case SB_LINEDOWN: pos += kRowH; break;
    case SB_PAGEUP: pos -= rc.Height() - kHeaderH; break;
    case SB_PAGEDOWN: pos += rc.Height() - kHeaderH; break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: pos = si.nTrackPos; break;
    default: return;
    }
    m_scrollY = pos;
    UpdateScroll();
    Invalidate();
}

BOOL CTimelineCtrl::OnMouseWheel(UINT nFlags, short zDelta, CPoint)
{
    if (nFlags & MK_SHIFT) {
        OnHScroll(zDelta > 0 ? SB_LINELEFT : SB_LINERIGHT, 0, nullptr);
    } else {
        for (int i = 0; i < 3; ++i)
            OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    }
    return TRUE;
}

int CTimelineCtrl::RowAt(CPoint pt) const
{
    if (pt.y < kHeaderH)
        return -1;
    const int i = (pt.y - kHeaderH + m_scrollY) / kRowH;
    return i < static_cast<int>(m_rows.size()) ? i : -1;
}

void CTimelineCtrl::OnLButtonDown(UINT nFlags, CPoint point)
{
    SetFocus();
    const int i = RowAt(point);
    if (i >= 0) {
        m_selected = m_rows[static_cast<size_t>(i)].id;
        Invalidate();
        if (onSelect)
            onSelect(m_selected);
    }
    CWnd::OnLButtonDown(nFlags, point);
}

void CTimelineCtrl::OnLButtonDblClk(UINT, CPoint point)
{
    const int i = RowAt(point);
    if (i >= 0 && onActivate)
        onActivate(m_rows[static_cast<size_t>(i)].id);
}

} // namespace planner
