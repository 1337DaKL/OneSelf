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

namespace {

const COLORREF kCanvas = RGB(243, 244, 248);
const COLORREF kCard = RGB(255, 255, 255);
const COLORREF kBorder = RGB(226, 229, 235);
const COLORREF kTrack = RGB(232, 235, 240);
const COLORREF kStudy = RGB(236, 112, 60);
const COLORREF kSocial = RGB(20, 150, 140);

Gdiplus::Color Gc(COLORREF c, BYTE a = 255)
{
    return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
}

void RoundPath(Gdiplus::GraphicsPath& p, float x, float y, float w, float h, float r)
{
    r = (std::min)(r, (std::min)(w, h) / 2);
    const float d = r * 2;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
}

void FillRound(Gdiplus::Graphics* g, const CRect& rc, float radius, COLORREF fill, COLORREF border = CLR_INVALID)
{
    if (!g)
        return;
    Gdiplus::GraphicsPath p;
    RoundPath(p, static_cast<float>(rc.left), static_cast<float>(rc.top), static_cast<float>(rc.Width()) - 1, static_cast<float>(rc.Height()) - 1, radius);
    Gdiplus::SolidBrush b(Gc(fill));
    g->FillPath(&b, &p);
    if (border != CLR_INVALID) {
        Gdiplus::Pen pen(Gc(border), 1.0f);
        g->DrawPath(&pen, &p);
    }
}

std::wstring AxisLabel(int seconds, bool hours)
{
    if (hours) {
        wchar_t b[16];
        swprintf_s(b, L"%gh", seconds / 3600.0);
        return b;
    }
    return std::to_wstring(seconds / 60) + L"p";
}

} // namespace

BOOL CReportPanel::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!CWnd::Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL, CRect(), parent, id))
        return FALSE;
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_small.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 11 / 10;
    m_body.CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    m_bold.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 14 / 10;
    lf.lfWeight = FW_BOLD;
    m_heading.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 24 / 10;
    lf.lfWeight = FW_BOLD;
    m_big.CreateFontIndirectW(&lf);
    return TRUE;
}

void CReportPanel::SetReport(Report r)
{
    m_report = std::move(r);
    m_pos = 0;
    UpdateScroll();
    Invalidate(FALSE);
}

