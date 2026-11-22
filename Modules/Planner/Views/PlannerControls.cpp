#include "pch.h"
#include "Modules/Planner/Views/PlannerControls.h"

namespace planner {

namespace {
constexpr UINT_PTR kScrollTimer = 1;

LOGFONTW BaseLogFont()
{
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    return ncm.lfMessageFont;
}
} // namespace

CFont& UiFont()
{
    static CFont f;
    if (!f.GetSafeHandle()) {
        LOGFONTW lf = BaseLogFont();
        f.CreateFontIndirectW(&lf);
    }
    return f;
}

CFont& UiBoldFont()
{
    static CFont f;
    if (!f.GetSafeHandle()) {
        LOGFONTW lf = BaseLogFont();
        lf.lfWeight = FW_SEMIBOLD;
        f.CreateFontIndirectW(&lf);
    }
    return f;
}

CFont& UiTitleFont()
{
    static CFont f;
    if (!f.GetSafeHandle()) {
        LOGFONTW lf = BaseLogFont();
        lf.lfWeight = FW_SEMIBOLD;
        lf.lfHeight = lf.lfHeight * 3 / 2;
        f.CreateFontIndirectW(&lf);
    }
    return f;
}

// ===========================================================================
// CPlanTreeCtrl
// ===========================================================================

BEGIN_MESSAGE_MAP(CPlanTreeCtrl, CTreeCtrl)
    ON_NOTIFY_REFLECT(TVN_BEGINDRAG, &CPlanTreeCtrl::OnBeginDrag)
    ON_NOTIFY_REFLECT(NM_CUSTOMDRAW, &CPlanTreeCtrl::OnCustomDraw)
    ON_WM_MOUSEMOVE()
    ON_WM_LBUTTONUP()
    ON_WM_CAPTURECHANGED()
    ON_WM_KEYDOWN()
    ON_WM_TIMER()
END_MESSAGE_MAP()

void CPlanTreeCtrl::OnBeginDrag(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    if (readOnly)
        return;
    auto* nm = reinterpret_cast<NMTREEVIEW*>(pNMHDR);
    m_dragItem = nm->itemNew.hItem;
    if (!m_dragItem)
        return;
    SelectItem(m_dragItem);
    m_dragImage = CreateDragImage(m_dragItem);
    if (m_dragImage) {
        m_dragImage->BeginDrag(0, CPoint(-8, -8));
        CPoint pt = nm->ptDrag;
        ClientToScreen(&pt);
        m_dragImage->DragEnter(nullptr, pt);
    }
    m_dragging = true;
    m_target = nullptr;
    m_valid = false;
    SetCapture();
    SetTimer(kScrollTimer, 80, nullptr);
}

bool CPlanTreeCtrl::IsDescendantOrSelf(HTREEITEM item, HTREEITEM ancestor) const
{
    for (HTREEITEM cur = item; cur; cur = GetParentItem(cur))
        if (cur == ancestor)
            return true;
    return false;
}

void CPlanTreeCtrl::UpdateDropFeedback(CPoint pt)
{
    UINT flags = 0;
    HTREEITEM hit = HitTest(pt, &flags);
    DropPos pos = DropPos::After;
    bool valid = true;
    if (hit) {
        CRect rc;
        GetItemRect(hit, &rc, FALSE);
        const int quarter = (std::max)(2, rc.Height() / 4);
        if (pt.y < rc.top + quarter)
            pos = DropPos::Before;
        else if (pt.y >= rc.bottom - quarter)
            pos = DropPos::After;
        else
            pos = DropPos::Inside;
        if (pos == DropPos::Inside && canHaveChildren &&
            !canHaveChildren(static_cast<int64_t>(GetItemData(hit))))
            pos = pt.y < rc.CenterPoint().y ? DropPos::Before : DropPos::After;
        valid = !IsDescendantOrSelf(hit, m_dragItem);
    }
    m_target = hit;
    m_pos = pos;
    m_valid = valid;

    if (m_dragImage)
        m_dragImage->DragShowNolock(FALSE);
    if (hit && valid && pos == DropPos::Inside) {
        SetInsertMark(nullptr);
        SelectDropTarget(hit);
    } else {
        SelectDropTarget(nullptr);
        if (hit && valid)
            SetInsertMark(hit, pos == DropPos::After);
        else
            SetInsertMark(nullptr);
    }
    if (m_dragImage)
        m_dragImage->DragShowNolock(TRUE);
    ::SetCursor(::LoadCursor(nullptr, valid ? IDC_ARROW : IDC_NO));

    CRect client;
    GetClientRect(&client);
    m_scrollDir = pt.y < client.top + 12 ? -1 : (pt.y > client.bottom - 12 ? 1 : 0);
}

void CPlanTreeCtrl::OnMouseMove(UINT nFlags, CPoint point)
{
    if (m_dragging) {
        if (m_dragImage) {
            CPoint screen = point;
            ClientToScreen(&screen);
            m_dragImage->DragMove(screen);
        }
        UpdateDropFeedback(point);
        return;
    }
    CTreeCtrl::OnMouseMove(nFlags, point);
}

void CPlanTreeCtrl::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == kScrollTimer && m_dragging && m_scrollDir != 0) {
        if (m_dragImage)
            m_dragImage->DragShowNolock(FALSE);
        SendMessage(WM_VSCROLL, m_scrollDir < 0 ? SB_LINEUP : SB_LINEDOWN, 0);
        if (m_dragImage)
            m_dragImage->DragShowNolock(TRUE);
        return;
    }
    CTreeCtrl::OnTimer(nIDEvent);
}

