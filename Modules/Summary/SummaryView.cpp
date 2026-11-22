#include "pch.h"
#include "Modules/Summary/SummaryView.h"
#include "Modules/Summary/SummaryRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <algorithm>

namespace summary {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kAccentDark = RGB(60, 50, 190);
const int kPad = 8;

void SetClipboardText(CWnd* owner, const std::wstring& text)
{
    if (!owner->OpenClipboard())
        return;
    ::EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL h = ::GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        memcpy(::GlobalLock(h), text.c_str(), bytes);
        ::GlobalUnlock(h);
        if (!::SetClipboardData(CF_UNICODETEXT, h))
            ::GlobalFree(h);
    }
    ::CloseClipboard();
}

} // namespace

// ===========================================================================
// CReportPanel
// ===========================================================================

BEGIN_MESSAGE_MAP(CReportPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_VSCROLL()
    ON_WM_MOUSEWHEEL()
END_MESSAGE_MAP()

BOOL CReportPanel::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!CWnd::Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_BORDER, CRect(), parent, id))
        return FALSE;
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 11 / 10;
    m_body.CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    m_bold.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 14 / 10;
    lf.lfWeight = FW_BOLD;
    m_heading.CreateFontIndirectW(&lf);
    return TRUE;
}

void CReportPanel::SetReport(Report r)
{
    m_report = std::move(r);
    m_pos = 0;
    UpdateScroll();
    Invalidate(FALSE);
}