// Chiều cao một thẻ mục (tiêu đề + các dòng) với bề rộng w.
int CReportPanel::SectionHeight(CDC& d, const Section& sec, int w)
{
    const int pad = 18;
    CFont* old = d.SelectObject(&m_heading);
    const int headH = d.GetTextExtent(L"Ág").cy;
    d.SelectObject(sec.insight ? &m_heading : &m_body);
    d.SelectObject(&m_body);
    const int lineH = d.GetTextExtent(L"Ág").cy;
    int h = pad + headH + 12;
    for (const auto& l : sec.lines) {
        if (l.bullet) {
            CRect rc(0, 0, w - 2 * pad - 20, 0);
            d.DrawTextW(l.text.c_str(), -1, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            h += (std::max)(lineH, static_cast<int>(rc.Height())) + 8;
        } else {
            h += lineH + 6 + (l.ratio >= 0 ? 10 : 0);
        }
    }
    d.SelectObject(old);
    return h + pad - 2;
}

void CReportPanel::DrawSection(CDC& d, Gdiplus::Graphics* g, const Section& sec, const CRect& card)
{
    const int pad = 18;
    FillRound(g, card, 10, sec.insight ? RGB(247, 247, 255) : kCard, sec.insight ? RGB(214, 214, 245) : kBorder);
    FillRound(g, CRect(card.left + 14, card.top + pad + 1, card.left + 18, card.top + pad + 1 + 18), 2, sec.accent);
    d.SetBkMode(TRANSPARENT);
    CFont* old = d.SelectObject(&m_heading);
    d.SetTextColor(kText);
    d.TextOutW(card.left + 26, card.top + pad - 2, sec.title.c_str(), static_cast<int>(sec.title.size()));
    const int headH = d.GetTextExtent(L"Ág").cy;
    d.SelectObject(&m_body);
    const int lineH = d.GetTextExtent(L"Ág").cy;
    int y = card.top + pad + headH + 12;
    const int lx = card.left + pad, rx = card.right - pad;
    for (const auto& l : sec.lines) {
        if (l.bullet) {
            const int dotY = y + lineH / 2 - 3;
            if (g) {
                Gdiplus::SolidBrush b(Gc(l.color));
                g->FillEllipse(&b, static_cast<float>(lx + 1), static_cast<float>(dotY), 7.0f, 7.0f);
            }
            CRect rc(lx + 20, y, rx, y + 400);
            CRect calc(0, 0, rx - lx - 20, 0);
            d.DrawTextW(l.text.c_str(), -1, &calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            d.SetTextColor(kText);
            d.DrawTextW(l.text.c_str(), -1, &rc, DT_WORDBREAK | DT_NOPREFIX);
            y += (std::max)(lineH, static_cast<int>(calc.Height())) + 8;
            continue;
        }
        const bool head = l.value.empty() && l.ratio < 0;   // dòng nhóm nhỏ
        if (head) {
            d.SelectObject(&m_bold);
            d.SetTextColor(kMuted);
            CRect rc(lx, y, rx, y + lineH + 2);
            d.DrawTextW(l.text.c_str(), -1, &rc, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            d.SelectObject(&m_body);
        } else {
            CRect rc(lx, y, rx, y + lineH + 2);
            int vw = 0;
            if (!l.value.empty()) {
                d.SelectObject(&m_bold);
                vw = d.GetTextExtent(l.value.c_str(), static_cast<int>(l.value.size())).cx;
                d.SetTextColor(l.color == kMuted ? kText : l.color);
                d.DrawTextW(l.value.c_str(), -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);
                d.SelectObject(&m_body);
            }
            d.SetTextColor(kText);
            CRect lr(lx, y, rx - vw - 12, y + lineH + 2);
            d.DrawTextW(l.text.c_str(), -1, &lr, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            if (l.ratio >= 0) {
                const int by = y + lineH + 4;
                FillRound(g, CRect(lx, by, rx, by + 6), 3, kTrack);
                const int fw = static_cast<int>((rx - lx) * (std::max)(0.02, (std::min)(1.0, l.ratio)));
                FillRound(g, CRect(lx, by, lx + fw, by + 6), 3, l.color == kMuted ? sec.accent : l.color);
            }
        }
        y += lineH + 6 + (l.ratio >= 0 ? 10 : 0);
    }
    d.SelectObject(old);
}

void CReportPanel::DrawKpi(CDC& d, Gdiplus::Graphics* g, const Kpi& k, const CRect& rc)
{
    FillRound(g, rc, 12, kCard, kBorder);
    FillRound(g, CRect(rc.left + 16, rc.top + 17, rc.left + 24, rc.top + 25), 4, k.accent);
    d.SetBkMode(TRANSPARENT);
    CFont* old = d.SelectObject(&m_small);
    d.SetTextColor(kMuted);
    CRect t(rc.left + 30, rc.top + 10, rc.right - 12, rc.top + 32);
    d.DrawTextW(k.title.c_str(), -1, &t, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER);
    d.SelectObject(&m_big);
    d.SetTextColor(kText);
    const int bigH = d.GetTextExtent(L"Ág").cy;
    CRect v(rc.left + 16, rc.top + 34, rc.right - 10, rc.top + 34 + bigH);
    d.DrawTextW(k.value.c_str(), -1, &v, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    d.SelectObject(&m_small);
    d.SetTextColor(k.subColor);
    CRect s(rc.left + 16, rc.top + 34 + bigH + 2, rc.right - 10, rc.top + 34 + bigH + 22);
    d.DrawTextW(k.sub.c_str(), -1, &s, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    if (k.ratio >= 0) {
        const int by = rc.bottom - 14;
        FillRound(g, CRect(rc.left + 16, by, rc.right - 16, by + 6), 3, kTrack);
        const int fw = static_cast<int>((rc.Width() - 32) * (std::max)(0.03, (std::min)(1.0, k.ratio)));
        FillRound(g, CRect(rc.left + 16, by, rc.left + 16 + fw, by + 6), 3, k.accent);
    }
    d.SelectObject(old);
}

void CReportPanel::DrawDaily(CDC& d, Gdiplus::Graphics* g, const CRect& card)
{
    FillRound(g, card, 10, kCard, kBorder);
    d.SetBkMode(TRANSPARENT);
    CFont* old = d.SelectObject(&m_heading);
    d.SetTextColor(kText);
    d.TextOutW(card.left + 18, card.top + 14, L"Từng ngày: học tập và mạng xã hội", 33);
    // chú giải
    d.SelectObject(&m_small);
    int lx = card.right - 18;
    auto legend = [&](COLORREF c, const wchar_t* text, bool dashed) {
        const int w = d.GetTextExtent(text, static_cast<int>(wcslen(text))).cx;
        lx -= w;
        d.SetTextColor(kMuted);
        d.TextOutW(lx, card.top + 18, text, static_cast<int>(wcslen(text)));
        lx -= 18;
        if (dashed) {
            if (g) {
                Gdiplus::Pen pen(Gc(c), 1.5f);
                pen.SetDashStyle(Gdiplus::DashStyleDash);
                g->DrawLine(&pen, static_cast<float>(lx), static_cast<float>(card.top + 26), static_cast<float>(lx + 12), static_cast<float>(card.top + 26));
            }
        } else {
            FillRound(g, CRect(lx, card.top + 21, lx + 12, card.top + 33), 3, c);
        }
        lx -= 18;
    };
    legend(RGB(110, 114, 120), L"Hạn mức mạng xã hội", true);
    legend(kSocial, L"Mạng xã hội", false);
    legend(kStudy, L"Học tập", false);

    const auto& days = m_report.daily;
    int maxS = (std::max)(m_report.socialLimitSec, 60);
    for (const auto& p : days)
        maxS = (std::max)(maxS, (std::max)(p.studySec, p.socialSec));
    const bool hours = maxS > 2 * 3600;
    // làm tròn trục lên mốc đẹp
    const int stepBase = hours ? 3600 : 900;
    const int steps = 4;
    int step = ((maxS + steps - 1) / steps + stepBase - 1) / stepBase * stepBase;
    step = (std::max)(step, stepBase);
    const int top = step * steps;

    const CRect plot(card.left + 52, card.top + 50, card.right - 18, card.bottom - 30);
    d.SelectObject(&m_small);
    for (int i = 0; i <= steps; ++i) {
        const int y = plot.bottom - static_cast<int>(static_cast<long long>(plot.Height()) * i / steps);
        d.FillSolidRect(plot.left, y, plot.Width(), 1, RGB(236, 238, 242));
        const std::wstring lbl = AxisLabel(step * i, hours);
        d.SetTextColor(kMuted);
        CRect lr(card.left + 6, y - 8, plot.left - 6, y + 8);
        d.DrawTextW(lbl.c_str(), -1, &lr, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER);
    }
    const int n = static_cast<int>(days.size());
    if (n > 0) {
        const double slot = static_cast<double>(plot.Width()) / n;
        const int bw = (std::max)(3, static_cast<int>(slot * 0.34));
        const one::Date today = one::Date::Today();
        auto yOf = [&](int sec) { return plot.bottom - static_cast<int>(static_cast<long long>(plot.Height()) * (std::min)(sec, top) / top); };
        for (int i = 0; i < n; ++i) {
            const int x0 = plot.left + static_cast<int>(slot * i);
            const int cx = x0 + static_cast<int>(slot / 2);
            if (days[static_cast<size_t>(i)].date == today)
                FillRound(g, CRect(x0 + 1, plot.top - 4, x0 + static_cast<int>(slot) - 1, plot.bottom + 2), 4, RGB(240, 243, 255));
            auto bar = [&](int sec, int bx, COLORREF c) {
                if (sec <= 0)
                    return;
                const int y = yOf(sec);
                FillRound(g, CRect(bx, y, bx + bw, plot.bottom), 3, c);
                if (g == nullptr)
                    d.FillSolidRect(bx, y, bw, plot.bottom - y, c);
            };
            bar(days[static_cast<size_t>(i)].studySec, cx - bw - 1, kStudy);
            bar(days[static_cast<size_t>(i)].socialSec, cx + 1, kSocial);
            // nhãn trục X
            const auto& dt = days[static_cast<size_t>(i)].date;
            const bool show = n <= 8 || i % ((n + 9) / 10) == 0 || i == n - 1;
            if (show) {
                wchar_t b[16];
                if (n <= 8) {
                    static const wchar_t* wd[] = { L"CN", L"T2", L"T3", L"T4", L"T5", L"T6", L"T7" };
                    swprintf_s(b, L"%s %d", wd[dt.DayOfWeek()], dt.d);
                } else {
                    swprintf_s(b, L"%d", dt.d);
                }
                d.SetTextColor(dt == today ? kText : kMuted);
                CRect lr(x0 - 10, plot.bottom + 6, x0 + static_cast<int>(slot) + 10, plot.bottom + 24);
                d.DrawTextW(b, -1, &lr, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
        if (m_report.socialLimitSec > 0 && g) {
            const float ly = static_cast<float>(yOf(m_report.socialLimitSec));
            Gdiplus::Pen pen(Gc(RGB(110, 114, 120)), 1.3f);
            pen.SetDashStyle(Gdiplus::DashStyleDash);
            g->DrawLine(&pen, static_cast<float>(plot.left), ly, static_cast<float>(plot.right), ly);
        }
    }
    d.SelectObject(old);
}

int CReportPanel::Draw(CDC* dc, int width)
{
    CClientDC measure(this);
    CDC& d = dc ? *dc : static_cast<CDC&>(measure);
    std::unique_ptr<Gdiplus::Graphics> g;
    if (dc) {
        g = std::make_unique<Gdiplus::Graphics>(dc->GetSafeHdc());
        g->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    }
    const int W = (std::min)(width - 2 * kPad, 1180);
    const int x0 = (std::max)(kPad, (width - W) / 2);
    const int gap = 12;
    int y = kPad + 4 - (dc ? m_pos : 0);
    const int top0 = y;

    // ---- 1) ô số liệu lớn
    if (!m_report.kpis.empty()) {
        const int n = static_cast<int>(m_report.kpis.size());
        const int minW = 190;
        const int cols = (std::max)(1, (std::min)(n, (W + gap) / (minW + gap)));
        const int tileW = (W - (cols - 1) * gap) / cols;
        const int tileH = 112;
        for (int i = 0; i < n; ++i) {
            const int r = i / cols, c = i % cols;
            const CRect rc(x0 + c * (tileW + gap), y + r * (tileH + gap), x0 + c * (tileW + gap) + tileW, y + r * (tileH + gap) + tileH);
            if (dc)
                DrawKpi(d, g.get(), m_report.kpis[static_cast<size_t>(i)], rc);
        }
        const int rows = (n + cols - 1) / cols;
        y += rows * (tileH + gap) + 4;
    }

    // ---- 2) biểu đồ từng ngày
    if (!m_report.daily.empty()) {
        const int h = 250;
        if (dc)
            DrawDaily(d, g.get(), CRect(x0, y, x0 + W, y + h));
        y += h + gap;
    }

    // ---- 3) các thẻ: Nhận xét (rộng cả hàng) rồi lưới 2 cột
    std::vector<const Section*> grid;
    for (const auto& sec : m_report.sections) {
        if (sec.insight) {
            const int h = SectionHeight(d, sec, W);
            if (dc)
                DrawSection(d, g.get(), sec, CRect(x0, y, x0 + W, y + h));
            y += h + gap;
        } else {
            grid.push_back(&sec);
        }
    }
    const int cols = W >= 900 ? 2 : 1;
    const int colW = (W - (cols - 1) * gap) / cols;
    std::vector<int> colY(static_cast<size_t>(cols), y);
    for (const Section* s : grid) {
        size_t best = 0;
        for (size_t c = 1; c < colY.size(); ++c)
            if (colY[c] < colY[best])
                best = c;
        const int h = SectionHeight(d, *s, colW);
        const int cx = x0 + static_cast<int>(best) * (colW + gap);
        if (dc)
            DrawSection(d, g.get(), *s, CRect(cx, colY[best], cx + colW, colY[best] + h));
        colY[best] += h + gap;
    }
    int bottom = y;
    for (int cy : colY)
        bottom = (std::max)(bottom, cy);
    return bottom - top0 + kPad;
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
    dc.FillSolidRect(rc, kCanvas);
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