void CPlanTreeCtrl::EndDrag(bool drop)
{
    if (!m_dragging)
        return;
    m_dragging = false;
    KillTimer(kScrollTimer);
    if (m_dragImage) {
        m_dragImage->DragLeave(this);
        m_dragImage->EndDrag();
        delete m_dragImage;
        m_dragImage = nullptr;
    }
    SelectDropTarget(nullptr);
    SetInsertMark(nullptr);
    if (GetCapture() == this)
        ReleaseCapture();

    if (drop && m_valid && onDrop && m_dragItem) {
        const int64_t dragId = static_cast<int64_t>(GetItemData(m_dragItem));
        const int64_t targetId = m_target ? static_cast<int64_t>(GetItemData(m_target)) : 0;
        if (targetId != dragId) {
            auto cb = onDrop;   // view sẽ nạp lại cây -> chụp callback trước
            cb(dragId, targetId, m_target ? m_pos : DropPos::After);
        }
    }
    m_dragItem = nullptr;
    m_target = nullptr;
}

void CPlanTreeCtrl::OnLButtonUp(UINT nFlags, CPoint point)
{
    if (m_dragging) {
        UpdateDropFeedback(point);
        EndDrag(true);
        return;
    }
    CTreeCtrl::OnLButtonUp(nFlags, point);
}

void CPlanTreeCtrl::OnCaptureChanged(CWnd* pWnd)
{
    if (m_dragging && pWnd != this)
        EndDrag(false);
    CTreeCtrl::OnCaptureChanged(pWnd);
}

void CPlanTreeCtrl::OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags)
{
    if (m_dragging && nChar == VK_ESCAPE) {
        EndDrag(false);
        return;
    }
    CTreeCtrl::OnKeyDown(nChar, nRepCnt, nFlags);
}

void CPlanTreeCtrl::OnCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMTVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
        *pResult = CDRF_NOTIFYITEMDRAW;
    } else if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        const bool selected = (cd->nmcd.uItemState & CDIS_SELECTED) != 0 && GetFocus() == this;
        if (textColor && !selected) {
            const COLORREF c = textColor(static_cast<int64_t>(cd->nmcd.lItemlParam));
            if (c != CLR_NONE)
                cd->clrText = c;
        }
        *pResult = rowPaint ? CDRF_NOTIFYPOSTPAINT : CDRF_DODEFAULT;
    } else if (cd->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT && rowPaint) {
        CRect client;
        GetClientRect(&client);
        CRect row = cd->nmcd.rc;
        row.left = client.left;
        row.right = client.right;
        const bool focused = GetFocus() == this;
        const bool sel = (cd->nmcd.uItemState & CDIS_SELECTED) != 0;
        CDC* dc = CDC::FromHandle(cd->nmcd.hdc);
        rowPaint(*dc, row, static_cast<int64_t>(cd->nmcd.lItemlParam), sel && focused);
        (void)sel;
    }
}

// ===========================================================================
// CItemDetailPanel
// ===========================================================================

BEGIN_MESSAGE_MAP(CItemDetailPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_LBUTTONDBLCLK()
    ON_WM_SIZE()
    ON_WM_MOUSEWHEEL()
    ON_WM_VSCROLL()
END_MESSAGE_MAP()

BOOL CItemDetailPanel::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    return CWnd::CreateEx(WS_EX_CLIENTEDGE, cls, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL, CRect(0, 0, 0, 0), parent, id);
}

void CItemDetailPanel::SetContent(std::wstring title, std::wstring subtitle, std::vector<Row> rows,
                                  std::wstring emptyText)
{
    m_title = std::move(title);
    m_subtitle = std::move(subtitle);
    m_rows = std::move(rows);
    m_empty = std::move(emptyText);
    m_scrollPos = 0;
    UpdateScroll();
    Invalidate();
}