int CReportPanel::Draw(CDC* dc, int width)
{
    CClientDC measure(this);
    CDC& d = dc ? *dc : static_cast<CDC&>(measure);
    d.SetBkMode(TRANSPARENT);
    const int contentW = (std::min)(width - 2 * kPad, 980);
    const int cardPad = 16;
    int y = kPad - (dc ? m_pos : 0);
    const int top0 = y;

    for (const auto& sec : m_report.sections) {
        // --- đo chiều cao thẻ trước
        const int innerW = contentW - 2 * cardPad - 6;
        CFont* old = d.SelectObject(&m_heading);
        const int headH = d.GetTextExtent(L"Ág").cy;
        d.SelectObject(&m_body);
        const int lineH = d.GetTextExtent(L"Ág").cy;
        struct Row { int h; };
        std::vector<int> heights;
        int cardH = cardPad + headH + 8;
        for (const auto& l : sec.lines) {
            int h;
            if (l.bullet) {
                CRect rc(0, 0, innerW - 18, 0);
                d.DrawTextW(l.text.c_str(), -1, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
                h = (std::max)(lineH, static_cast<int>(rc.Height())) + 4;
            } else {
                h = lineH + 4 + (l.ratio >= 0 ? 9 : 0);
            }
            heights.push_back(h);
            cardH += h;
        }
        cardH += cardPad;
        if (!dc) {
            y += cardH + 12;
            d.SelectObject(old);
            continue;
        }
        const int x0 = kPad;
        const CRect card(x0, y, x0 + contentW, y + cardH);
        if (card.bottom >= 0 && card.top <= 4000) {
            d.FillSolidRect(card, RGB(248, 249, 252));
            d.FillSolidRect(card.left, card.top, 5, card.Height(), sec.accent);
            d.SelectObject(&m_heading);
            d.SetTextColor(sec.accent);
            d.TextOutW(card.left + cardPad + 6, card.top + cardPad, sec.title.c_str(), static_cast<int>(sec.title.size()));
            d.SelectObject(&m_body);
            int ly = card.top + cardPad + headH + 8;
            const int lx = card.left + cardPad + 6, rx = card.right - cardPad;
            for (size_t i = 0; i < sec.lines.size(); ++i) {
                const Line& l = sec.lines[i];
                if (l.bullet) {
                    d.SetTextColor(l.color);
                    d.TextOutW(lx, ly, L"•", 1);
                    CRect rc(lx + 18, ly, rx, ly + heights[i]);
                    d.DrawTextW(l.text.c_str(), -1, &rc, DT_WORDBREAK | DT_NOPREFIX);
                } else {
                    const bool head = l.value.empty() && l.ratio < 0;   // dòng tiêu đề nhỏ / ghi chú
                    d.SelectObject(head ? &m_bold : &m_body);
                    d.SetTextColor(head ? kMuted : kText);
                    CRect rc(lx, ly, rx, ly + lineH + 2);
                    if (!l.value.empty()) {
                        d.SetTextColor(l.color == RGB(95, 99, 104) ? kText : l.color);
                        d.SelectObject(&m_bold);
                        d.DrawTextW(l.value.c_str(), -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);
                        const int vw = d.GetTextExtent(l.value.c_str(), static_cast<int>(l.value.size())).cx;
                        d.SelectObject(&m_body);
                        d.SetTextColor(kText);
                        CRect lr(lx, ly, rx - vw - 12, ly + lineH + 2);
                        d.DrawTextW(l.text.c_str(), -1, &lr, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                    } else {
                        d.DrawTextW(l.text.c_str(), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                    }
                    if (l.ratio >= 0) {
                        const int by = ly + lineH + 4;
                        d.FillSolidRect(lx, by, rx - lx, 5, RGB(228, 230, 235));
                        d.FillSolidRect(lx, by, static_cast<int>((rx - lx) * (std::min)(1.0, l.ratio)), 5, l.color == RGB(95, 99, 104) ? sec.accent : l.color);
                    }
                }
                ly += heights[i];
            }
        }
        y += cardH + 12;
        d.SelectObject(old);
    }
    return y - top0 + kPad;
}

void CReportPanel::UpdateScroll()
{
    if (!GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    m_total = Draw(nullptr, rc.Width());
    SCROLLINFO si{ sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS };
    si.nMin = 0;
    si.nMax = (std::max)(0, m_total - 1);
    si.nPage = static_cast<UINT>(rc.Height());
    m_pos = (std::max)(0, (std::min)(m_pos, (std::max)(0, m_total - rc.Height())));
    si.nPos = m_pos;
    SetScrollInfo(SB_VERT, &si, TRUE);
}

void CReportPanel::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    UpdateScroll();
}

void CReportPanel::OnVScroll(UINT code, UINT, CScrollBar*)
{
    SCROLLINFO si{ sizeof(si), SIF_ALL };
    GetScrollInfo(SB_VERT, &si);
    int pos = si.nPos;
    switch (code) {
    case SB_LINEUP: pos -= 40; break;
    case SB_LINEDOWN: pos += 40; break;
    case SB_PAGEUP: pos -= static_cast<int>(si.nPage); break;
    case SB_PAGEDOWN: pos += static_cast<int>(si.nPage); break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: pos = si.nTrackPos; break;
    case SB_TOP: pos = 0; break;
    case SB_BOTTOM: pos = m_total; break;
    default: return;
    }
    CRect rc;
    GetClientRect(&rc);
    m_pos = (std::max)(0, (std::min)(pos, (std::max)(0, m_total - rc.Height())));
    SetScrollPos(SB_VERT, m_pos, TRUE);
    Invalidate(FALSE);
}

BOOL CReportPanel::OnMouseWheel(UINT, short zDelta, CPoint)
{
    CRect rc;
    GetClientRect(&rc);
    m_pos = (std::max)(0, (std::min)(m_pos - zDelta / 2, (std::max)(0, m_total - rc.Height())));
    SetScrollPos(SB_VERT, m_pos, TRUE);
    Invalidate(FALSE);
    return TRUE;
}

void CReportPanel::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    Draw(&dc, rc.Width());
}

// ===========================================================================
// CSummaryView
// ===========================================================================

BEGIN_MESSAGE_MAP(CSummaryView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_COMMAND_RANGE(ID_SM_DAY, ID_SM_MONTH, &CSummaryView::OnPeriod)
    ON_COMMAND(ID_SM_PREV, &CSummaryView::OnPrev)
    ON_COMMAND(ID_SM_NEXT, &CSummaryView::OnNext)
    ON_COMMAND(ID_SM_TODAY, &CSummaryView::OnToday)
    ON_COMMAND(ID_SM_COPY, &CSummaryView::OnCopy)
END_MESSAGE_MAP()

CSummaryView::CSummaryView(SummaryService& svc) : m_svc(svc), m_anchor(one::Date::Today())
{
}

CSummaryView::~CSummaryView()
{
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CSummaryView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&m_font);
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

BOOL CSummaryView::CreateView(CWnd* parent, const one::ViewRequest&)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, AFX_IDW_PANE_FIRST))
        return FALSE;
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_font.CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 15 / 10;
    m_title.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 17 / 10;
    lf.lfWeight = FW_BOLD;
    m_big.CreateFontIndirectW(&lf);

    AddButton(ID_SM_DAY, L"Ngày", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_GROUP);
    AddButton(ID_SM_WEEK, L"Tuần", BS_AUTORADIOBUTTON | BS_PUSHLIKE);
    AddButton(ID_SM_MONTH, L"Tháng", BS_AUTORADIOBUTTON | BS_PUSHLIKE);
    AddButton(ID_SM_PREV, L"◀", BS_PUSHBUTTON | WS_GROUP);
    AddButton(ID_SM_TODAY, L"Hôm nay");
    AddButton(ID_SM_NEXT, L"▶");
    AddButton(ID_SM_COPY, L"Sao chép văn bản");
    CheckRadioButton(ID_SM_DAY, ID_SM_MONTH, ID_SM_WEEK);
    m_label.Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, CRect(), this, 0xFFFF);
    m_label.SetFont(&m_big);
    m_panel.Create(this, IDC_SM_PANEL);
    Layout();
    Refresh();
    return TRUE;
}