int CItemDetailPanel::Render(CDC& dc, int width, bool measureOnly)
{
    const int margin = 14;
    int y = margin - m_scrollPos;
    dc.SetBkMode(TRANSPARENT);

    auto draw = [&](CFont& font, COLORREF color, const std::wstring& text, int x, int w, UINT extra = 0) {
        CFont* old = dc.SelectObject(&font);
        CRect r(x, y, x + w, y + 4000);
        dc.DrawTextW(text.c_str(), static_cast<int>(text.size()), &r, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT | extra);
        if (!measureOnly) {
            dc.SetTextColor(color);
            dc.DrawTextW(text.c_str(), static_cast<int>(text.size()), &r, DT_WORDBREAK | DT_NOPREFIX | extra);
        }
        dc.SelectObject(old);
        return r.Height();
    };

    if (m_title.empty()) {
        y += draw(UiFont(), RGB(95, 99, 104), m_empty, margin, width - 2 * margin);
        return y + m_scrollPos + margin;
    }

    y += draw(UiTitleFont(), RGB(32, 33, 36), m_title, margin, width - 2 * margin);
    if (!m_subtitle.empty())
        y += draw(UiFont(), RGB(95, 99, 104), m_subtitle, margin, width - 2 * margin);
    y += 10;

    const int labelW = 90;
    const int valueX = margin + labelW;
    const int valueW = (std::max)(60, width - valueX - margin);
    for (const auto& row : m_rows) {
        const int rowTop = y;
        draw(UiBoldFont(), RGB(95, 99, 104), row.label, margin, labelW - 6);
        int x = valueX;
        int h = 0;
        if (row.chip) {
            if (!measureOnly)
                dc.FillSolidRect(x, y + 3, 10, 10, row.color == CLR_NONE ? RGB(154, 160, 166) : row.color);
            x += 16;
        }
        if (row.progress >= 0) {
            const int barW = (std::min)(160, valueW - 50);
            if (!measureOnly) {
                dc.FillSolidRect(x, y + 4, barW, 8, RGB(232, 234, 237));
                dc.FillSolidRect(x, y + 4, static_cast<int>(barW * (std::min)(100.0, row.progress) / 100.0), 8,
                                 RGB(26, 115, 232));
            }
            x += barW + 8;
        }
        const COLORREF color = (row.color != CLR_NONE && !row.chip) ? row.color : RGB(32, 33, 36);
        h = draw(UiFont(), color, row.value.empty() ? L"—" : row.value, x, valueW - (x - valueX));
        y = rowTop + (std::max)(h, 16) + 6;
    }
    return y + m_scrollPos + margin;
}

void CItemDetailPanel::UpdateScroll()
{
    if (!GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    m_contentHeight = Render(dc, rc.Width(), true);   // chiều cao nội dung, không phụ thuộc vị trí cuộn
    SCROLLINFO si{ sizeof(si) };
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = (std::max)(0, m_contentHeight);
    si.nPage = static_cast<UINT>(rc.Height());
    m_scrollPos = (std::max)(0, (std::min)(m_scrollPos, m_contentHeight - rc.Height()));
    si.nPos = m_scrollPos;
    SetScrollInfo(SB_VERT, &si, TRUE);
}

void CItemDetailPanel::OnPaint()
{
    CPaintDC paintDC(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(paintDC, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    Render(dc, rc.Width(), false);
}

BOOL CItemDetailPanel::OnEraseBkgnd(CDC*)
{
    return TRUE;
}

void CItemDetailPanel::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    UpdateScroll();
    Invalidate();
}

void CItemDetailPanel::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar*)
{
    CRect rc;
    GetClientRect(&rc);
    int pos = m_scrollPos;
    switch (nSBCode) {
    case SB_LINEUP:        pos -= 20; break;
    case SB_LINEDOWN:      pos += 20; break;
    case SB_PAGEUP:        pos -= rc.Height(); break;
    case SB_PAGEDOWN:      pos += rc.Height(); break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: pos = static_cast<int>(nPos); break;
    default: break;
    }
    pos = (std::max)(0, (std::min)(pos, m_contentHeight - rc.Height()));
    if (pos != m_scrollPos) {
        m_scrollPos = pos;
        SetScrollPos(SB_VERT, pos);
        Invalidate();
    }
}

BOOL CItemDetailPanel::OnMouseWheel(UINT, short zDelta, CPoint)
{
    OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    return TRUE;
}

void CItemDetailPanel::OnLButtonDblClk(UINT, CPoint)
{
    if (!m_title.empty() && GetParent())
        GetParent()->SendMessage(WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(), 0x100), reinterpret_cast<LPARAM>(m_hWnd));
}

} // namespace planner