void CSummaryView::Layout()
{
    if (!m_panel.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&m_title);
    const int titleH = dc.GetTextExtent(L"Ág").cy;
    dc.SelectObject(&m_font);
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;
    m_headerH = 10 + titleH + 2 + lineH + 14;
    int x = kPad, y = m_headerH + kPad;
    for (UINT id : { ID_SM_DAY, ID_SM_WEEK, ID_SM_MONTH }) {
        const int w = 76;
        GetDlgItem(id)->MoveWindow(x, y, w, btnH);
        x += w + 2;
    }
    x += 14;
    for (UINT id : { ID_SM_PREV, ID_SM_TODAY, ID_SM_NEXT }) {
        CString t;
        GetDlgItem(id)->GetWindowTextW(t);
        const int w = (std::max)(44, static_cast<int>(dc.GetTextExtent(t).cx) + 26);
        GetDlgItem(id)->MoveWindow(x, y, w, btnH);
        x += w + 4;
    }
    x += 10;
    {
        CString t;
        GetDlgItem(ID_SM_COPY)->GetWindowTextW(t);
        const int w = dc.GetTextExtent(t).cx + 28;
        GetDlgItem(ID_SM_COPY)->MoveWindow(x, y, w, btnH);
        x += w + 14;
    }
    m_label.MoveWindow(x, y - 2, (std::max)(100, static_cast<int>(rc.right) - kPad - x), btnH + 4);
    y += btnH + 8;
    m_panel.MoveWindow(kPad, y, rc.Width() - 2 * kPad, (std::max)(50, static_cast<int>(rc.bottom) - kPad - y));
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CSummaryView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CSummaryView::Refresh()
{
    if (!m_panel.GetSafeHwnd())
        return;
    m_svc.Core().Ui().RunGuarded(L"lập báo cáo tổng kết", [&] {
        m_report = m_svc.Build(m_period, m_anchor);
        m_label.SetWindowTextW(m_report.title.c_str());
        m_panel.SetReport(m_report);
    });
}

void CSummaryView::OnPeriod(UINT id)
{
    m_period = id == ID_SM_DAY ? Period::Day : (id == ID_SM_MONTH ? Period::Month : Period::Week);
    Refresh();
}

void CSummaryView::OnPrev()
{
    m_anchor = Shift(m_period, m_anchor, -1);
    Refresh();
}

void CSummaryView::OnNext()
{
    m_anchor = Shift(m_period, m_anchor, 1);
    Refresh();
}

void CSummaryView::OnToday()
{
    m_anchor = one::Date::Today();
    Refresh();
}

void CSummaryView::OnCopy()
{
    SetClipboardText(this, m_report.PlainText());
    m_svc.Core().Ui().SetStatusText(L"Đã sao chép báo cáo tổng kết vào bộ nhớ tạm.");
}

void CSummaryView::OnPaint()
{
    CPaintDC paintDC(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(paintDC, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);
    int y = 10;
    CFont* old = dc.SelectObject(&m_title);
    dc.SetTextColor(kAccentDark);
    const std::wstring title = L"📊  Tổng kết";
    dc.TextOutW(kPad + 4, y, title.c_str(), static_cast<int>(title.size()));
    y += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kMuted);
    const std::wstring tag = L"Nhìn lại những gì đã làm, số liệu các module và nhận xét theo ngày, tuần, tháng.";
    dc.TextOutW(kPad + 4, y, tag.c_str(), static_cast<int>(tag.size()));
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));
    dc.SelectObject(old);
}

HBRUSH CSummaryView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        pDC->SetTextColor(kAccentDark);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace summary
